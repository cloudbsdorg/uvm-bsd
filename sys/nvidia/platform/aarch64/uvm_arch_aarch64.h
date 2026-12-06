/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_arch_aarch64.h - the CPU-architecture hooks of the channel code.
 */

#ifndef UVM_ARCH_AARCH64_H
#define UVM_ARCH_AARCH64_H

/*
 * order the CPU's writes to the pushbuffer, GPFIFO and GP_PUT before the doorbell write: the doorbell is
 * Device memory on arm64, so a full system barrier (dsb sy) is needed, not a store barrier
 */
static inline void
uvm_doorbell_barrier(void)
{
	__asm __volatile("dsb sy" ::: "memory");
}

#endif /* UVM_ARCH_AARCH64_H */
