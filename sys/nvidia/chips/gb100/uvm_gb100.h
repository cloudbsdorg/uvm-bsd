/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_gb100.h - the architecture id, channel classes and MMU engine ids of the GB100 generation
 */

#ifndef _UVM_GB100_H_
#define	_UVM_GB100_H_

#include "nvidia/hal/uvm_hal_generation.h"

enum {
	GB100_ARCH = 0x1A0,	/* RM architecture id */
	GB100_HOST_CLASS = 0xC96F,
	GB100_CE_CLASS = 0xC9B5,
	/*
	 * MMU engine ids: the copy engine and host ranges are inclusive; every other id at or above the graphics
	 * base is a graphics engine; BAR1 and BAR2 are single ids
	 */
	GB100_CE_ID_FIRST = 65,
	GB100_CE_ID_LAST = 84,
	GB100_HOST_ID_FIRST = 85,
	GB100_HOST_ID_LAST = 129,
	GB100_GRAPHICS_ID_BASE = 384,
	GB100_BAR1_ID = 256,
	GB100_BAR2_ID = 320
};

#endif /* _UVM_GB100_H_ */
