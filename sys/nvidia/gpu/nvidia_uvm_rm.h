/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * nvidia_uvm_rm.h - the kernel interface between nvidia-uvm.ko and the
 * resource manager (RM) inside nvidia.ko: the nvUvmInterface* entry points
 * nvidia.ko exports, the structures both sides share, and the callback
 * table UVM installs.  Everything here is interface data from uvm-spec r1,
 * 02-rm-interface.md: the structure layouts are the ones the RM core was
 * compiled with (natural alignment, LP64) and tests/unit/rm_layout_test.c
 * asserts each size and offset.
 *
 * Handles are pointers to RM-internal objects and are never dereferenced
 * here.  UvmGpuPointer is a 64-bit GPU virtual address.
 */

#ifndef _NVIDIA_UVM_RM_H_
#define	_NVIDIA_UVM_RM_H_

#include "nvidia/gpu/nvidia_uvm_rm_types.h"
#include "nvidia/gpu/nvidia_uvm_rm_channel.h"
#include "nvidia/gpu/nvidia_uvm_rm_fault.h"
#include "nvidia/gpu/nvidia_uvm_rm_entry.h"

#endif /* _NVIDIA_UVM_RM_H_ */
