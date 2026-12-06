/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_hal_methods.h - the HAL headers in one include: pure encoders for the GPU method stream, GPFIFO
 * entries and fault-buffer entries, and the per-generation description of uvm-spec r1,
 * 12-hal-per-generation.md.  Everything in them is a function of its arguments with no kernel dependency,
 * so tests/unit/hal_encode_test.c compiles them in userland.
 *
 * Encodings are those of 04-channels-and-copy-engine.md section 1 for the host and copy classes of the
 * generation this implementation supports first (the classes are in that generation's directory under
 * sys/nvidia/chips).  Where an encoding differs by generation (TLB level base, cancel engine-id width) the caller passes the generation's
 * value from the registry in uvm_hal_generation.h.
 *
 * Method stream words are little-endian 32-bit; each encoder writes into a caller-provided array and returns
 * the number of words written.  Callers size their buffers from the UVM_*_MAX_WORDS constants.
 *
 *   uvm_hal_regs.h        constants, apertures and the types the encoders share
 *   uvm_hal_host.h        host methods
 *   uvm_hal_ce.h          copy engine methods
 *   uvm_hal_entries.h     GPFIFO entries and fault buffer entries
 *   uvm_hal_generation.h  the generation description and its registry
 */

#ifndef _UVM_HAL_METHODS_H_
#define	_UVM_HAL_METHODS_H_

#include "nvidia/hal/uvm_hal_regs.h"
#include "nvidia/hal/uvm_hal_host.h"
#include "nvidia/hal/uvm_hal_ce.h"
#include "nvidia/hal/uvm_hal_entries.h"
#include "nvidia/hal/uvm_hal_generation.h"

#endif /* _UVM_HAL_METHODS_H_ */
