/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_hal_entries.h - GPFIFO entries and fault buffer entries (04 section 1.2, 12 section 5)
 */

#ifndef _UVM_HAL_ENTRIES_H_
#define	_UVM_HAL_ENTRIES_H_

#include <sys/types.h>
#ifndef _KERNEL
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#endif

#include "nvidia/hal/uvm_hal_regs.h"

/* ---- 1.2 GPFIFO entries ---- */

/* a normal entry: VA bits 31:2 and 39:32, length in words, no sync, main level */
static inline uint64_t
uvm_gpfifo_entry(uint64_t pb_va, uint32_t length_words)
{
	uint32_t lo = (uint32_t)pb_va & ~3u;
	uint32_t hi = ((uint32_t)(pb_va >> 32) & 0xFFu) | ((length_words & 0x1FFFFFu) << 10);

	return ((uint64_t)hi << 32 | lo);
}

/* the control entry that sets a channel's pushbuffer segment base: VA bits 56:40 */
static inline uint64_t
uvm_gpfifo_segment_base_entry(uint64_t pb_va)
{
	uint32_t lo = ((uint32_t)(pb_va >> 40) & 0x1FFFFu) << 8;
	uint32_t hi = 4u;

	return ((uint64_t)hi << 32 | lo);
}

/* ---- 12 section 5: fault buffer entries (class 0xC369, 32 bytes) ---- */

#define	UVM_FAULT_ENTRY_BYTES	32
#define	UVM_FAULT_ENTRY_WORDS	8

typedef enum { UVM_FAULT_CLIENT_GPC = 0, UVM_FAULT_CLIENT_HUB = 1 } uvm_fault_client_type_t;

struct uvm_fault_entry {
	uint64_t	inst_phys;
	uint64_t	fault_address;		/* raw, before canonicalisation */
	uint64_t	timestamp;
	uvm_aperture_t	inst_aperture;
	uint32_t	mmu_engine_id;
	uint8_t		fault_type;
	uint8_t		client_id;
	uint8_t		access_type;
	uint8_t		gpc_id;
	uvm_fault_client_type_t client_type;
	uint8_t		replayable;
	uint8_t		valid;
	uint8_t		protected_mode;
};

static inline uvm_aperture_t
uvm_hw_aperture_to_aperture(uint32_t hw)
{
	return (hw == UVM_HW_APERTURE_VID ? UVM_APERTURE_VID : UVM_APERTURE_SYS);
}

static inline void
uvm_fault_entry_decode(const uint32_t *e, struct uvm_fault_entry *f)
{
	f->inst_aperture = uvm_hw_aperture_to_aperture((e[0] >> 8) & 3u);
	f->inst_phys = ((uint64_t)e[1] << 32) | ((uint64_t)(e[0] >> 12) << 12);
	f->fault_address = ((uint64_t)e[3] << 32) | ((uint64_t)(e[2] >> 12) << 12);
	f->timestamp = ((uint64_t)e[5] << 32) | e[4];
	f->mmu_engine_id = e[6] & 0x1FFu;
	f->fault_type = (uint8_t)(e[7] & 0x1Fu);
	f->replayable = (uint8_t)((e[7] >> 7) & 1u);
	f->client_id = (uint8_t)((e[7] >> 8) & 0x7Fu);
	f->access_type = (uint8_t)((e[7] >> 16) & 0xFu);
	f->client_type = ((e[7] >> 20) & 1u) ? UVM_FAULT_CLIENT_HUB : UVM_FAULT_CLIENT_GPC;
	f->gpc_id = (uint8_t)((e[7] >> 24) & 0x1Fu);
	f->protected_mode = (uint8_t)((e[7] >> 29) & 1u);
	f->valid = (uint8_t)((e[7] >> 31) & 1u);
}

/* the entry's valid bit (word 7 bit 31), for the fetch loop and for clearing it */
#define	UVM_FAULT_ENTRY_VALID_WORD	7
#define	UVM_FAULT_ENTRY_VALID_BIT	(1u << 31)

/* replayable fault GET/PUT registers: PTR 19:0; GET has GETPTR_CORRUPTED 30 and OVERFLOW 31 */
static inline uint32_t
uvm_fault_buffer_get_ptr(uint32_t reg)
{
	return (reg & 0xFFFFFu);
}

static inline int
uvm_fault_buffer_get_overflow(uint32_t reg)
{
	return ((reg >> 31) & 1u);
}

static inline int
uvm_fault_buffer_get_corrupted(uint32_t reg)
{
	return ((reg >> 30) & 1u);
}

/* the GET write: the index plus the two write-one-to-clear status bits */
static inline uint32_t
uvm_fault_buffer_get_write(uint32_t index)
{
	return ((index & 0xFFFFFu) | (1u << 30) | (1u << 31));
}

/* sign-extend a GPU address to the CPU's canonical form of `width` bits */
static inline uint64_t
uvm_canonical_address(uint64_t addr, unsigned width)
{
	uint64_t sign = 1ull << (width - 1);

	addr &= (sign << 1) - 1;
	return ((addr ^ sign) - sign);
}

/* fault types (12 section 5 / 01 section 7.5 numbering is the tools one; these are the hardware codes) */
#define	UVM_HW_FAULT_TYPE_PDE			0u
#define	UVM_HW_FAULT_TYPE_PDE_SIZE		1u
#define	UVM_HW_FAULT_TYPE_PTE			2u
#define	UVM_HW_FAULT_TYPE_VA_LIMIT		3u
#define	UVM_HW_FAULT_TYPE_UNBOUND_INST		4u
#define	UVM_HW_FAULT_TYPE_PRIV			5u
#define	UVM_HW_FAULT_TYPE_RO			6u
#define	UVM_HW_FAULT_TYPE_WO			7u
#define	UVM_HW_FAULT_TYPE_PITCH_MASK		8u
#define	UVM_HW_FAULT_TYPE_WORK_CREATION		9u
#define	UVM_HW_FAULT_TYPE_UNSUPPORTED_APERTURE	10u
#define	UVM_HW_FAULT_TYPE_CC_VIOLATION		11u
#define	UVM_HW_FAULT_TYPE_UNSUPPORTED_KIND	12u
#define	UVM_HW_FAULT_TYPE_REGION_VIOLATION	13u
#define	UVM_HW_FAULT_TYPE_POISONED		14u
#define	UVM_HW_FAULT_TYPE_ATOMIC		15u

#endif /* _UVM_HAL_ENTRIES_H_ */
