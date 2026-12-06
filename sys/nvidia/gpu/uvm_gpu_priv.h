/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 SkunkWerks, GmbH
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_gpu_priv.h - what the GPU files share
 */

#ifndef UVM_GPU_PRIV_H
#define UVM_GPU_PRIV_H

#include "uvm.h"

NV_STATUS uvm_pma_evict_pages(void *data, NvU64 page_size, NvU64 *pages, NvU32 count, NvU64 phys_begin, NvU64 phys_end,
    NvU32 mem_type);
NV_STATUS uvm_pma_evict_range(void *data, NvU64 phys_begin, NvU64 phys_end, NvU32 mem_type);

#endif /* UVM_GPU_PRIV_H */
