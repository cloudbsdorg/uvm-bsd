/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_va_space_gpu_va_space.c - GPU VA spaces: registration, unregistration and removal (03 section 3.1)
 */

#include "va_space/uvm_va_space_priv.h"

static void
uvm_gpu_va_space_free(struct uvm_gpu_va_space *gvas)
{
	if (gvas->page_dir_set) {
		(void)nvUvmInterfaceUnsetPageDirectory(gvas->rm_as);
		gvas->page_dir_set = false;
	}
	if (gvas->tree != NULL)
		uvm_page_tree_destroy(gvas->tree);
	if (gvas->rm_as != NULL)
		nvUvmInterfaceAddressSpaceDestroy(gvas->rm_as);
	free(gvas, M_NVIDIA_UVM);
}

/*
 * uvm_gvas_remove_locked - detach channels, unmap every range on the GPU,
 * mark dead and unlink; the VA space is write-locked.  The RM releases
 * (channels, page directory, address space) happen afterwards without the
 * lock through uvm_gpu_va_space_free and the channel references.
 */
static void
uvm_gvas_remove_locked(struct uvm_va_space *vas, struct uvm_gpu_va_space *gvas, struct uvm_user_channel **detached,
    unsigned *ndetached)
{
	struct uvm_user_channel *ch;
	struct uvm_range *r, *next;
	struct uvm_sema_gpu_map *m;

	while ((ch = TAILQ_FIRST(&gvas->channels)) != NULL) {
		uvm_user_channel_detach(ch);
		if (detached != NULL)
			detached[(*ndetached)++] = ch;
		else
			uvm_user_channel_unref(ch);
	}
	for (r = uvm_range_first(vas); r != NULL; r = next) {
		next = uvm_range_next(vas, r);
		switch (r->type) {
		case UVM_RANGE_EXTERNAL:
			uvm_ext_range_unmap_gpu(r, gvas->gpu);
			break;
		case UVM_RANGE_SEMA_POOL:
		case UVM_RANGE_MANAGED:
			TAILQ_FOREACH(m, &r->u.sema.gpus, link)
				if (m->gpu == gvas->gpu)
					break;
			if (m != NULL)
				uvm_sema_pool_unmap_gpu(r, gvas->gpu);
			break;
		case UVM_RANGE_SKED:
			if (r->u.sked.gpu == gvas->gpu) {
				uvm_sked_range_destroy(r);
				uvm_core_range_remove(&vas->ranges, &r->core);
				free(r, M_NVIDIA_UVM);
			}
			break;
		default:
			break;
		}
	}
	gvas->dead = true;
	vas->gvas[gvas->gpu->id] = NULL;
}

/*
 * uvm_vas_map_sema_pools - the semaphore pools of the VA space map
 * themselves on the new GPU VA space.
 * Time: O(ranges).  Space: O(1).
 */
static NV_STATUS
uvm_vas_map_sema_pools(struct uvm_va_space *vas, struct uvm_gpu_va_space *gvas)
{
	struct uvm_range *r;
	NV_STATUS status = NV_OK;

	for (r = uvm_range_first(vas); r != NULL; r = uvm_range_next(vas, r)) {
		if (r->type != UVM_RANGE_SEMA_POOL && r->type != UVM_RANGE_MANAGED)
			continue;
		status = uvm_sema_pool_map_gpu(r, gvas);
		if (status != NV_OK)
			break;
	}
	return (status);
}

NV_STATUS
uvm_vas_register_gpu_va_space(struct uvm_va_space *vas, void *params)
{
	UVM_REGISTER_GPU_VASPACE_PARAMS *p = params;
	struct uvm_gpu *gpu;
	struct uvm_gpu_va_space *gvas;
	NV_STATUS status;
	NvU64 dma = 0;
	uint32_t root_entries;

	sx_slock(&vas->lock);
	gpu = uvm_vas_gpu_locked(vas, &p->gpuUuid);
	if (gpu == NULL || vas->gvas[gpu->id] != NULL || uvm_gpu_mask_test(&vas->unregister_in_progress, gpu->id)) {
		sx_sunlock(&vas->lock);
		return (NV_ERR_INVALID_DEVICE);
	}
	if (vas->disallow_new_registers || vas->vm == NULL) {
		sx_sunlock(&vas->lock);
		return (NV_ERR_PAGE_TABLE_NOT_AVAIL);
	}
	sx_sunlock(&vas->lock);

	gvas = malloc(sizeof(*gvas), M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	gvas->vas = vas;
	gvas->gpu = gpu;
	TAILQ_INIT(&gvas->channels);
	status = nvUvmInterfaceDupAddressSpace(gpu->rm_device, p->hClient, p->hVaSpace, &gvas->rm_as, &gvas->info);
	if (status != NV_OK) {
		free(gvas, M_NVIDIA_UVM);
		return (status);
	}
	if (gvas->info.atsEnabled || gvas->info.bigPageSize != UVM_PAGE_SIZE_64K) {
		uvm_gpu_va_space_free(gvas);
		return (NV_ERR_INVALID_FLAGS);
	}
	status = uvm_page_tree_create(gpu, true, &gvas->tree);
	if (status != NV_OK) {
		uvm_gpu_va_space_free(gvas);
		return (status);
	}

	/* claim the slot under the write lock, then hand the directory over (RM, no lock) */
	sx_xlock(&vas->lock);
	if (vas->gpus[gpu->id] != gpu || vas->gvas[gpu->id] != NULL ||
	    uvm_gpu_mask_test(&vas->unregister_in_progress, gpu->id) || vas->disallow_new_registers) {
		sx_xunlock(&vas->lock);
		uvm_gpu_va_space_free(gvas);
		return (NV_ERR_INVALID_DEVICE);
	}
	vas->gvas[gpu->id] = gvas;
	sx_xunlock(&vas->lock);

	root_entries = uvm_mmu_entries(gpu->mmu_version, 0, 0);
	status = nvUvmInterfaceSetPageDirectory(gvas->rm_as, pmap_kextract((vm_offset_t)gvas->tree->root->kva),
	    root_entries, NV_FALSE, 0xFFFFFFFFu, &dma);
	if (status != NV_OK) {
		if (status == NV_ERR_NOT_SUPPORTED)
			status = NV_ERR_INVALID_DEVICE;
		sx_xlock(&vas->lock);
		vas->gvas[gpu->id] = NULL;
		sx_xunlock(&vas->lock);
		uvm_gpu_va_space_free(gvas);
		return (status);
	}
	gvas->page_dir_set = true;
	uvm_page_tree_record_rm_root(gvas->tree);
	if (dma != uvm_page_tree_pdb(gvas->tree).phys)
		uvm_log("gpu%u: RM DMA-mapped the page directory at %#jx; UVM's bus address is %#jx", gpu->id,
		    (uintmax_t)dma, (uintmax_t)uvm_page_tree_pdb(gvas->tree).phys);

	/* existing semaphore pools map themselves on the new GPU VA space */
	sx_xlock(&vas->serialize);
	sx_slock(&vas->lock);
	status = uvm_vas_map_sema_pools(vas, gvas);
	sx_sunlock(&vas->lock);
	sx_xunlock(&vas->serialize);
	if (status != NV_OK) {
		(void)uvm_vas_unregister_gpu_va_space(vas, &p->gpuUuid);
		return (status);
	}
	uvm_log("gpu%u: GPU VA space registered for pid %d (RM client %#x, VA space %#x, %u subcontexts)", gpu->id,
	    vas->owner_pid, p->hClient, p->hVaSpace, gvas->info.maxSubctxCount);
	return (NV_OK);
}

NV_STATUS
uvm_vas_unregister_gpu_va_space(struct uvm_va_space *vas, const NvProcessorUuid *uuid)
{
	struct uvm_gpu *gpu;
	struct uvm_gpu_va_space *gvas;
	struct uvm_user_channel *ch, **detached;
	unsigned ndetached = 0, i, nch = 0;

	sx_xlock(&vas->serialize);
	sx_slock(&vas->lock);
	gpu = uvm_vas_gpu_locked(vas, uuid);
	gvas = gpu != NULL ? vas->gvas[gpu->id] : NULL;
	if (gvas == NULL || gvas->dead) {
		sx_sunlock(&vas->lock);
		sx_xunlock(&vas->serialize);
		return (NV_ERR_INVALID_DEVICE);
	}
	gvas->disallow_new_channels = true;
	TAILQ_FOREACH(ch, &gvas->channels, link) {
		uvm_user_channel_stop(ch);
		nch++;
	}
	sx_sunlock(&vas->lock);
	detached = malloc(sizeof(*detached) * (nch + 1), M_NVIDIA_UVM, M_WAITOK);
	sx_xlock(&vas->lock);
	if (!gvas->dead)
		uvm_gvas_remove_locked(vas, gvas, detached, &ndetached);
	sx_xunlock(&vas->lock);
	sx_xunlock(&vas->serialize);
	uvm_gpu_fault_buffer_flush(gpu);
	for (i = 0; i < ndetached; i++)
		uvm_user_channel_unref(detached[i]);
	free(detached, M_NVIDIA_UVM);
	uvm_gpu_va_space_free(gvas);
	return (NV_OK);
}
