/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_gh100.h - the architecture id, channel classes and MMU engine ids of the GH100 generation
 */

#ifndef _UVM_GH100_H_
#define	_UVM_GH100_H_

#include "nvidia/hal/uvm_hal_generation.h"

enum {
	GH100_ARCH = 0x180,	/* RM architecture id */
	GH100_HOST_CLASS = 0xC86F,
	GH100_CE_CLASS = 0xC8B5,
	/*
	 * MMU engine ids: the copy engine and host ranges are inclusive; every other id at or above the graphics
	 * base is a graphics engine; BAR1 and BAR2 are single ids
	 */
	GH100_CE_ID_FIRST = 43,
	GH100_CE_ID_LAST = 52,
	GH100_HOST_ID_FIRST = 64,
	GH100_HOST_ID_LAST = 108,
	GH100_GRAPHICS_ID_BASE = 384,
	GH100_BAR1_ID = 256,
	GH100_BAR2_ID = 320
};

#endif /* _UVM_GH100_H_ */
