/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_va_space_sked.c - dynamic-parallelism (SKED) ranges (03 section 4.5)
 */

#include "nvidia/page_tree/uvm_ext_pte.h"
#include "va_space/uvm_va_space_priv.h"

NV_STATUS
uvm_vas_map_dynamic_parallelism(struct uvm_va_space *vas, void *params)
{
	UVM_MAP_DYNAMIC_PARALLELISM_REGION_PARAMS *p = params;
	struct uvm_range *r;
	struct uvm_gpu *gpu;
	struct uvm_gpu_va_space *gvas;
	struct uvm_tracker tracker;
	NV_STATUS status;
	uint64_t page_size = uvm_sked_page_size(p->base, p->length);

	if (page_size == 0 || !uvm_interval_ok(p->base, p->length, UVM_PAGE_SIZE_4K))
		return (NV_ERR_INVALID_ADDRESS);
	sx_xlock(&vas->serialize);
	sx_xlock(&vas->lock);
	gpu = uvm_vas_gpu_locked(vas, &p->gpuUuid);
	gvas = gpu != NULL ? vas->gvas[gpu->id] : NULL;
	if (gvas == NULL || gvas->dead) {
		status = NV_ERR_INVALID_DEVICE;
		goto out_write;
	}
	if (p->base + p->length - 1 >= gpu->max_channel_va) {
		status = NV_ERR_OUT_OF_RANGE;
		goto out_write;
	}
	status = uvm_range_create(vas, UVM_RANGE_SKED, p->base, p->base + p->length - 1, &r);
	if (status != NV_OK)
		goto out_write;
	r->u.sked.gpu = gpu;
	sx_downgrade(&vas->lock);
	uvm_tracker_init(&tracker);
	status = uvm_pt_range_vec_init(gvas->tree, p->base, p->length, page_size, true, &r->u.sked.ptes);
	if (status == NV_OK)
		status = uvm_pt_range_vec_write_same(gvas->tree, &r->u.sked.ptes, uvm_page_tree_sked_pte(gvas->tree),
		    UVM_MEMBAR_GPU, &tracker);
	if (status == NV_OK)
		status = uvm_tracker_wait(&tracker);
	uvm_tracker_deinit(&tracker);
	if (status != NV_OK) {
		uvm_pt_range_vec_deinit(gvas->tree, &r->u.sked.ptes);
		sx_sunlock(&vas->lock);
		sx_xlock(&vas->lock);
		uvm_core_range_remove(&vas->ranges, &r->core);
		free(r, M_NVIDIA_UVM);
		goto out_write;
	}
	sx_sunlock(&vas->lock);
	sx_xunlock(&vas->serialize);
	return (NV_OK);
out_write:
	sx_xunlock(&vas->lock);
	sx_xunlock(&vas->serialize);
	return (status);
}

void
uvm_sked_range_destroy(struct uvm_range *r)
{
	struct uvm_gpu_va_space *gvas = r->vas->gvas[r->u.sked.gpu->id];
	struct uvm_tracker tracker;

	if (gvas != NULL && r->u.sked.ptes.ranges != NULL) {
		uvm_tracker_init(&tracker);
		(void)uvm_pt_range_vec_clear(gvas->tree, &r->u.sked.ptes, UVM_MEMBAR_GPU, &tracker);
		(void)uvm_tracker_wait(&tracker);
		uvm_tracker_deinit(&tracker);
		uvm_pt_range_vec_deinit(gvas->tree, &r->u.sked.ptes);
	}
}
