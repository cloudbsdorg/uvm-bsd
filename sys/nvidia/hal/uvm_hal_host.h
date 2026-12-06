/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_hal_host.h - pure encoders for the host methods: semaphores, memory operations, TLB invalidates, MMU fault replay and cancel
 */

#ifndef _UVM_HAL_HOST_H_
#define	_UVM_HAL_HOST_H_

#include <sys/types.h>
#ifndef _KERNEL
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#endif

#include "nvidia/hal/uvm_hal_regs.h"

/* ---- host methods ---- */

static inline size_t
uvm_host_set_object(uint32_t *w, uint32_t subch, uint32_t class_num)
{
	w[0] = uvm_method_header(UVM_METHOD_INCR, subch, UVM_HOST_SET_OBJECT, 1);
	w[1] = class_num;
	return (2);
}

/* a NOP header whose count skips `words` inline data words that follow it */
static inline size_t
uvm_host_nop_header(uint32_t *w, uint32_t words)
{
	w[0] = uvm_method_header(UVM_METHOD_NONINCR, UVM_SUBCH_HOST, UVM_HOST_NOP, words);
	return (1);
}

static inline size_t
uvm_host_wfi(uint32_t *w)
{
	w[0] = uvm_method_header(UVM_METHOD_INCR, UVM_SUBCH_HOST, UVM_HOST_WFI, 1);
	w[1] = 0;
	return (2);
}

#define	UVM_HOST_SEM_MAX_WORDS	6
#define	UVM_HOST_SEM_OP_ACQUIRE		0u
#define	UVM_HOST_SEM_OP_RELEASE		1u
#define	UVM_HOST_SEM_OP_ACQ_CIRC_GEQ	3u
#define	UVM_HOST_SEM_ACQUIRE_SWITCH_TSG	(1u << 12)
#define	UVM_HOST_SEM_RELEASE_WFI	(1u << 20)
#define	UVM_HOST_SEM_PAYLOAD_64BIT	(1u << 24)
#define	UVM_HOST_SEM_RELEASE_TIMESTAMP	(1u << 25)

static inline size_t
uvm_host_semaphore_group(uint32_t *w, uint64_t va, uint32_t payload, uint32_t execute)
{
	w[0] = uvm_method_header(UVM_METHOD_INCR, UVM_SUBCH_HOST, UVM_HOST_SEM_ADDR_LO, 5);
	w[1] = (uint32_t)va & ~3u;
	w[2] = (uint32_t)(va >> 32) & 0x1FFFFFFu;
	w[3] = payload;
	w[4] = 0;
	w[5] = execute;
	return (6);
}

/* release(va, payload): 32-bit payload, no WFI, no timestamp */
static inline size_t
uvm_host_semaphore_release(uint32_t *w, uint64_t va, uint32_t payload)
{
	return (uvm_host_semaphore_group(w, va, payload, UVM_HOST_SEM_OP_RELEASE));
}

/* acquire(va, payload): circular greater-or-equal, yield the TSG while waiting */
static inline size_t
uvm_host_semaphore_acquire(uint32_t *w, uint64_t va, uint32_t payload)
{
	return (uvm_host_semaphore_group(w, va, payload,
	    UVM_HOST_SEM_OP_ACQ_CIRC_GEQ | UVM_HOST_SEM_ACQUIRE_SWITCH_TSG));
}

#define	UVM_MEM_OP_MAX_WORDS	5

static inline size_t
uvm_host_mem_op(uint32_t *w, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
	w[0] = uvm_method_header(UVM_METHOD_INCR, UVM_SUBCH_HOST, UVM_HOST_MEM_OP_A, 4);
	w[1] = a;
	w[2] = b;
	w[3] = c;
	w[4] = d;
	return (5);
}

/* membar system (type 0) or GPU (type 1) */
static inline size_t
uvm_host_membar(uint32_t *w, uvm_membar_t membar)
{
	return (uvm_host_mem_op(w, 0, 0, membar == UVM_MEMBAR_GPU ? 1u : 0u,
	    UVM_MEM_OP_MEMBAR << 27));
}

/* the "page table level" field: value = level base - UVM depth (base 6 for MMU v3, 5 for v2) */
static inline uint32_t
uvm_host_tlb_level(uint32_t depth, uint32_t mmu_version)
{
	uint32_t base = mmu_version == 3 ? 6u : 5u;

	return (depth >= base ? 0u : base - depth);
}

/* MEM_OP_C PDB fields: aperture 11:10, address bits 31:12 = (phys >> 12) low 20 bits */
static inline uint32_t
uvm_host_pdb_c(const struct uvm_pdb *pdb)
{
	uint32_t c = ((uint32_t)(pdb->phys >> 12) & 0xFFFFFu) << 12;

	c |= (pdb->vidmem ? UVM_HW_APERTURE_VID : UVM_HW_APERTURE_SYS_COHERENT) << 10;
	return (c);
}

/* MEM_OP_D PDB high bits 26:0 = (phys >> 12) >> 20 */
static inline uint32_t
uvm_host_pdb_d(const struct uvm_pdb *pdb)
{
	return ((uint32_t)((pdb->phys >> 12) >> 20) & 0x7FFFFFFu);
}

#define	UVM_MEM_OP_A_SCOPE_NON_LINK	(2u << 6)
#define	UVM_MEM_OP_A_SYSMEMBAR		(1u << 11)
#define	UVM_MEM_OP_C_PDB_ALL		(1u << 0)
#define	UVM_MEM_OP_C_GPC_DISABLE	(1u << 1)
#define	UVM_MEM_OP_C_ACK_GLOBALLY	(1u << 5)

/*
 * TLB invalidate all entries of one PDB down from `depth` (0 = root).  The
 * system membar is folded into the invalidate (sysmembar bit); any membar
 * asks for a global acknowledgement.  With the host class this implementation drives, no
 * standalone membar follows (12 section 3).
 */
static inline size_t
uvm_host_tlb_invalidate_all(uint32_t *w, const struct uvm_pdb *pdb, uint32_t depth,
    uvm_membar_t membar, uint32_t mmu_version)
{
	uint32_t a = UVM_MEM_OP_A_SCOPE_NON_LINK;
	uint32_t c = uvm_host_pdb_c(pdb) | (uvm_host_tlb_level(depth, mmu_version) << 7);

	if (membar == UVM_MEMBAR_SYS)
		a |= UVM_MEM_OP_A_SYSMEMBAR;
	if (membar != UVM_MEMBAR_NONE)
		c |= UVM_MEM_OP_C_ACK_GLOBALLY;
	return (uvm_host_mem_op(w, a, 0, c, (UVM_MEM_OP_TLB_INVALIDATE << 27) | uvm_host_pdb_d(pdb)));
}

/*
 * uvm_tlb_invalidation_size - log2 of the number of 4K pages of the
 * smallest naturally aligned power-of-two block that covers [base,
 * base+size): the hardware aligns the target address down to the block,
 * so a block that covers the unaligned range is not enough on its own.
 * Returns 64 when no block below the whole address space covers it.
 * Time:  O(64).  Space: O(1).
 */
static inline uint32_t
uvm_tlb_invalidation_size(uint64_t base, uint64_t size)
{
	uint64_t first = base >> 12;
	uint64_t last = (base + size - 1) >> 12;	/* inclusive */
	uint32_t l;

	if (size == 0 || base + size - 1 < base)
		return (64);
	for (l = 0; l < 52; l++) {
		uint64_t block = 1ull << l;
		uint64_t start = first & ~(block - 1);

		if (start + block - 1 >= last)
			return (l);
	}
	return (64);
}

/* TLB invalidate the entries covering [base, base+size) (targeted, operation 10) */
static inline size_t
uvm_host_tlb_invalidate_va(uint32_t *w, const struct uvm_pdb *pdb, uint32_t depth, uint64_t base,
    uint64_t size, uvm_membar_t membar, uint32_t mmu_version)
{
	uint32_t l = uvm_tlb_invalidation_size(base, size);
	uint32_t a, c;

	if (l >= 52)
		return (uvm_host_tlb_invalidate_all(w, pdb, depth, membar, mmu_version));
	a = (l & 0x3Fu) | UVM_MEM_OP_A_SCOPE_NON_LINK | (((uint32_t)(base >> 12) & 0xFFFFFu) << 12);
	if (membar == UVM_MEMBAR_SYS)
		a |= UVM_MEM_OP_A_SYSMEMBAR;
	c = uvm_host_pdb_c(pdb) | (uvm_host_tlb_level(depth, mmu_version) << 7);
	if (membar != UVM_MEMBAR_NONE)
		c |= UVM_MEM_OP_C_ACK_GLOBALLY;
	return (uvm_host_mem_op(w, a, (uint32_t)(base >> 32), c,
	    (UVM_MEM_OP_TLB_INVALIDATE_TARGETED << 27) | uvm_host_pdb_d(pdb)));
}

/* replay faults: a targeted invalidate of VA 0 on a dummy PDB, PTE level only, replay field set */
static inline size_t
uvm_host_replay_faults(uint32_t *w, uvm_replay_t replay)
{
	uint32_t c = ((uint32_t)replay << 2) | (1u << 7) | (UVM_HW_APERTURE_VID << 10);

	return (uvm_host_mem_op(w, 0, 0, c, UVM_MEM_OP_TLB_INVALIDATE_TARGETED << 27));
}

/*
 * cancel the faults of one MMU engine at one 4K page: REPLAY field 5
 * (CANCEL_VA_GLOBAL), access type in the level field, the engine id in
 * MEM_OP_A (9 bits with MMU version 3, 7 with version 2).
 */
static inline size_t
uvm_host_cancel_faults_va(uint32_t *w, const struct uvm_pdb *pdb, uint64_t fault_va,
    uint32_t mmu_engine_id, uvm_cancel_access_t access, uint32_t engine_id_bits)
{
	uint32_t mask = (1u << engine_id_bits) - 1u;
	uint32_t a = (mmu_engine_id & mask) | (((uint32_t)(fault_va >> 12) & 0xFFFFFu) << 12);
	uint32_t c = uvm_host_pdb_c(pdb) | (5u << 2) | ((uint32_t)access << 7);

	return (uvm_host_mem_op(w, a, (uint32_t)(fault_va >> 32), c,
	    (UVM_MEM_OP_TLB_INVALIDATE_TARGETED << 27) | uvm_host_pdb_d(pdb)));
}

/* L2 invalidate of the system (or peer) aperture, bracketed by system membars */
#define	UVM_HOST_L2_INVALIDATE_MAX_WORDS	(3 * UVM_MEM_OP_MAX_WORDS)
static inline size_t
uvm_host_l2_invalidate(uint32_t *w, int peer)
{
	size_t n = 0;

	n += uvm_host_membar(w + n, UVM_MEMBAR_SYS);
	n += uvm_host_mem_op(w + n, 0, 0, 0,
	    (peer ? UVM_MEM_OP_L2_PEERMEM_INVALIDATE : UVM_MEM_OP_L2_SYSMEM_INVALIDATE) << 27);
	n += uvm_host_membar(w + n, UVM_MEMBAR_SYS);
	return (n);
}

/* clear-faulted software method: instance pointer and aperture, type (0 PBDMA, 1 engine) */
static inline size_t
uvm_sw_clear_faulted(uint32_t *w, uint64_t inst_phys, uvm_aperture_t inst_aperture, int engine_faulted)
{
	uint32_t a = ((uint32_t)(inst_phys >> 12) & 0xFFFFFu) << 12;

	a |= inst_aperture == UVM_APERTURE_VID ? UVM_HW_APERTURE_VID : UVM_HW_APERTURE_SYS_COHERENT;
	if (engine_faulted)
		a |= 1u << 2;
	w[0] = uvm_method_header(UVM_METHOD_INCR, UVM_SUBCH_SW, UVM_SW_CLEAR_FAULTED_A, 2);
	w[1] = a;
	w[2] = (uint32_t)(inst_phys >> 32);
	return (3);
}

#endif /* _UVM_HAL_HOST_H_ */
