/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_hal_regs.h - method stream constants, apertures and the types the encoders share (uvm-spec r1, 04 section 1)
 */

#ifndef _UVM_HAL_REGS_H_
#define	_UVM_HAL_REGS_H_

#include <sys/types.h>
#ifndef _KERNEL
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#endif

/* 1.1 method header: opcode 31:29, count 28:16, subchannel 15:13, address/4 11:0 */
#define	UVM_METHOD_INCR		1u
#define	UVM_METHOD_NONINCR	3u
#define	UVM_METHOD_MAX_COUNT	8191u
#define	UVM_SUBCH_HOST		0u
#define	UVM_SUBCH_CE		4u
#define	UVM_SUBCH_SW		5u

/* host method addresses (bytes) */
#define	UVM_HOST_SET_OBJECT	0x0000u
#define	UVM_HOST_NOP		0x0008u
#define	UVM_HOST_MEM_OP_A	0x0028u
#define	UVM_HOST_MEM_OP_B	0x002Cu
#define	UVM_HOST_MEM_OP_C	0x0030u
#define	UVM_HOST_MEM_OP_D	0x0034u
#define	UVM_HOST_SEM_ADDR_LO	0x005Cu
#define	UVM_HOST_SEM_ADDR_HI	0x0060u
#define	UVM_HOST_SEM_PAYLOAD_LO	0x0064u
#define	UVM_HOST_SEM_PAYLOAD_HI	0x0068u
#define	UVM_HOST_SEM_EXECUTE	0x006Cu
#define	UVM_HOST_WFI		0x0078u

/* copy engine method addresses (bytes), subchannel 4 */
#define	UVM_CE_SET_SEMAPHORE_A		0x0240u
#define	UVM_CE_SET_SEMAPHORE_B		0x0244u
#define	UVM_CE_SET_SEMAPHORE_PAYLOAD	0x0248u
#define	UVM_CE_SET_SRC_PHYS_MODE	0x0260u
#define	UVM_CE_SET_DST_PHYS_MODE	0x0264u
#define	UVM_CE_LAUNCH_DMA		0x0300u
#define	UVM_CE_OFFSET_IN_UPPER		0x0400u
#define	UVM_CE_OFFSET_IN_LOWER		0x0404u
#define	UVM_CE_OFFSET_OUT_UPPER		0x0408u
#define	UVM_CE_OFFSET_OUT_LOWER		0x040Cu
#define	UVM_CE_LINE_LENGTH_IN		0x0418u
#define	UVM_CE_LINE_COUNT		0x041Cu
#define	UVM_CE_SET_MEMORY_SCRUB_PARAMETERS 0x06FCu
#define	UVM_CE_SET_REMAP_CONST_A	0x0700u
#define	UVM_CE_SET_REMAP_CONST_B	0x0704u
#define	UVM_CE_SET_REMAP_COMPONENTS	0x0708u

/* software class 0xC076 methods (clear faulted), subchannel 5 */
#define	UVM_SW_CLASS			0xC076u
#define	UVM_SW_CLEAR_FAULTED_A		0x0110u
#define	UVM_SW_CLEAR_FAULTED_B		0x0114u

/* MEM_OP_D operations */
#define	UVM_MEM_OP_MEMBAR			5u
#define	UVM_MEM_OP_TLB_INVALIDATE		9u
#define	UVM_MEM_OP_TLB_INVALIDATE_TARGETED	10u
#define	UVM_MEM_OP_L2_PEERMEM_INVALIDATE	13u
#define	UVM_MEM_OP_L2_SYSMEM_INVALIDATE		14u

/* the biggest single piece a copy engine launch moves */
#define	UVM_CE_MAX_PIECE	0xFFFFFFFFull

typedef enum { UVM_MEMBAR_NONE = 0, UVM_MEMBAR_GPU = 1, UVM_MEMBAR_SYS = 2 } uvm_membar_t;
typedef enum { UVM_REPLAY_START = 1, UVM_REPLAY_START_ACK_ALL = 2 } uvm_replay_t;
typedef enum { UVM_CANCEL_ACCESS_WRITE_ATOMIC = 6, UVM_CANCEL_ACCESS_ALL = 7 } uvm_cancel_access_t;

/*
 * GPU physical apertures.  PEER0..PEER7 carry the peer id; the PTE and
 * copy-engine encoders turn them into the hardware's aperture codes.
 */
typedef enum {
	UVM_APERTURE_VID = 0,
	UVM_APERTURE_SYS = 1,
	UVM_APERTURE_PEER0 = 2,
	UVM_APERTURE_PEER_MAX = UVM_APERTURE_PEER0 + 8
} uvm_aperture_t;

#define	UVM_APERTURE_IS_PEER(a)	((a) >= UVM_APERTURE_PEER0 && (a) < UVM_APERTURE_PEER_MAX)
#define	UVM_APERTURE_PEER_ID(a)	((unsigned)((a) - UVM_APERTURE_PEER0))

/* an address the copy engine takes: virtual in the internal address space, or physical */
struct uvm_gpu_address {
	uint64_t	address;
	uint8_t		is_virtual;
	uvm_aperture_t	aperture;	/* meaningful when physical */
};

/* a page directory base: physical address and aperture */
struct uvm_pdb {
	uint64_t	phys;
	uint8_t		vidmem;
};

/* hardware aperture codes shared by PDB fields, PTEs and the fault entry */
#define	UVM_HW_APERTURE_VID		0u
#define	UVM_HW_APERTURE_PEER		1u
#define	UVM_HW_APERTURE_SYS_COHERENT	2u
#define	UVM_HW_APERTURE_SYS_NONCOHERENT	3u

static inline uint32_t
uvm_method_header(uint32_t opcode, uint32_t subch, uint32_t addr, uint32_t count)
{
	return ((opcode & 7u) << 29) | ((count & 0x1FFFu) << 16) | ((subch & 7u) << 13) |
	    ((addr >> 2) & 0xFFFu);
}

#endif /* _UVM_HAL_REGS_H_ */
