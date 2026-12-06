/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_va_space_ext_requests.c - external ranges and the map, sparse-map and unmap requests (03 section 4.2, 01 section 5.5)
 */

#include "va_space/uvm_va_space_priv.h"

NV_STATUS
uvm_vas_create_external_range(struct uvm_va_space *vas, uint64_t base, uint64_t length)
{
	struct uvm_range *r;
	NV_STATUS status;

	if (!uvm_interval_ok(base, length, UVM_PAGE_SIZE_4K))
		return (NV_ERR_INVALID_ADDRESS);
	sx_xlock(&vas->lock);
	status = uvm_range_create(vas, UVM_RANGE_EXTERNAL, base, base + length - 1, &r);
	sx_xunlock(&vas->lock);
	return (status);
}

/* the external range holding [base, base+length-1] whole, or NULL; caller holds the VA space lock */
static struct uvm_range *
uvm_ext_range_for(struct uvm_va_space *vas, uint64_t base, uint64_t length)
{
	struct uvm_range *r = uvm_range_find(vas, base);

	if (r == NULL || r->type != UVM_RANGE_EXTERNAL || r->core.end < base + length - 1)
		return (NULL);
	return (r);
}

NV_STATUS
uvm_vas_map_external_allocation(struct uvm_va_space *vas, void *params)
{
	UVM_MAP_EXTERNAL_ALLOCATION_PARAMS *p = params;
	struct uvm_range *r;
	NV_STATUS status = NV_OK;
	uint64_t i;

	if (p->gpuAttributesCount == 0 || p->gpuAttributesCount > UVM_MAX_GPUS)
		return (NV_ERR_INVALID_ARGUMENT);
	if (!uvm_interval_ok(p->base, p->length, UVM_PAGE_SIZE_4K))
		return (NV_ERR_INVALID_ADDRESS);
	sx_xlock(&vas->serialize);
	sx_slock(&vas->lock);
	r = uvm_ext_range_for(vas, p->base, p->length);
	if (r == NULL) {
		status = NV_ERR_INVALID_ADDRESS;
		goto out;
	}
	for (i = 0; i < p->gpuAttributesCount; i++) {
		status = uvm_ext_map_one(vas, r, &p->perGpuAttributes[i], p);
		if (status != NV_OK) {
			/* undo this call's mappings on the GPUs done so far */
			uint64_t j;

			for (j = 0; j < i; j++) {
				struct uvm_gpu *gpu = uvm_vas_gpu_locked(vas, &p->perGpuAttributes[j].gpuUuid);
				struct uvm_ext_gpu_state *s = gpu != NULL ? uvm_ext_gpu_state(r, gpu, false) : NULL;

				if (s != NULL) {
					sx_xlock(&s->lock);
					uvm_ext_unmap_overlap(r, s, vas->gvas[gpu->id], p->base, p->base + p->length - 1);
					sx_xunlock(&s->lock);
				}
			}
			break;
		}
	}
out:
	sx_sunlock(&vas->lock);
	sx_xunlock(&vas->serialize);
	return (status);
}

NV_STATUS
uvm_vas_map_external_sparse(struct uvm_va_space *vas, void *params)
{
	UVM_MAP_EXTERNAL_SPARSE_PARAMS *p = params;
	struct uvm_range *r;
	struct uvm_gpu *gpu;
	struct uvm_gpu_va_space *gvas;
	struct uvm_ext_gpu_state *s;
	struct uvm_ext_mapping *m;
	NV_STATUS status;

	if (!uvm_interval_ok(p->base, p->length, UVM_PAGE_SIZE_64K))
		return (NV_ERR_INVALID_ADDRESS);
	sx_xlock(&vas->serialize);
	sx_slock(&vas->lock);
	r = uvm_ext_range_for(vas, p->base, p->length);
	if (r == NULL) {
		status = NV_ERR_INVALID_ADDRESS;
		goto out;
	}
	gpu = uvm_vas_gpu_locked(vas, &p->gpuUuid);
	gvas = gpu != NULL ? vas->gvas[gpu->id] : NULL;
	if (gvas == NULL || gvas->dead) {
		status = NV_ERR_INVALID_DEVICE;
		goto out;
	}
	s = uvm_ext_gpu_state(r, gpu, true);
	sx_xlock(&s->lock);
	uvm_ext_unmap_overlap(r, s, gvas, p->base, p->base + p->length - 1);
	m = malloc(sizeof(*m), M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	m->start = p->base;
	m->end = p->base + p->length - 1;
	m->gpu = gpu;
	uvm_tracker_init(&m->tracker);
	status = uvm_pt_range_vec_init(gvas->tree, m->start, p->length, UVM_PAGE_SIZE_64K, true, &m->ptes);
	if (status == NV_OK)
		status = uvm_pt_range_vec_write_same(gvas->tree, &m->ptes, uvm_page_tree_sparse_pte(gvas->tree),
		    UVM_MEMBAR_GPU, &m->tracker);
	if (status == NV_OK)
		status = uvm_tracker_wait(&m->tracker);
	TAILQ_INSERT_TAIL(&s->mappings, m, link);
	if (status != NV_OK)
		uvm_ext_mapping_destroy(s, m, gvas);
	sx_xunlock(&s->lock);
out:
	sx_sunlock(&vas->lock);
	sx_xunlock(&vas->serialize);
	return (status);
}

NV_STATUS
uvm_vas_unmap_external(struct uvm_va_space *vas, void *params)
{
	UVM_UNMAP_EXTERNAL_PARAMS *p = params;
	struct uvm_range *r;
	struct uvm_gpu *gpu;
	struct uvm_ext_gpu_state *s;
	NV_STATUS status = NV_OK;

	if (!uvm_interval_ok(p->base, p->length, UVM_PAGE_SIZE_4K))
		return (NV_ERR_INVALID_ADDRESS);
	sx_xlock(&vas->serialize);
	sx_slock(&vas->lock);
	r = uvm_ext_range_for(vas, p->base, p->length);
	if (r == NULL) {
		status = NV_ERR_INVALID_ADDRESS;
		goto out;
	}
	gpu = uvm_vas_gpu_locked(vas, &p->gpuUuid);
	if (gpu == NULL) {
		status = NV_ERR_INVALID_DEVICE;
		goto out;
	}
	s = uvm_ext_gpu_state(r, gpu, false);
	if (s != NULL) {
		sx_xlock(&s->lock);
		status = uvm_ext_unmap_overlap(r, s, vas->gvas[gpu->id], p->base, p->base + p->length - 1);
		sx_xunlock(&s->lock);
	}
out:
	sx_sunlock(&vas->lock);
	sx_xunlock(&vas->serialize);
	return (status);
}

/* remove every mapping of an external range on one GPU (unregister, free); VA space read-locked */
void
uvm_ext_range_unmap_gpu(struct uvm_range *r, struct uvm_gpu *gpu)
{
	struct uvm_ext_gpu_state *s = uvm_ext_gpu_state(r, gpu, false);
	struct uvm_ext_mapping *m;

	if (s == NULL)
		return;
	sx_xlock(&s->lock);
	while ((m = TAILQ_FIRST(&s->mappings)) != NULL)
		uvm_ext_mapping_destroy(s, m, r->vas->gvas[gpu->id]);
	sx_xunlock(&s->lock);
	TAILQ_REMOVE(&r->u.ext.gpus, s, link);
	sx_destroy(&s->lock);
	free(s, M_NVIDIA_UVM);
}

void
uvm_ext_range_destroy(struct uvm_range *r)
{
	struct uvm_ext_gpu_state *s;

	while ((s = TAILQ_FIRST(&r->u.ext.gpus)) != NULL)
		uvm_ext_range_unmap_gpu(r, s->gpu);
}
