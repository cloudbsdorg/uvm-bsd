/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_ad10x.h - the architecture id, channel classes and MMU engine ids of the AD10x generation
 */

#ifndef _UVM_AD10X_H_
#define	_UVM_AD10X_H_

#include "nvidia/hal/uvm_hal_generation.h"

enum {
	AD10X_ARCH = 0x190,	/* RM architecture id */
	AD10X_HOST_CLASS = 0xC56F,
	AD10X_CE_CLASS = 0xC7B5,
	/*
	 * MMU engine ids: the copy engine and host ranges are inclusive; every other id at or above the graphics
	 * base is a graphics engine; BAR1 and BAR2 are single ids
	 */
	AD10X_CE_ID_FIRST = 15,
	AD10X_CE_ID_LAST = 24,
	AD10X_HOST_ID_FIRST = 32,
	AD10X_HOST_ID_LAST = 63,
	AD10X_GRAPHICS_ID_BASE = 64,
	AD10X_BAR1_ID = 128,
	AD10X_BAR2_ID = 192
};

#endif /* _UVM_AD10X_H_ */
