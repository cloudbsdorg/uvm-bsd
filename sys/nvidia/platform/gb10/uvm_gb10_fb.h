/*
 * Copyright (c) 2026 SkunkWerks, GmbH
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_gb10_fb.h - the frame buffer of the GB10 SoC, chip GB20B: it has none.
 *
 * The GB10 is an integrated GPU: all of its memory is system memory.  RM marks it "zero FB" and answers the
 * request for the frame buffer description with the whole structure cleared (it skips the queries), so the
 * bZeroFb field reads false there too; it has no PMA object either.  The generic rules that follow from such a
 * description are in nvidia/gpu/uvm_fb_state.h, which names no platform; this file is the one place that says
 * which platform gives that description.  Only tests include it today (as the GB10-shaped answer to the rules): the
 * kernel code applies the rules to whatever RM answers and does not name the platform.
 */

#ifndef UVM_GB10_FB_H
#define UVM_GB10_FB_H

#ifdef _KERNEL
#include <sys/param.h>
#include <sys/systm.h>
#else
#include <string.h>
#endif

#include "nvidia/gpu/nvidia_uvm_rm.h"

/* the frame buffer description RM gives for the GB10: all zero */
static inline void
uvm_gb10_fb_info(UvmGpuFbInfo *fb)
{
	memset(fb, 0, sizeof(*fb));
}

#endif /* UVM_GB10_FB_H */
