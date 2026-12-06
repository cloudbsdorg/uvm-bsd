/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_va_space_priv.h - the helpers the VA space files share (they were file-local before uvm_va_space.c was split by concern)
 */

#ifndef UVM_VA_SPACE_PRIV_H
#define UVM_VA_SPACE_PRIV_H

/*
 * Locking rule of every file in this directory (uvm-spec r1, 08): RM is never called with the VA space lock
 * held for write.  An operation that needs both runs in phases: validate and take references under the lock,
 * call RM without it, then take the lock again and re-validate before it publishes the result.
 *
 * Scope of phase 1: no peers, one GPU VA space per GPU per VA space, every range type libcuda needs for
 * cudaMalloc, cudaMemcpy and kernel launches.  The helpers below were file-local before uvm_va_space.c was
 * split by concern, and are shared by the files of this directory only.
 */

#include "uvm.h"

void uvm_range_teardown(struct uvm_range *r);
void uvm_va_space_mm_shutdown(struct uvm_va_space *vas);
void uvm_ext_range_destroy(struct uvm_range *r);
void uvm_sema_pool_destroy(struct uvm_range *r);
void uvm_sked_range_destroy(struct uvm_range *r);
void uvm_ext_range_unmap_gpu(struct uvm_range *r, struct uvm_gpu *gpu);
struct uvm_gpu *uvm_vas_gpu_locked(struct uvm_va_space *vas, const NvProcessorUuid *uuid);
void uvm_user_channel_detach(struct uvm_user_channel *ch);
void uvm_user_channel_stop(struct uvm_user_channel *ch);
bool uvm_interval_ok(uint64_t base, uint64_t length, uint64_t align);
bool uvm_attrs_valid(const UvmGpuMappingAttributes *a);
struct uvm_sema_mem *uvm_sema_mem_alloc(struct uvm_gpu *first_gpu, size_t bytes);
NV_STATUS uvm_sema_pool_map_gpu(struct uvm_range *r, struct uvm_gpu_va_space *gvas);
struct uvm_ext_gpu_state *uvm_ext_gpu_state(struct uvm_range *r, struct uvm_gpu *gpu, bool create);
NV_STATUS uvm_ext_map_one(struct uvm_va_space *vas, struct uvm_range *r, const UvmGpuMappingAttributes *a,
    const UVM_MAP_EXTERNAL_ALLOCATION_PARAMS *p);
void uvm_ext_mapping_destroy(struct uvm_ext_gpu_state *s, struct uvm_ext_mapping *m, struct uvm_gpu_va_space *gvas);
NV_STATUS uvm_ext_unmap_overlap(struct uvm_range *r, struct uvm_ext_gpu_state *s, struct uvm_gpu_va_space *gvas,
    uint64_t start, uint64_t end);
void uvm_sema_pool_unmap_gpu(struct uvm_range *r, struct uvm_gpu *gpu);

#endif /* UVM_VA_SPACE_PRIV_H */
