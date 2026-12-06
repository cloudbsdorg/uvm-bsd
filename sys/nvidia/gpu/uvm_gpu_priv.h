/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 SkunkWerks, GmbH
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_gpu_priv.h - what the GPU files share
 */

#ifndef UVM_GPU_PRIV_H
#define UVM_GPU_PRIV_H

/*
 * Phase-1 shape.  The GPU's internal page tree (flat identity mappings for
 * copies by virtual address) is not created: on the generation driven so far the
 * copy engine addresses video and system memory physically (04 section 3), the
 * pushbuffer and semaphores are addressed through RM's own mappings in the
 * internal address space, and page tables are written physically.  RM's
 * page directory for the internal address space therefore stays in place.
 * The GPU memory manager (PMM) does not exist yet either: nothing in phase
 * 1 allocates video memory, so the PMA eviction callbacks registered here
 * answer that they have nothing to give.  A GPU without video memory (an
 * integrated GPU) has no PMA at all: RM answers NV_ERR_OBJECT_NOT_FOUND for the
 * PMA object there, gpu->pma stays NULL and no callback is registered
 * (uvm_fb_state.h has the rule).
 */

#include "uvm.h"

NV_STATUS uvm_pma_evict_pages(void *data, NvU64 page_size, NvU64 *pages, NvU32 count, NvU64 phys_begin, NvU64 phys_end,
    NvU32 mem_type);
NV_STATUS uvm_pma_evict_range(void *data, NvU64 phys_begin, NvU64 phys_end, NvU32 mem_type);

#endif /* UVM_GPU_PRIV_H */
