/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 SkunkWerks, GmbH
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_channel.c - the channel manager: channel creation, copy engine choice and the manager lifetime (04 section 2)
 */

#include "nvidia/channel/uvm_channel_priv.h"

/*
 * uvm_channel_init_push - the channel's first work: the pushbuffer segment
 * base control entry (where the generation's description sets needs_pb_segment_base), then SET_OBJECT of the
 * copy class on subchannel 0 and of the software class on subchannel 5 (04
 * section 1.1).  With hw.nvidia_uvm.ce_bind_subch4 the copy class is also
 * bound on subchannel 4, where every copy-engine method is issued (Q-008).
 */
static NV_STATUS
uvm_channel_init_push(struct uvm_channel *ch)
{
	struct uvm_push push;
	NV_STATUS status;

	if (uvm.debug_push > 0)
		uvm_debug_log_channel(ch);
	if (ch->mgr->gpu->gen->needs_pb_segment_base) {
		uint64_t entry = uvm_gpfifo_segment_base_entry(ch->mgr->pb.gpu_va);

		mtx_lock(&ch->lock);
		ch->entries[ch->cpu_put].tracking_value = 0;
		ch->entries[ch->cpu_put].pb_slot = -1;
		ch->info.gpFifoEntries[ch->cpu_put] = entry;
		if (uvm_debug_push_enabled())
			uvm_debug_log_gpfifo(ch, ch->cpu_put, entry);
		ch->cpu_put = (ch->cpu_put + 1) % ch->num_gpfifo;
		ch->pending++;	/* retired with the first real push's value */
		mtx_unlock(&ch->lock);
	}
	ch->initialised = true;
	if (uvm.init_probe)
		return (uvm_channel_init_probe(ch));
	status = uvm_push_begin_on(ch, &push, NULL);
	if (status != NV_OK)
		return (status);
	UVM_PUSH(&push, uvm_host_set_object, UVM_SUBCH_HOST, ch->mgr->gpu->info.ceClass);
	UVM_PUSH(&push, uvm_host_set_object, UVM_SUBCH_SW, UVM_SW_CLASS);
	if (uvm.ce_bind_subch4)
		UVM_PUSH(&push, uvm_host_set_object, UVM_SUBCH_CE, ch->mgr->gpu->info.ceClass);
	return (uvm_push_end_and_wait(&push));
}

static void
uvm_channel_destroy(struct uvm_channel *ch)
{
	if (ch->rm_channel != NULL) {
		if (ch->initialised && uvm_global_status() == NV_OK)
			(void)uvm_channel_wait_value(ch, ch->queued_value);
		nvUvmInterfaceChannelDestroy(ch->rm_channel);
		ch->rm_channel = NULL;
	}
	if (ch->entries != NULL) {
		free(ch->entries, M_NVIDIA_UVM);
		ch->entries = NULL;
	}
	if (mtx_initialized(&ch->lock))
		mtx_destroy(&ch->lock);
	ch->initialised = false;
}

static NV_STATUS
uvm_channel_create(struct uvm_channel_manager *mgr, unsigned index)
{
	struct uvm_channel *ch = &mgr->channels[index];
	UvmGpuChannelAllocParams params;
	NV_STATUS status;
	uint32_t i;

	memset(ch, 0, sizeof(*ch));
	ch->mgr = mgr;
	ch->index = index;
	mtx_init(&ch->lock, "nvidia_uvm_channel", NULL, MTX_DEF);
	ch->num_gpfifo = mgr->gpfifo_entries;
	ch->entries = malloc(sizeof(*ch->entries) * ch->num_gpfifo, M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	for (i = 0; i < ch->num_gpfifo; i++)
		ch->entries[i].pb_slot = -1;
	/* one tracking semaphore word per channel in the manager's page */
	ch->sema_cpu = mgr->sema_cpu + index;
	ch->sema_gpu_va = mgr->sema_gpu_va + index * sizeof(uint32_t);
	*ch->sema_cpu = 0;

	params.numGpFifoEntries = ch->num_gpfifo;
	params.gpFifoLoc = uvm_fb_gpfifo_location(mgr->gpfifo_sysmem);
	params.gpPutLoc = params.gpFifoLoc;
	status = nvUvmInterfaceChannelAllocate(mgr->rm_tsg, &params, &ch->rm_channel, &ch->info);
	if (status != NV_OK) {
		uvm_log("gpu%u: RM channel allocation failed: %s", mgr->gpu->id, uvm_status_name(status));
		uvm_channel_destroy(ch);
		return (status);
	}
	if (ch->info.numGpFifoEntries != ch->num_gpfifo) {
		uvm_log("gpu%u: RM gave %u GPFIFO entries, asked %u", mgr->gpu->id, ch->info.numGpFifoEntries,
		    ch->num_gpfifo);
		uvm_channel_destroy(ch);
		return (NV_ERR_INVALID_STATE);
	}
	status = uvm_channel_init_push(ch);
	if (status != NV_OK) {
		uvm_log("gpu%u: channel %u initialisation push failed: %s", mgr->gpu->id, index,
		    uvm_status_name(status));
		uvm_channel_destroy(ch);
		return (status);
	}
	return (NV_OK);
}

/*
 * uvm_channel_manager_pick_ce - the first copy engine that is supported,
 * not synchronous with graphics, and can reach system memory.
 */
static int
uvm_channel_manager_pick_ce(const struct uvm_gpu *gpu)
{
	unsigned i;

	for (i = 0; i < UVM_COPY_ENGINE_COUNT_MAX; i++) {
		const UvmGpuCopyEngineCaps *c = &gpu->ce_caps.copyEngineCaps[i];

		if (UVM_CE_CAP_HAS(c, SUPPORTED) && !UVM_CE_CAP_HAS(c, GRCE) && UVM_CE_CAP_HAS(c, SYSMEM))
			return ((int)i);
	}
	return (-1);
}

/*
 * uvm_channel_gpfifo_log - what the driver says about where the GPFIFO ring
 * and the PUT word go.  The message follows the place, so that it cannot
 * say something else than what the placement did.
 */
static void
uvm_channel_gpfifo_log(struct uvm_gpu *gpu, enum uvm_fb_gpfifo_place place, bool sysmem_requested)
{
	switch (place) {
	case UVM_FB_GPFIFO_SYSMEM_NO_VIDEO:
		uvm_log("gpu%u: no video memory: the GPFIFO ring and the PUT word go to system memory, "
		    "hw.nvidia_uvm.sysmem_gpfifo=%d is ignored", gpu->id, sysmem_requested ? 1 : 0);
		break;
	case UVM_FB_GPFIFO_SYSMEM_UNUSABLE:
		uvm_log("gpu%u: the frame buffer information is broken: the GPFIFO ring and the PUT word "
		    "go to system memory", gpu->id);
		break;
	case UVM_FB_GPFIFO_SYSMEM_TUNABLE:
		uvm_log("gpu%u: hw.nvidia_uvm.sysmem_gpfifo=%d: the GPFIFO ring and the PUT word go to "
		    "system memory", gpu->id, sysmem_requested ? 1 : 0);
		break;
	case UVM_FB_GPFIFO_VIDEO:
		break;
	}
}

int
uvm_channel_manager_create(struct uvm_gpu *gpu)
{
	struct uvm_channel_manager *mgr;
	UvmGpuAllocInfo alloc;
	UvmGpuTsgAllocParams tsg;
	NV_STATUS status;
	void *cpu;
	int ce;
	unsigned i;
	enum uvm_fb_gpfifo_place place;
	bool sysmem_requested;

	ce = uvm_channel_manager_pick_ce(gpu);
	if (ce < 0) {
		uvm_log("gpu%u: no usable copy engine (supported, not GRCE, sysmem-capable)", gpu->id);
		return (ENXIO);
	}
	mgr = malloc(sizeof(*mgr), M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	mgr->gpu = gpu;
	mgr->ce_index = (uint32_t)ce;
	mgr->gpfifo_entries = (uint32_t)uvm.gpfifo_entries;
	/*
	 * The tunable is read once, into a local: the placement and the message
	 * must come from the same value, or a tunable that changes between the
	 * two reads can make the driver say something other than what it did.
	 */
	sysmem_requested = (uvm.sysmem_gpfifo != 0);
	place = uvm_fb_gpfifo_place(sysmem_requested, gpu->fb_state);
	mgr->gpfifo_sysmem = uvm_fb_gpfifo_is_sysmem(place);
	uvm_channel_gpfifo_log(gpu, place, sysmem_requested);
	mtx_init(&mgr->pb.lock, "nvidia_uvm_pushbuffer", NULL, MTX_DEF);
	gpu->chmgr = mgr;

	/* the pushbuffer: 16 MB of RM system memory aligned to its size, CPU mapped */
	memset(&alloc, 0, sizeof(alloc));
	alloc.pageSize = UVM_PAGE_SIZE_4K;
	alloc.alignment = UVM_PUSHBUFFER_SIZE;
	status = nvUvmInterfaceMemoryAllocSys(gpu->rm_as, UVM_PUSHBUFFER_SIZE, &mgr->pb.gpu_va, &alloc);
	if (status != NV_OK) {
		uvm_log("gpu%u: pushbuffer allocation failed: %s", gpu->id, uvm_status_name(status));
		goto fail;
	}
	status = nvUvmInterfaceMemoryCpuMap(gpu->rm_as, mgr->pb.gpu_va, UVM_PUSHBUFFER_SIZE, &cpu, UVM_PAGE_SIZE_4K);
	if (status != NV_OK) {
		uvm_log("gpu%u: pushbuffer CPU mapping failed: %s", gpu->id, uvm_status_name(status));
		goto fail;
	}
	mgr->pb.cpu = cpu;

	/* the semaphore page */
	memset(&alloc, 0, sizeof(alloc));
	alloc.pageSize = UVM_PAGE_SIZE_4K;
	status = nvUvmInterfaceMemoryAllocSys(gpu->rm_as, PAGE_SIZE, &mgr->sema_gpu_va, &alloc);
	if (status != NV_OK) {
		uvm_log("gpu%u: semaphore page allocation failed: %s", gpu->id, uvm_status_name(status));
		goto fail;
	}
	status = nvUvmInterfaceMemoryCpuMap(gpu->rm_as, mgr->sema_gpu_va, PAGE_SIZE, &cpu, UVM_PAGE_SIZE_4K);
	if (status != NV_OK) {
		uvm_log("gpu%u: semaphore page CPU mapping failed: %s", gpu->id, uvm_status_name(status));
		goto fail;
	}
	mgr->sema_cpu = cpu;
	memset(cpu, 0, PAGE_SIZE);

	/* the TSG on the chosen engine, then the channels */
	tsg.engineType = UVM_GPU_CHANNEL_ENGINE_TYPE_CE;
	tsg.engineIndex = mgr->ce_index;
	status = nvUvmInterfaceTsgAllocate(gpu->rm_as, &tsg, &mgr->rm_tsg);
	if (status != NV_OK) {
		uvm_log("gpu%u: TSG allocation on copy engine %u failed: %s", gpu->id, mgr->ce_index,
		    uvm_status_name(status));
		goto fail;
	}
	for (i = 0; i < UVM_CHANNELS_PER_POOL; i++) {
		status = uvm_channel_create(mgr, i);
		if (status != NV_OK)
			goto fail;
		mgr->nchannels++;
	}
	uvm_log("gpu%u: %u channels on copy engine %u, %u GPFIFO entries each, GPFIFO in %s memory",
	    gpu->id, mgr->nchannels, mgr->ce_index, mgr->gpfifo_entries, mgr->gpfifo_sysmem ? "system" : "video");
	return (0);

fail:
	uvm_channel_manager_destroy(gpu);
	return (ENXIO);
}

void
uvm_channel_manager_destroy(struct uvm_gpu *gpu)
{
	struct uvm_channel_manager *mgr = gpu->chmgr;
	unsigned i;

	if (mgr == NULL)
		return;
	for (i = 0; i < mgr->nchannels; i++)
		uvm_channel_destroy(&mgr->channels[i]);
	mgr->nchannels = 0;
	if (mgr->rm_tsg != NULL)
		nvUvmInterfaceTsgDestroy(mgr->rm_tsg);
	if (mgr->sema_cpu != NULL)
		nvUvmInterfaceMemoryCpuUnMap(gpu->rm_as, (void *)(uintptr_t)mgr->sema_cpu);
	if (mgr->sema_gpu_va != 0)
		nvUvmInterfaceMemoryFree(gpu->rm_as, mgr->sema_gpu_va);
	if (mgr->pb.cpu != NULL)
		nvUvmInterfaceMemoryCpuUnMap(gpu->rm_as, mgr->pb.cpu);
	if (mgr->pb.gpu_va != 0)
		nvUvmInterfaceMemoryFree(gpu->rm_as, mgr->pb.gpu_va);
	mtx_destroy(&mgr->pb.lock);
	free(mgr, M_NVIDIA_UVM);
	gpu->chmgr = NULL;
}
