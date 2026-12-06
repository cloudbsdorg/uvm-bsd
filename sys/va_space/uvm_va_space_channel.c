/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_va_space_channel.c - user channels and channel resource ranges (03 sections 3.2 and 4.3)
 */

#include "nvidia/page_tree/uvm_ext_pte.h"
#include "va_space/uvm_va_space_priv.h"

struct uvm_user_channel *
uvm_user_channel_ref(struct uvm_user_channel *ch)
{
	atomic_add_int(&ch->refs, 1);
	return (ch);
}

static void uvm_channel_range_unref(struct uvm_range *r);

/* the last reference: the RM retained channel goes after the clear-faulted pushes that name it */
void
uvm_user_channel_unref(struct uvm_user_channel *ch)
{
	if (atomic_fetchadd_int(&ch->refs, -1) != 1)
		return;
	(void)uvm_tracker_wait(&ch->clear_faulted_tracker);
	uvm_tracker_deinit(&ch->clear_faulted_tracker);
	if (ch->rm_retained != NULL)
		nvUvmInterfaceReleaseChannel(ch->rm_retained);
	free(ch->info, M_NVIDIA_UVM);
	free(ch, M_NVIDIA_UVM);
}

/* stop in RM (idle, off the runlist); needs the VA space held for read with serialisation */
void
uvm_user_channel_stop(struct uvm_user_channel *ch)
{
	if (!ch->stopped && ch->rm_retained != NULL) {
		nvUvmInterfaceStopChannel(ch->rm_retained, NV_FALSE);
		ch->stopped = true;
		ch->bound = false;
	}
}

/* detach: out of the attribution table and the GPU VA space's list; resources dropped.  VA space write-locked. */
void
uvm_user_channel_detach(struct uvm_user_channel *ch)
{
	struct uvm_gpu_va_space *gvas = ch->gvas;
	unsigned i;

	if (ch->in_instance_table)
		uvm_gpu_instance_remove(gvas->gpu, ch);
	TAILQ_REMOVE(&gvas->channels, ch, link);
	for (i = 0; i < ch->nresources; i++) {
		if (ch->resources[i] != NULL) {
			uvm_channel_range_unref(ch->resources[i]);
			ch->resources[i] = NULL;
		}
	}
	ch->nresources = 0;
}

static void
uvm_channel_range_unref(struct uvm_range *r)
{
	struct uvm_gpu_va_space *gvas = r->u.chan.gvas;

	if (--r->u.chan.refs > 0)
		return;
	if (r->u.chan.mapped) {
		(void)uvm_pt_range_vec_clear(gvas->tree, &r->u.chan.ptes, UVM_MEMBAR_GPU, &r->u.chan.tracker);
		(void)uvm_tracker_wait(&r->u.chan.tracker);
		uvm_pt_range_vec_deinit(gvas->tree, &r->u.chan.ptes);
	}
	uvm_tracker_deinit(&r->u.chan.tracker);
	uvm_core_range_remove(&r->vas->ranges, &r->core);
	free(r, M_NVIDIA_UVM);
}

/*
 * uvm_channel_range_map - page tables at the resource's page size and the
 * PTEs RM builds for the context buffer, written in pieces.
 */
static NV_STATUS
uvm_channel_range_map(struct uvm_range *r, const UvmGpuChannelResourceInfo *res)
{
	struct uvm_gpu_va_space *gvas = r->u.chan.gvas;
	UvmGpuExternalMappingInfo info;
	uint64_t page_size = res->resourceInfo.pageSize;
	uint64_t size = r->core.end - r->core.start + 1;
	uint64_t npages, done = 0, offset = 0;
	uint64_t *ptes;
	NV_STATUS status;
	const uint32_t chunk = 512;

	if (page_size != UVM_PAGE_SIZE_4K && page_size != UVM_PAGE_SIZE_64K && page_size != UVM_PAGE_SIZE_2M)
		page_size = UVM_PAGE_SIZE_4K;
	status = uvm_pt_range_vec_init(gvas->tree, r->core.start, size, page_size, true, &r->u.chan.ptes);
	if (status != NV_OK)
		return (status);
	npages = size / page_size;
	/* RM writes 16-byte entries for a 2M page (uvm_ext_pte.h): room for the larger */
	ptes = malloc(uvm_ext_pte_entry_size(page_size) * chunk, M_NVIDIA_UVM, M_WAITOK);
	while (done < npages) {
		uint64_t want = npages - done;
		unsigned i;

		if (want > chunk)
			want = chunk;
		memset(&info, 0, sizeof(info));
		info.pteBufferSize = (uint64_t)want * uvm_ext_pte_entry_size(page_size);
		info.pteBuffer = ptes;
		status = nvUvmInterfaceGetChannelResourcePtes(gvas->rm_as, res->resourceDescriptor, offset,
		    want * page_size, &info);
		if (status != NV_OK)
			break;
		if (!uvm_ext_pte_size_ok(page_size, info.pteSize) || info.numWrittenPtes == 0 ||
		    info.numWrittenPtes > want) {
			status = NV_ERR_INVALID_STATE;
			break;
		}
		uvm_ext_pte_compact(ptes, info.pteSize, info.numWrittenPtes);
		sx_xlock(&gvas->tree->lock);
		for (i = 0; i < r->u.chan.ptes.count && status == NV_OK; i++) {
			struct uvm_pt_range *pr = &r->u.chan.ptes.ranges[i];
			uint64_t pr_first = (pr->va_start - r->core.start) / page_size;
			uint64_t pr_last = pr_first + pr->count - 1;
			uint64_t w_first = done, w_last = done + info.numWrittenPtes - 1;
			uint64_t lo = pr_first > w_first ? pr_first : w_first;
			uint64_t hi = pr_last < w_last ? pr_last : w_last;

			if (lo > hi)
				continue;
			status = uvm_page_tree_write_ptes(gvas->tree, pr, (uint32_t)(lo - pr_first), ptes + (lo - w_first),
			    (uint32_t)(hi - lo + 1), UVM_MEMBAR_GPU, &r->u.chan.tracker);
		}
		sx_xunlock(&gvas->tree->lock);
		if (status != NV_OK)
			break;
		done += info.numWrittenPtes;
		offset += info.numWrittenPtes * page_size;
	}
	free(ptes, M_NVIDIA_UVM);
	if (status == NV_OK)
		status = uvm_tracker_wait(&r->u.chan.tracker);
	if (status != NV_OK) {
		uvm_pt_range_vec_deinit(gvas->tree, &r->u.chan.ptes);
		return (status);
	}
	r->u.chan.mapped = true;
	return (NV_OK);
}

/* first-fit search for `size` bytes aligned to `align` inside [base, base+length) with no range overlap */
static bool
uvm_find_free_va(struct uvm_va_space *vas, uint64_t base, uint64_t length, uint64_t size, uint64_t align,
    uint64_t *out)
{
	return (uvm_core_range_find_free(&vas->ranges, base, length, size, align, out) == 0);
}

static int
uvm_resource_cmp_align(const void *a, const void *b)
{
	const UvmGpuChannelResourceInfo *ra = *(const UvmGpuChannelResourceInfo *const *)a;
	const UvmGpuChannelResourceInfo *rb = *(const UvmGpuChannelResourceInfo *const *)b;

	if (ra->alignment > rb->alignment)
		return (-1);
	return (ra->alignment < rb->alignment);
}

/*
 * uvm_register_channel_retain - phase 1 of channel registration: with the
 * VA space read-locked and RM serialised, RM retains the channel and
 * describes it; the resource placement interval is validated.
 */
static NV_STATUS
uvm_register_channel_retain(struct uvm_va_space *vas, struct uvm_user_channel *ch,
    const UVM_REGISTER_CHANNEL_PARAMS *p, struct uvm_gpu **gpu_out)
{
	struct uvm_gpu *gpu;
	struct uvm_gpu_va_space *gvas;
	NV_STATUS status;

	sx_xlock(&vas->serialize);
	sx_slock(&vas->lock);
	gpu = uvm_vas_gpu_locked(vas, &p->gpuUuid);
	gvas = gpu != NULL ? vas->gvas[gpu->id] : NULL;
	if (gvas == NULL || gvas->dead || gvas->disallow_new_channels) {
		status = NV_ERR_INVALID_DEVICE;
		goto out;
	}
	if (vas->user_channels_stopped) {
		status = NV_ERR_INVALID_STATE;
		goto out;
	}
	ch->gvas = gvas;
	status = nvUvmInterfaceRetainChannel(gvas->rm_as, p->hClient, p->hChannel, &ch->rm_retained, ch->info);
	if (status != NV_OK) {
		if (status == NV_ERR_INVALID_ARGUMENT || status == NV_ERR_OBJECT_NOT_FOUND)
			status = NV_ERR_INVALID_CHANNEL;
		goto out;
	}
	ch->inst_phys = ch->info->base;
	ch->inst_aperture = ch->info->sysmem ? UVM_APERTURE_SYS : UVM_APERTURE_VID;
	if (ch->info->resourceCount > UVM_GPU_CHANNEL_MAX_RESOURCES)
		status = NV_ERR_INVALID_STATE;
	else if (ch->info->resourceCount > 0 && !uvm_interval_ok(p->base, p->length, PAGE_SIZE))
		status = NV_ERR_INVALID_ADDRESS;
	else if (ch->info->resourceCount > 0 && p->base + p->length - 1 >= gpu->max_channel_va)
		status = NV_ERR_OUT_OF_RANGE;
	*gpu_out = gpu;
out:
	sx_sunlock(&vas->lock);
	sx_xunlock(&vas->serialize);
	return (status);
}

/*
 * uvm_channel_range_shared - the channel range TSG siblings already hold
 * for a resource: same GPU VA space, same TSG and runlist, same RM
 * descriptor (03 section 3.2).  Caller holds the VA space lock.
 * Time:  O(ranges).
 */
static struct uvm_range *
uvm_channel_range_shared(struct uvm_va_space *vas, const struct uvm_user_channel *ch,
    const UvmGpuChannelResourceInfo *res)
{
	struct uvm_range *cand;

	if (!ch->info->bTsgChannel)
		return (NULL);
	for (cand = uvm_range_first(vas); cand != NULL; cand = uvm_range_next(vas, cand)) {
		if (cand->type == UVM_RANGE_CHANNEL && cand->u.chan.gvas == ch->gvas && cand->u.chan.tsg_channel &&
		    cand->u.chan.tsg_id == ch->info->tsgId && cand->u.chan.runlist_id == ch->info->runlistId &&
		    cand->u.chan.descriptor == res->resourceDescriptor)
			return (cand);
	}
	return (NULL);
}

/*
 * uvm_register_channel_place - phase 2: under the write lock, re-validate,
 * refuse a duplicate handle pair, and give every resource a channel range
 * (a shared one for TSG siblings, else the first fit by decreasing
 * alignment).  On success the VA space stays locked for write.
 */
static NV_STATUS
uvm_register_channel_place(struct uvm_va_space *vas, struct uvm_user_channel *ch,
    const UVM_REGISTER_CHANNEL_PARAMS *p, const UvmGpuChannelResourceInfo **sorted,
    UvmGpuChannelResourceBindParams *bind)
{
	struct uvm_gpu_va_space *gvas = ch->gvas;
	struct uvm_user_channel *other;
	unsigned i;

	sx_xlock(&vas->lock);
	if (gvas->dead || vas->gvas[gvas->gpu->id] != gvas || gvas->disallow_new_channels)
		return (NV_ERR_INVALID_DEVICE);
	if (vas->user_channels_stopped)
		return (NV_ERR_INVALID_STATE);
	TAILQ_FOREACH(other, &gvas->channels, link)
		if (other->hClient == p->hClient && other->hChannel == p->hChannel)
			return (NV_ERR_INVALID_CHANNEL);
	for (i = 0; i < ch->info->resourceCount; i++) {
		const UvmGpuChannelResourceInfo *res = sorted[i];
		uint64_t page_size = res->resourceInfo.pageSize != 0 ? res->resourceInfo.pageSize : PAGE_SIZE;
		uint64_t align = res->alignment > page_size ? res->alignment : page_size;
		uint64_t size = roundup2(res->resourceInfo.size, page_size);
		struct uvm_range *r;
		uint64_t va;
		NV_STATUS status;

		r = uvm_channel_range_shared(vas, ch, res);
		if (r == NULL) {
			if (!uvm_find_free_va(vas, p->base, p->length, size, align, &va))
				return (NV_ERR_INVALID_ADDRESS);
			status = uvm_range_create(vas, UVM_RANGE_CHANNEL, va, va + size - 1, &r);
			if (status != NV_OK)
				return (status);
			r->u.chan.gvas = gvas;
			r->u.chan.descriptor = res->resourceDescriptor;
			r->u.chan.resource_id = res->resourceId;
			r->u.chan.runlist_id = ch->info->runlistId;
			r->u.chan.tsg_id = ch->info->tsgId;
			r->u.chan.tsg_channel = ch->info->bTsgChannel;
			r->u.chan.aperture = res->resourceInfo.sysmem ? UVM_APERTURE_SYS : UVM_APERTURE_VID;
		}
		r->u.chan.refs++;
		ch->resources[ch->nresources++] = r;
		bind[i].resourceId = res->resourceId;
		bind[i].resourceVa = r->core.start;
	}
	TAILQ_INSERT_TAIL(&gvas->channels, ch, link);
	return (NV_OK);
}

/* undo of a failed registration after the channel was linked: stop, detach, flush, drop */
static void
uvm_register_channel_undo(struct uvm_va_space *vas, struct uvm_user_channel *ch, struct uvm_gpu *gpu)
{
	sx_xlock(&vas->serialize);
	sx_slock(&vas->lock);
	uvm_user_channel_stop(ch);
	sx_sunlock(&vas->lock);
	sx_xlock(&vas->lock);
	uvm_user_channel_detach(ch);
	sx_xunlock(&vas->lock);
	sx_xunlock(&vas->serialize);
	uvm_gpu_fault_buffer_flush(gpu);
	uvm_user_channel_unref(ch);
}

/*
 * uvm_vas_register_channel - 01 section 5.4 / 03 section 3.2: retain in RM
 * (read lock), place the resources (write lock), map them with RM's PTEs
 * (read lock), attribute the instance pointer, bind in RM.
 */
NV_STATUS
uvm_vas_register_channel(struct uvm_va_space *vas, void *params)
{
	UVM_REGISTER_CHANNEL_PARAMS *p = params;
	struct uvm_gpu *gpu = NULL;
	struct uvm_user_channel *ch;
	const UvmGpuChannelResourceInfo *sorted[UVM_GPU_CHANNEL_MAX_RESOURCES];
	UvmGpuChannelResourceBindParams bind[UVM_GPU_CHANNEL_MAX_RESOURCES];
	NV_STATUS status;
	unsigned i;

	ch = malloc(sizeof(*ch), M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	ch->info = malloc(sizeof(*ch->info), M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	ch->hClient = p->hClient;
	ch->hChannel = p->hChannel;
	ch->refs = 1;
	uvm_tracker_init(&ch->clear_faulted_tracker);

	status = uvm_register_channel_retain(vas, ch, p, &gpu);
	if (status != NV_OK) {
		uvm_user_channel_unref(ch);
		return (status);
	}
	for (i = 0; i < ch->info->resourceCount; i++)
		sorted[i] = &ch->info->resourceInfo[i];
	qsort(sorted, ch->info->resourceCount, sizeof(sorted[0]), uvm_resource_cmp_align);

	sx_xlock(&vas->serialize);
	status = uvm_register_channel_place(vas, ch, p, sorted, bind);
	if (status != NV_OK) {
		for (i = 0; i < ch->nresources; i++)
			uvm_channel_range_unref(ch->resources[i]);
		ch->nresources = 0;
		sx_xunlock(&vas->lock);
		sx_xunlock(&vas->serialize);
		uvm_user_channel_unref(ch);
		return (status);
	}
	sx_downgrade(&vas->lock);

	/* phase 3: map the resources (RM under the read lock), attribute, bind */
	for (i = 0; i < ch->nresources && status == NV_OK; i++)
		if (!ch->resources[i]->u.chan.mapped)
			status = uvm_channel_range_map(ch->resources[i], sorted[i]);
	if (status == NV_OK) {
		uvm_gpu_instance_add(gpu, ch);
		if (ch->info->resourceCount > 0)
			status = nvUvmInterfaceBindChannelResources(ch->rm_retained, bind);
	}
	sx_sunlock(&vas->lock);
	sx_xunlock(&vas->serialize);
	if (status != NV_OK) {
		uvm_register_channel_undo(vas, ch, gpu);
		return (status);
	}
	ch->bound = true;
	return (NV_OK);
}

NV_STATUS
uvm_vas_unregister_channel(struct uvm_va_space *vas, void *params)
{
	UVM_UNREGISTER_CHANNEL_PARAMS *p = params;
	struct uvm_user_channel *ch = NULL, *c;
	struct uvm_gpu *gpu = NULL;
	int i;

	sx_xlock(&vas->serialize);
	sx_slock(&vas->lock);
	for (i = UVM_ID_GPU_FIRST; i <= UVM_ID_GPU_LAST && ch == NULL; i++) {
		if (vas->gvas[i] == NULL)
			continue;
		TAILQ_FOREACH(c, &vas->gvas[i]->channels, link) {
			if (c->hClient == p->hClient && c->hChannel == p->hChannel) {
				ch = uvm_user_channel_ref(c);
				gpu = vas->gvas[i]->gpu;
				break;
			}
		}
	}
	if (ch == NULL) {
		sx_sunlock(&vas->lock);
		sx_xunlock(&vas->serialize);
		return (NV_ERR_INVALID_CHANNEL);
	}
	uvm_user_channel_stop(ch);
	sx_sunlock(&vas->lock);
	sx_xlock(&vas->lock);
	uvm_user_channel_detach(ch);
	sx_xunlock(&vas->lock);
	sx_xunlock(&vas->serialize);
	/* stale entries with this instance pointer must not be attributed to a successor */
	uvm_gpu_fault_buffer_flush(gpu);
	uvm_user_channel_unref(ch);	/* the list's reference */
	uvm_user_channel_unref(ch);	/* ours */
	return (NV_OK);
}
