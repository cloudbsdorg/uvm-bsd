/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_ga10x.h - the architecture id, channel classes and MMU engine ids of the GA10x generation
 */

#ifndef _UVM_GA10X_H_
#define	_UVM_GA10X_H_

#include "nvidia/hal/uvm_hal_generation.h"

enum {
	GA10X_ARCH = 0x170,	/* RM architecture id */
	GA10X_HOST_CLASS = 0xC56F,
	GA10X_CE_CLASS = 0xC6B5,
	GA10X_CE_CLASS_ALT = 0xC7B5,	/* a second copy class RM may report */
	/*
	 * MMU engine ids: the copy engine and host ranges are inclusive; every other id at or above the graphics
	 * base is a graphics engine; BAR1 and BAR2 are single ids
	 */
	GA10X_CE_ID_FIRST = 15,
	GA10X_CE_ID_LAST = 24,
	GA10X_HOST_ID_FIRST = 32,
	GA10X_HOST_ID_LAST = 63,
	GA10X_GRAPHICS_ID_BASE = 64,
	GA10X_BAR1_ID = 128,
	GA10X_BAR2_ID = 192
};

#endif /* _UVM_GA10X_H_ */
