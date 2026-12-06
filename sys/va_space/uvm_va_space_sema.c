/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_va_space_sema.c - semaphore pool ranges (03 section 4.4)
 */

#include <sys/refcount.h>

#include "va_space/uvm_va_space_priv.h"

void
uvm_sema_pool_unmap_gpu(struct uvm_range *r, struct uvm_gpu *gpu)
{
	struct uvm_sema_gpu_map *m;

	TAILQ_FOREACH(m, &r->u.sema.gpus, link) {
		if (m->gpu == gpu)
			break;
	}
	if (m == NULL)
		return;
	TAILQ_REMOVE(&r->u.sema.gpus, m, link);
	if (r->vas->gvas[gpu->id] != NULL) {
		(void)uvm_pt_range_vec_clear(r->vas->gvas[gpu->id]->tree, &m->ptes, UVM_MEMBAR_SYS, &r->u.sema.tracker);
		(void)uvm_tracker_wait(&r->u.sema.tracker);
		uvm_pt_range_vec_deinit(r->vas->gvas[gpu->id]->tree, &m->ptes);
	}
	free(m, M_NVIDIA_UVM);
}

void
uvm_sema_pool_destroy(struct uvm_range *r)
{
	struct uvm_sema_gpu_map *m;

	while ((m = TAILQ_FIRST(&r->u.sema.gpus)) != NULL)
		uvm_sema_pool_unmap_gpu(r, m->gpu);
	(void)uvm_tracker_wait(&r->u.sema.tracker);
	uvm_tracker_deinit(&r->u.sema.tracker);
	uvm_sema_mem_unref(r->u.sema.mem);
	r->u.sema.mem = NULL;
}

/* map the pool's pages read/write/atomic (uncached unless the GPU asked for cached) in a GPU VA space */
NV_STATUS
uvm_sema_pool_map_gpu(struct uvm_range *r, struct uvm_gpu_va_space *gvas)
{
	struct uvm_sema_gpu_map *m;
	uint64_t size = r->core.end - r->core.start + 1, npages = size / PAGE_SIZE, i;
	uint64_t *ptes;
	bool cached = uvm_gpu_mask_test(&r->u.sema.cached_gpus, gvas->gpu->id);
	NV_STATUS status;

	TAILQ_FOREACH(m, &r->u.sema.gpus, link)
		if (m->gpu == gvas->gpu)
			return (NV_OK);
	m = malloc(sizeof(*m), M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	m->gpu = gvas->gpu;
	m->cached = cached;
	status = uvm_pt_range_vec_init(gvas->tree, r->core.start, size, UVM_PAGE_SIZE_4K, true, &m->ptes);
	if (status != NV_OK) {
		free(m, M_NVIDIA_UVM);
		return (status);
	}
	ptes = malloc(sizeof(uint64_t) * npages, M_NVIDIA_UVM, M_WAITOK);
	for (i = 0; i < npages; i++) {
		uint64_t addr = uvm_gpu_dma_address(gvas->gpu, r->u.sema.mem->bus + i * PAGE_SIZE);

		ptes[i] = uvm_page_tree_pte(gvas->tree, addr, UVM_APERTURE_SYS, UVM_PROT_READ_WRITE_ATOMIC, !cached);
	}
	status = uvm_pt_range_vec_write(gvas->tree, &m->ptes, ptes, UVM_MEMBAR_SYS, &r->u.sema.tracker);
	free(ptes, M_NVIDIA_UVM);
	if (status == NV_OK)
		status = uvm_tracker_wait(&r->u.sema.tracker);
	if (status != NV_OK) {
		uvm_pt_range_vec_deinit(gvas->tree, &m->ptes);
		free(m, M_NVIDIA_UVM);
		return (status);
	}
	TAILQ_INSERT_TAIL(&r->u.sema.gpus, m, link);
	return (NV_OK);
}

/* the pool's memory: shared by the range and the user mapping's pager object */
struct uvm_sema_mem *
uvm_sema_mem_ref(struct uvm_sema_mem *mem)
{
	refcount_acquire(&mem->refs);
	return (mem);
}

void
uvm_sema_mem_unref(struct uvm_sema_mem *mem)
{
	if (mem == NULL || !refcount_release(&mem->refs))
		return;
	bus_dmamap_unload(mem->tag, mem->map);
	bus_dmamem_free(mem->tag, mem->kva, mem->map);
	if (mem->own_tag)
		bus_dma_tag_destroy(mem->tag);
	free(mem, M_NVIDIA_UVM);
}

static void
uvm_sema_dma_cb(void *arg, bus_dma_segment_t *segs, int nseg, int error)
{
	bus_addr_t *out = arg;

	*out = (error == 0 && nseg == 1) ? segs[0].ds_addr : 0;
}

/* contiguous, zeroed DMA memory for a pool, within the first registered GPU's window (or any) */
struct uvm_sema_mem *
uvm_sema_mem_alloc(struct uvm_gpu *first_gpu, size_t bytes)
{
	struct uvm_sema_mem *mem;
	bus_dma_tag_t parent = NULL;
	bus_addr_t limit = BUS_SPACE_MAXADDR;
	int error;

	mem = malloc(sizeof(*mem), M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	refcount_init(&mem->refs, 1);
	mem->bytes = bytes;
	if (first_gpu != NULL) {
		parent = bus_get_dma_tag((device_t)first_gpu->platform.dev);
		limit = first_gpu->platform.dma_addressable_limit;
	}
	error = bus_dma_tag_create(parent, PAGE_SIZE, 0, limit, BUS_SPACE_MAXADDR, NULL, NULL, bytes, 1, bytes, 0,
	    NULL, NULL, &mem->tag);
	if (error != 0) {
		free(mem, M_NVIDIA_UVM);
		return (NULL);
	}
	mem->own_tag = true;
	error = bus_dmamem_alloc(mem->tag, &mem->kva, BUS_DMA_WAITOK | BUS_DMA_ZERO | BUS_DMA_COHERENT, &mem->map);
	if (error != 0) {
		bus_dma_tag_destroy(mem->tag);
		free(mem, M_NVIDIA_UVM);
		return (NULL);
	}
	error = bus_dmamap_load(mem->tag, mem->map, mem->kva, bytes, uvm_sema_dma_cb, &mem->bus, BUS_DMA_NOWAIT);
	if (error != 0 || mem->bus == 0) {
		bus_dmamem_free(mem->tag, mem->kva, mem->map);
		bus_dma_tag_destroy(mem->tag);
		free(mem, M_NVIDIA_UVM);
		return (NULL);
	}
	return (mem);
}

/* validate the per-GPU attributes of a pool: registered GPUs, valid enumerations, at most one cached */
static NV_STATUS
uvm_sema_pool_check_attrs(struct uvm_va_space *vas, const UVM_ALLOC_SEMAPHORE_POOL_PARAMS *p,
    struct uvm_gpu_mask *cached, struct uvm_gpu **first_gpu)
{
	struct uvm_gpu *gpu;
	unsigned ncached = 0;
	uint64_t i;
	int j;

	memset(cached, 0, sizeof(*cached));
	*first_gpu = NULL;
	sx_slock(&vas->lock);
	for (i = 0; i < p->gpuAttributesCount; i++) {
		const UvmGpuMappingAttributes *a = &p->perGpuAttributes[i];

		if (!uvm_attrs_valid(a)) {
			sx_sunlock(&vas->lock);
			return (NV_ERR_INVALID_ARGUMENT);
		}
		gpu = uvm_vas_gpu_locked(vas, &a->gpuUuid);
		if (gpu == NULL) {
			sx_sunlock(&vas->lock);
			return (NV_ERR_INVALID_DEVICE);
		}
		if (a->gpuCachingType == UvmGpuCachingTypeForceCached) {
			uvm_gpu_mask_set(cached, gpu->id);
			ncached++;
		}
	}
	for (j = UVM_ID_GPU_FIRST; j <= UVM_ID_GPU_LAST && *first_gpu == NULL; j++)
		*first_gpu = vas->gpus[j];
	sx_sunlock(&vas->lock);
	return (ncached > 1 ? NV_ERR_INVALID_ARGUMENT : NV_OK);
}

/*
 * uvm_vas_alloc_semaphore_pool - 01 section 5.6: zeroed system memory,
 * mapped on every registered GPU that has a GPU VA space, mappable on the
 * CPU through mmap of exactly this range.
 */
NV_STATUS
uvm_vas_alloc_semaphore_pool(struct uvm_va_space *vas, void *params)
{
	UVM_ALLOC_SEMAPHORE_POOL_PARAMS *p = params;
	struct uvm_range *r;
	struct uvm_sema_mem *mem;
	struct uvm_gpu_mask cached;
	struct uvm_gpu *first_gpu;
	NV_STATUS status;
	int j;

	if (!uvm_interval_ok(p->base, p->length, PAGE_SIZE))
		return (NV_ERR_INVALID_ADDRESS);
	if (p->gpuAttributesCount > UVM_MAX_GPUS)
		return (NV_ERR_INVALID_ARGUMENT);
	status = uvm_sema_pool_check_attrs(vas, p, &cached, &first_gpu);
	if (status != NV_OK)
		return (status);
	mem = uvm_sema_mem_alloc(first_gpu, p->length);
	if (mem == NULL)
		return (NV_ERR_NO_MEMORY);

	sx_xlock(&vas->lock);
	status = uvm_range_create(vas, UVM_RANGE_SEMA_POOL, p->base, p->base + p->length - 1, &r);
	if (status != NV_OK) {
		sx_xunlock(&vas->lock);
		uvm_sema_mem_unref(mem);
		return (status);
	}
	r->u.sema.mem = mem;
	r->u.sema.cached_gpus = cached;
	sx_downgrade(&vas->lock);
	/* map on every GPU with a GPU VA space; later GPU VA spaces map it when they register */
	for (j = UVM_ID_GPU_FIRST; j <= UVM_ID_GPU_LAST && status == NV_OK; j++) {
		if (vas->gvas[j] != NULL && !vas->gvas[j]->dead)
			status = uvm_sema_pool_map_gpu(r, vas->gvas[j]);
	}
	sx_sunlock(&vas->lock);
	if (status != NV_OK) {
		sx_xlock(&vas->lock);
		uvm_sema_pool_destroy(r);
		uvm_core_range_remove(&vas->ranges, &r->core);
		sx_xunlock(&vas->lock);
		free(r, M_NVIDIA_UVM);
	}
	return (status);
}
