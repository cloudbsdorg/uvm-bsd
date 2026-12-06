/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_pte_fields.h - the named bit fields of the two page table formats of uvm-spec r1, 05-page-tables.md:
 * where each field of a PDE or PTE sits and the geometry of a table.  uvm_pte.h builds the entries from these;
 * nothing there writes a bare mask or shift.  Three kinds of constant, told apart by name:
 *   *_SHIFT                   the bit position of a field: shift a value left by it to put it in the entry
 *   *_MASK                    a mask that is already in place in the entry (address masks) or, for the table
 *                             geometry, a mask of the bits of an index after shifting the VA right
 *   *_CODE                    the value of a small field, to be shifted by the field's *_SHIFT
 *   everything else (flags)   a bit or a field value already in place, OR-ed into the entry as it is
 */

#ifndef _UVM_PTE_FIELDS_H_
#define	_UVM_PTE_FIELDS_H_

/* ---- fields common to both formats ---- */

#define	UVM_PTE_VALID			1ULL		/* bit 0 of a PTE; clear in a PDE */
#define	UVM_PTE_APERTURE_SHIFT		1		/* aperture code, bits 2:1 */
#define	UVM_PDE_APERTURE_VIDEO		1ULL		/* PDE aperture codes: 1 video, 2 coherent system */
#define	UVM_PDE_APERTURE_SYSTEM		2ULL
#define	UVM_PEER_ID_MASK		7ULL		/* a peer id is three bits */

/* ---- version 3 (05 section 1.2, PCF table 12 section 7) ---- */

#define	UVM_PTE3_PCF_SHIFT		3		/* PCF, bits 5:3 of a PDE and 7:3 of a PTE */
#define	UVM_PTE3_PDE_PCF_VALID_UNCACHED_ATS (1ULL << UVM_PTE3_PCF_SHIFT)	/* PDE PCF 1: valid, uncached, ATS allowed */
#define	UVM_PTE3_PDE_ADDR_MASK		0x000FFFFFFFFFF000ULL	/* table address, bits 51:12 */
#define	UVM_PTE3_DUAL_BIG_ADDR_MASK	0x000FFFFFFFFFFF00ULL	/* big half of a dual PDE, address bits 51:8 */
#define	UVM_PTE3_PCF_UNCACHED		(1ULL << 0)	/* PCF bits of a valid PTE */
#define	UVM_PTE3_PCF_READ_ONLY		(1ULL << 2)
#define	UVM_PTE3_PCF_ATOMIC_DISABLE	(1ULL << 3)
#define	UVM_PTE3_PCF_SPARSE_CODE	1ULL		/* PCF codes of an invalid PTE: 1 sparse, 3 no valid 4K page */
#define	UVM_PTE3_PCF_NO_VALID_4K_CODE	3ULL
#define	UVM_PTE3_KIND_SHIFT		8		/* kind, bits 11:8 */
#define	UVM_PTE3_ADDR_MASK_VIDEO	0x000000FFFFFFF000ULL	/* video memory address, bits 39:12 */
#define	UVM_PTE3_ADDR_MASK_SYSTEM	0x000FFFFFFFFFF000ULL	/* system and peer address, bits 51:12 */
#define	UVM_PTE3_PEER_ID_SHIFT		61		/* peer id, bits 63:61 */

/* ---- version 2 (05 section 1.1) ---- */

#define	UVM_PTE2_PDE_VOLATILE		(1ULL << 3)	/* PDE: volatile bit */
#define	UVM_PTE2_PDE_ADDR_SHIFT		8		/* table address (addr >> 12) at bit 8 */
#define	UVM_PTE2_DUAL_BIG_ADDR_DROP_BITS 8		/* big half of a dual PDE: the address drops its low 8 bits ... */
#define	UVM_PTE2_DUAL_BIG_ADDR_SHIFT	4		/* ... and the rest sits at bit 4 */
#define	UVM_PTE2_PTE_VOLATILE		(1ULL << 3)	/* PTE flag bits */
#define	UVM_PTE2_PTE_PRIVILEGE		(1ULL << 5)
#define	UVM_PTE2_PTE_READ_ONLY		(1ULL << 6)
#define	UVM_PTE2_PTE_ATOMIC_DISABLE	(1ULL << 7)
#define	UVM_PTE2_PEER_ID_SHIFT		33		/* peer id, bits 35:33 */
#define	UVM_PTE2_KIND_SHIFT		36		/* kind, bits 43:36 */
#define	UVM_PTE2_PFN_SHIFT		8		/* the page frame number (addr >> 12) at bit 8 */
#define	UVM_PTE2_PFN_MASK_VIDEO		((1ULL << UVM_PTE2_PFN_VIDEO_BITS) - 1)
#define	UVM_PTE2_COMPTAG_SHIFT		44		/* ... and the overflow in the comptagline field, bits 63:44 */
#define	UVM_PTE2_COMPTAG_MASK		0xFFFFFULL
#define	UVM_PTE2_PFN_VIDEO_BITS		25		/* the address field holds 25 bits of a video memory frame number */
#define	UVM_PTE2_PFN_OVERFLOW_SHIFT	UVM_PTE2_PFN_VIDEO_BITS	/* the frame number bits above them */
#define	UVM_PTE2_PFN_MASK_SYSTEM	0x3FFFFFFFFFFFULL	/* 46 bits for system memory */

/* ---- both: the page frame number is the address above the 4K page offset ---- */

#define	UVM_PTE_PFN_SHIFT		12
#define	UVM_PTE_SMALL_ADDR_SHIFT	UVM_PTE_PFN_SHIFT	/* the small half of a dual PDE drops the same 12 bits */

/* ---- geometry (05 section 1 table) ---- */

#define	UVM_MMU_PAGE_SHIFT_4K		12		/* the lowest VA bit a 4K PTE indexes */
#define	UVM_MMU_PAGE_SHIFT_64K		16
#define	UVM_MMU_DUAL_SHIFT		21		/* the dual level indexes VA bits 28:21 */
#define	UVM_MMU_DUAL_INDEX_BITS		8
#define	UVM_MMU_DUAL_INDEX_MASK		((1ULL << UVM_MMU_DUAL_INDEX_BITS) - 1)
#define	UVM_MMU_PDE1_SHIFT		29		/* the lowest VA bit above the dual level; each level above adds 9 */
#define	UVM_MMU_LEVEL_BITS		9		/* a directory or 4K PTE table indexes nine bits */
#define	UVM_MMU_LEVEL_INDEX_MASK	((1ULL << UVM_MMU_LEVEL_BITS) - 1)
#define	UVM_MMU_LEVEL_ENTRIES		(UVM_MMU_LEVEL_INDEX_MASK + 1)
#define	UVM_MMU_DUAL_ENTRIES		(UVM_MMU_DUAL_INDEX_MASK + 1)
#define	UVM_MMU_PTE64K_INDEX_BITS	5		/* the 64K PTE table indexes five bits */
#define	UVM_MMU_PTE64K_INDEX_MASK	((1ULL << UVM_MMU_PTE64K_INDEX_BITS) - 1)
#define	UVM_MMU_PTE64K_ENTRIES		(UVM_MMU_PTE64K_INDEX_MASK + 1)
#define	UVM_MMU_ROOT_INDEX_BITS_V3	1		/* the root of version 3 indexes one bit, version 2 two bits */
#define	UVM_MMU_ROOT_INDEX_BITS_V2	2
#define	UVM_MMU_ROOT_INDEX_MASK_V3	((1ULL << UVM_MMU_ROOT_INDEX_BITS_V3) - 1)
#define	UVM_MMU_ROOT_INDEX_MASK_V2	((1ULL << UVM_MMU_ROOT_INDEX_BITS_V2) - 1)
#define	UVM_MMU_ROOT_ENTRIES_V3		(UVM_MMU_ROOT_INDEX_MASK_V3 + 1)
#define	UVM_MMU_ROOT_ENTRIES_V2		(UVM_MMU_ROOT_INDEX_MASK_V2 + 1)
#define	UVM_MMU_ENTRY_BYTES		8
#define	UVM_MMU_DUAL_ENTRY_BYTES	16
#define	UVM_MMU_DUAL_DEPTH_V3		4		/* the dual level sits above the PDE0 and PTE levels */
#define	UVM_MMU_DUAL_DEPTH_V2		3
#define	UVM_MMU_DEPTHS_V3		(UVM_MMU_DUAL_DEPTH_V3 + 2)	/* PDE4..PDE0 and the PTE level */
#define	UVM_MMU_DEPTHS_V2		(UVM_MMU_DUAL_DEPTH_V2 + 2)	/* PDE3..PDE0 and the PTE level */

#endif /* _UVM_PTE_FIELDS_H_ */
