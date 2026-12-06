/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 SkunkWerks, GmbH
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_gpu_support.c - what the GPU object needs around it: DMA memory the GPU reads, the instance
 * pointer table, the PMA eviction callbacks and the GPU lookup
 */

#include "uvm.h"
#include "nvidia/gpu/uvm_gpu_priv.h"

static void
uvm_dma_cb(void *arg, bus_dma_segment_t *segs, int nseg, int error)
{
	bus_addr_t *out = arg;

	*out = (error == 0 && nseg == 1) ? segs[0].ds_addr : 0;
}

/*
 * uvm_gpu_sysmem_alloc - `bytes` of zeroed, physically contiguous system
 * memory within the GPU's DMA window, with its bus address.
 */
NV_STATUS
uvm_gpu_sysmem_alloc(struct uvm_gpu *gpu, size_t bytes, void **kva, bus_dmamap_t *map, bus_addr_t *bus)
{
	int error;

	if (!uvm_sysmem_size_ok(bytes))
		return (NV_ERR_INVALID_ARGUMENT);
	error = bus_dmamem_alloc(gpu->dmat, kva, BUS_DMA_WAITOK | BUS_DMA_ZERO | BUS_DMA_COHERENT, map);
	if (error != 0)
		return (NV_ERR_NO_MEMORY);
	*bus = 0;
	error = bus_dmamap_load(gpu->dmat, *map, *kva, bytes, uvm_dma_cb, bus, BUS_DMA_NOWAIT);
	if (error != 0 || *bus == 0) {
		bus_dmamem_free(gpu->dmat, *kva, *map);
		*kva = NULL;
		return (NV_ERR_NO_MEMORY);
	}
	if (*bus + bytes - 1 > gpu->platform.dma_addressable_limit) {
		bus_dmamap_unload(gpu->dmat, *map);
		bus_dmamem_free(gpu->dmat, *kva, *map);
		*kva = NULL;
		return (NV_ERR_NO_MEMORY);
	}
	return (NV_OK);
}

void
uvm_gpu_sysmem_free(struct uvm_gpu *gpu, void *kva, bus_dmamap_t map, size_t bytes)
{
	(void)bytes;
	if (kva == NULL)
		return;
	bus_dmamap_unload(gpu->dmat, map);
	bus_dmamem_free(gpu->dmat, kva, map);
}

/* the address the GPU puts on the bus: the bus address minus RM's DMA window start (09 section 2.4) */
uint64_t
uvm_gpu_dma_address(const struct uvm_gpu *gpu, bus_addr_t bus)
{
	return ((uint64_t)bus - gpu->platform.dma_addressable_start);
}

void
uvm_gpu_instance_add(struct uvm_gpu *gpu, struct uvm_user_channel *ch)
{
	struct uvm_instance_entry *e;

	e = malloc(sizeof(*e), M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	e->inst_phys = ch->inst_phys;
	e->aperture = ch->inst_aperture;
	e->channel = ch;
	mtx_lock(&gpu->instance_lock);
	TAILQ_INSERT_TAIL(&gpu->instances, e, link);
	ch->in_instance_table = true;
	mtx_unlock(&gpu->instance_lock);
}

void
uvm_gpu_instance_remove(struct uvm_gpu *gpu, struct uvm_user_channel *ch)
{
	struct uvm_instance_entry *e, *found = NULL;

	mtx_lock(&gpu->instance_lock);
	TAILQ_FOREACH(e, &gpu->instances, link) {
		if (e->channel == ch) {
			found = e;
			break;
		}
	}
	if (found != NULL)
		TAILQ_REMOVE(&gpu->instances, found, link);
	ch->in_instance_table = false;
	mtx_unlock(&gpu->instance_lock);
	free(found, M_NVIDIA_UVM);
}

/* the user channel behind an instance pointer, with a reference, or NULL for a stale entry */
struct uvm_user_channel *
uvm_gpu_instance_lookup(struct uvm_gpu *gpu, uint64_t inst_phys, uvm_aperture_t ap)
{
	struct uvm_instance_entry *e;
	struct uvm_user_channel *ch = NULL;

	mtx_lock(&gpu->instance_lock);
	TAILQ_FOREACH(e, &gpu->instances, link) {
		if (e->inst_phys == inst_phys && e->aperture == ap) {
			ch = uvm_user_channel_ref(e->channel);
			break;
		}
	}
	mtx_unlock(&gpu->instance_lock);
	return (ch);
}

NV_STATUS
uvm_pma_evict_pages(void *data, NvU64 page_size, NvU64 *pages, NvU32 count, NvU64 phys_begin, NvU64 phys_end,
    NvU32 mem_type)
{
	(void)data; (void)page_size; (void)pages; (void)count; (void)phys_begin; (void)phys_end; (void)mem_type;
	return (NV_ERR_NO_MEMORY);
}

NV_STATUS
uvm_pma_evict_range(void *data, NvU64 phys_begin, NvU64 phys_end, NvU32 mem_type)
{
	(void)data; (void)phys_begin; (void)phys_end; (void)mem_type;
	return (NV_OK);	/* nothing of ours lies in any range */
}

struct uvm_gpu *
uvm_gpu_lookup_uuid_locked(const NvProcessorUuid *uuid)
{
	int i;

	for (i = UVM_ID_GPU_FIRST; i <= UVM_ID_GPU_LAST; i++)
		if (uvm.gpus[i] != NULL && uvm_uuid_eq(&uvm.gpus[i]->uuid, uuid))
			return (uvm.gpus[i]);
	return (NULL);
}
