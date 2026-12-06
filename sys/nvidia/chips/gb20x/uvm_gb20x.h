/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_gb20x.h - the architecture id, channel classes and MMU engine ids of the GB20x generation
 */

#ifndef _UVM_GB20X_H_
#define	_UVM_GB20X_H_

#include "nvidia/hal/uvm_hal_generation.h"

enum {
	GB20X_ARCH = 0x1B0,	/* RM architecture id */
	GB20X_HOST_CLASS = 0xCA6F,
	GB20X_HOST_CLASS_ALT = 0xC96F,	/* a second host class RM may report */
	GB20X_CE_CLASS = 0xCAB5,
	GB20X_CE_CLASS_ALT = 0xC9B5,	/* a second copy class RM may report */
	/*
	 * MMU engine ids: the copy engine and host ranges are inclusive; every other id at or above the graphics
	 * base is a graphics engine; BAR1 and BAR2 are single ids
	 */
	GB20X_CE_ID_FIRST = 65,
	GB20X_CE_ID_LAST = 84,
	GB20X_HOST_ID_FIRST = 85,
	GB20X_HOST_ID_LAST = 129,
	GB20X_GRAPHICS_ID_BASE = 384,
	GB20X_BAR1_ID = 256,
	GB20X_BAR2_ID = 320
};

/* the MMU engine type of an engine id on a GB20x GPU */
static inline uvm_mmu_engine_type_t
uvm_hal_gb20x_engine_type(uint32_t id)
{
	return (uvm_hal_engine_type(uvm_hal_generation_by_arch(GB20X_ARCH), id));
}

#endif /* _UVM_GB20X_H_ */
