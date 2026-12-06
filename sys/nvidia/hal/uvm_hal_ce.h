/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_hal_ce.h - pure encoders for the copy engine methods on subchannel 4: copies, memsets, semaphores
 */

#ifndef _UVM_HAL_CE_H_
#define	_UVM_HAL_CE_H_

#include <sys/types.h>
#ifndef _KERNEL
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#endif

#include "nvidia/hal/uvm_hal_regs.h"

/* ---- copy engine methods (subchannel 4) ---- */

#define	UVM_CE_LAUNCH_TRANSFER_NONE		0u
#define	UVM_CE_LAUNCH_TRANSFER_PIPELINED	1u
#define	UVM_CE_LAUNCH_TRANSFER_NON_PIPELINED	2u
#define	UVM_CE_LAUNCH_FLUSH_ENABLE		(1u << 2)
#define	UVM_CE_LAUNCH_SEM_RELEASE		(1u << 3)
#define	UVM_CE_LAUNCH_SEM_RELEASE_TIMESTAMP	(2u << 3)
#define	UVM_CE_LAUNCH_SRC_PITCH			(1u << 7)
#define	UVM_CE_LAUNCH_DST_PITCH			(1u << 8)
#define	UVM_CE_LAUNCH_REMAP_ENABLE		(1u << 10)
#define	UVM_CE_LAUNCH_SRC_PHYSICAL		(1u << 12)
#define	UVM_CE_LAUNCH_DST_PHYSICAL		(1u << 13)
#define	UVM_CE_LAUNCH_REDUCTION_INC		(6u << 14)
#define	UVM_CE_LAUNCH_REDUCTION_UNSIGNED	(1u << 18)
#define	UVM_CE_LAUNCH_REDUCTION_ENABLE		(1u << 19)
#define	UVM_CE_LAUNCH_MEMORY_SCRUB		(1u << 23)
#define	UVM_CE_LAUNCH_FLUSH_TYPE_GPU		(1u << 25)
#define	UVM_CE_LAUNCH_DISABLE_PLC		(1u << 26)

static inline uint32_t
uvm_ce_launch_flush(uvm_membar_t membar)
{
	switch (membar) {
	case UVM_MEMBAR_SYS:	return (UVM_CE_LAUNCH_FLUSH_ENABLE);
	case UVM_MEMBAR_GPU:	return (UVM_CE_LAUNCH_FLUSH_ENABLE | UVM_CE_LAUNCH_FLUSH_TYPE_GPU);
	default:		return (0);
	}
}

static inline size_t
uvm_ce_launch(uint32_t *w, uint32_t value)
{
	w[0] = uvm_method_header(UVM_METHOD_NONINCR, UVM_SUBCH_CE, UVM_CE_LAUNCH_DMA, 1);
	w[1] = value;
	return (2);
}

#define	UVM_CE_SEM_MAX_WORDS	6

static inline size_t
uvm_ce_semaphore_group(uint32_t *w, uint64_t va, uint32_t payload, uint32_t launch)
{
	w[0] = uvm_method_header(UVM_METHOD_INCR, UVM_SUBCH_CE, UVM_CE_SET_SEMAPHORE_A, 3);
	w[1] = (uint32_t)(va >> 32) & 0x1FFFFFFu;
	w[2] = (uint32_t)va;
	w[3] = payload;
	return (4 + uvm_ce_launch(w + 4, launch));
}

/* release(va, payload) with the push's membar as flush type; one-word payload */
static inline size_t
uvm_ce_semaphore_release(uint32_t *w, uint64_t va, uint32_t payload, uvm_membar_t membar)
{
	return (uvm_ce_semaphore_group(w, va, payload,
	    UVM_CE_LAUNCH_TRANSFER_NONE | uvm_ce_launch_flush(membar) | UVM_CE_LAUNCH_SEM_RELEASE |
	    UVM_CE_LAUNCH_DISABLE_PLC));
}

/* release with timestamp: the GPU writes payload plus an 8-byte timestamp (16 bytes) */
static inline size_t
uvm_ce_semaphore_timestamp(uint32_t *w, uint64_t va, uvm_membar_t membar)
{
	return (uvm_ce_semaphore_group(w, va, 0xdeadbeefu,
	    UVM_CE_LAUNCH_TRANSFER_NONE | uvm_ce_launch_flush(membar) |
	    UVM_CE_LAUNCH_SEM_RELEASE_TIMESTAMP | UVM_CE_LAUNCH_DISABLE_PLC));
}

/* SET_*_PHYS_MODE data: target 1:0 (0 local FB, 1 coherent sysmem, 3 peer), peer id 8:6 */
static inline uint32_t
uvm_ce_phys_mode(uvm_aperture_t aperture)
{
	if (aperture == UVM_APERTURE_VID)
		return (0);
	if (aperture == UVM_APERTURE_SYS)
		return (1);
	return (3u | (UVM_APERTURE_PEER_ID(aperture) << 6));
}

/* the pieces of a copy or memset: offsets group, line length, launch */
static inline size_t
uvm_ce_piece_x(uint32_t *w, uint64_t dst, const uint64_t *src, uint32_t length, uint32_t launch, int line_count)
{
	size_t n = 0;

	if (src != NULL) {
		w[n++] = uvm_method_header(UVM_METHOD_INCR, UVM_SUBCH_CE, UVM_CE_OFFSET_IN_UPPER, 4);
		w[n++] = (uint32_t)(*src >> 32) & 0x1FFFFFFu;
		w[n++] = (uint32_t)*src;
	} else {
		w[n++] = uvm_method_header(UVM_METHOD_INCR, UVM_SUBCH_CE, UVM_CE_OFFSET_OUT_UPPER, 2);
	}
	w[n++] = (uint32_t)(dst >> 32) & 0x1FFFFFFu;
	w[n++] = (uint32_t)dst;
	w[n++] = uvm_method_header(UVM_METHOD_INCR, UVM_SUBCH_CE, UVM_CE_LINE_LENGTH_IN, 1);
	w[n++] = length;
	if (line_count) {	/* probe only: LINE_COUNT 0x41C = 1 line (clca0b5.h) */
		w[n++] = uvm_method_header(UVM_METHOD_INCR, UVM_SUBCH_CE, UVM_CE_LINE_COUNT, 1);
		w[n++] = 1;
	}
	n += uvm_ce_launch(w + n, launch);
	return (n);
}

static inline size_t
uvm_ce_piece(uint32_t *w, uint64_t dst, const uint64_t *src, uint32_t length, uint32_t launch)
{
	return (uvm_ce_piece_x(w, dst, src, length, launch, 0));
}

/* words one piece needs (phys-mode group + offsets + length + launch) */
#define	UVM_CE_PIECE_MAX_WORDS	(3 + 5 + 2 + 2 + 2)
#define	UVM_CE_MEMSET_HEADER_WORDS	4

/*
 * memcopy(dst, src, size): physical addresses get a SET_*_PHYS_MODE first
 * (both in one 2-word group when both are physical); the transfer is split
 * in pieces of at most UVM_CE_MAX_PIECE bytes; the flush goes on the last
 * piece; the first piece is non-pipelined unless `pipelined`.  Returns the
 * words written; the caller sizes the buffer from uvm_ce_memcopy_words().
 */
static inline size_t
uvm_ce_memcopy_pieces(uint64_t size)
{
	return (size == 0 ? 1 : (size_t)((size + UVM_CE_MAX_PIECE - 1) / UVM_CE_MAX_PIECE));
}

static inline size_t
uvm_ce_memcopy_words(uint64_t size)
{
	return (3 + uvm_ce_memcopy_pieces(size) * UVM_CE_PIECE_MAX_WORDS);
}

static inline size_t
uvm_ce_memcopy_x(uint32_t *w, const struct uvm_gpu_address *dst, const struct uvm_gpu_address *src,
    uint64_t size, uvm_membar_t membar, int pipelined, int line_count)
{
	size_t n = 0;
	uint64_t done = 0;
	uint32_t base = UVM_CE_LAUNCH_SRC_PITCH | UVM_CE_LAUNCH_DST_PITCH | UVM_CE_LAUNCH_DISABLE_PLC;

	if (!src->is_virtual && !dst->is_virtual) {
		w[n++] = uvm_method_header(UVM_METHOD_INCR, UVM_SUBCH_CE, UVM_CE_SET_SRC_PHYS_MODE, 2);
		w[n++] = uvm_ce_phys_mode(src->aperture);
		w[n++] = uvm_ce_phys_mode(dst->aperture);
	} else if (!src->is_virtual) {
		w[n++] = uvm_method_header(UVM_METHOD_INCR, UVM_SUBCH_CE, UVM_CE_SET_SRC_PHYS_MODE, 1);
		w[n++] = uvm_ce_phys_mode(src->aperture);
	} else if (!dst->is_virtual) {
		w[n++] = uvm_method_header(UVM_METHOD_INCR, UVM_SUBCH_CE, UVM_CE_SET_DST_PHYS_MODE, 1);
		w[n++] = uvm_ce_phys_mode(dst->aperture);
	}
	if (!src->is_virtual)
		base |= UVM_CE_LAUNCH_SRC_PHYSICAL;
	if (!dst->is_virtual)
		base |= UVM_CE_LAUNCH_DST_PHYSICAL;

	do {
		uint64_t piece = size - done;
		uint64_t s = src->address + done;
		uint32_t launch = base;

		if (piece > UVM_CE_MAX_PIECE)
			piece = UVM_CE_MAX_PIECE;
		launch |= (done == 0 && !pipelined) ? UVM_CE_LAUNCH_TRANSFER_NON_PIPELINED :
		    UVM_CE_LAUNCH_TRANSFER_PIPELINED;
		if (done + piece >= size)
			launch |= uvm_ce_launch_flush(membar);
		n += uvm_ce_piece_x(w + n, dst->address + done, &s, (uint32_t)piece, launch, line_count);
		done += piece;
	} while (done < size);
	return (n);
}

static inline size_t
uvm_ce_memcopy(uint32_t *w, const struct uvm_gpu_address *dst, const struct uvm_gpu_address *src,
    uint64_t size, uvm_membar_t membar, int pipelined)
{
	return (uvm_ce_memcopy_x(w, dst, src, size, membar, pipelined, 0));
}

#define	UVM_CE_MEMSET_MAX_WORDS(size)	(UVM_CE_MEMSET_HEADER_WORDS + 2 + \
	uvm_ce_memcopy_pieces(size) * UVM_CE_PIECE_MAX_WORDS)

/*
 * memset with 8-byte elements: constants A (low word) and B (high word) to
 * components X and Y, 4-byte components, two of them; LINE_LENGTH_IN counts
 * elements.
 */
/* probe-only memset variants (hw.nvidia_uvm.init_probe_work); defaults use none */
#define	UVM_CE_MEMSET_X_BLOCKLINEAR	0x1u	/* probe only: source layout block-linear (raised Xid 71) */
#define	UVM_CE_MEMSET_X_EXPLICIT_REMAP	0x2u	/* remap DST_Z and DST_W NO_WRITE */
#define	UVM_CE_MEMSET_X_LINE_COUNT	0x4u	/* LINE_COUNT = 1 before the launch */

static inline size_t
uvm_ce_memset_8_x(uint32_t *w, const struct uvm_gpu_address *dst, uint64_t value, uint64_t size,
    uvm_membar_t membar, unsigned xflags)
{
	size_t n = 0;
	uint64_t done = 0;
	uint32_t base = UVM_CE_LAUNCH_DST_PITCH | UVM_CE_LAUNCH_REMAP_ENABLE | UVM_CE_LAUNCH_DISABLE_PLC |
	    UVM_CE_LAUNCH_TRANSFER_NON_PIPELINED;

	if (!dst->is_virtual) {
		w[n++] = uvm_method_header(UVM_METHOD_INCR, UVM_SUBCH_CE, UVM_CE_SET_DST_PHYS_MODE, 1);
		w[n++] = uvm_ce_phys_mode(dst->aperture);
		base |= UVM_CE_LAUNCH_DST_PHYSICAL;
	}
	w[n++] = uvm_method_header(UVM_METHOD_INCR, UVM_SUBCH_CE, UVM_CE_SET_REMAP_CONST_A, 3);
	w[n++] = (uint32_t)value;
	w[n++] = (uint32_t)(value >> 32);
	/*
	 * Source layout PITCH on every memset (test boot 5, Q-010): left at the
	 * hardware default, block-linear, the engine raised Xid 71 even with a
	 * virtual destination; with PITCH set the same memset completes.
	 */
	if (!(xflags & UVM_CE_MEMSET_X_BLOCKLINEAR))
		base |= UVM_CE_LAUNCH_SRC_PITCH;
	/* X from const A, Y from const B, 4-byte components, two destination components */
	w[n++] = 4u | (5u << 4) | (3u << 16) | (1u << 24);
	if (xflags & UVM_CE_MEMSET_X_EXPLICIT_REMAP)	/* Z and W NO_WRITE (6), one source component */
		w[n - 1] |= (6u << 8) | (6u << 12);
	do {
		uint64_t piece = size - done;
		uint32_t launch = base;

		if (piece > UVM_CE_MAX_PIECE)
			piece = UVM_CE_MAX_PIECE;
		if (done + piece >= size)
			launch |= uvm_ce_launch_flush(membar);
		n += uvm_ce_piece_x(w + n, dst->address + done, NULL, (uint32_t)(piece / 8), launch,
		    (xflags & UVM_CE_MEMSET_X_LINE_COUNT) != 0);
		done += piece;
	} while (done < size);
	return (n);
}

static inline size_t
uvm_ce_memset_8(uint32_t *w, const struct uvm_gpu_address *dst, uint64_t value, uint64_t size,
    uvm_membar_t membar)
{
	return (uvm_ce_memset_8_x(w, dst, value, size, membar, 0));
}

#endif /* _UVM_HAL_CE_H_ */
