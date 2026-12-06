/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * nvidia_uvm_ioctl.h - the user ABI of /dev/nvidia-uvm and
 * /dev/nvidia-uvm-tools: request numbers, parameter structures (sizes,
 * alignments and offsets exactly as uvm-spec r1, 01-user-abi.md, gives
 * them), the primitive types and the tools queue records.  Field names
 * are spelled as the user-mode driver spells them: they are the ABI.
 *
 * Usable from the kernel and from userland.  Every 64-bit member carries
 * an explicit 8-byte alignment attribute (01 section 2.5): the layouts
 * below are identical on amd64 and arm64 and tests/unit/abi_layout_test.c
 * asserts each size and offset at compile time.
 */

#ifndef _NVIDIA_UVM_IOCTL_H_
#define	_NVIDIA_UVM_IOCTL_H_

#include "nvidia/ioctl/nvidia_uvm_types.h"
#include "nvidia/ioctl/nvidia_uvm_requests.h"
#include "nvidia/ioctl/nvidia_uvm_params_vas.h"
#include "nvidia/ioctl/nvidia_uvm_params_mem.h"

#endif /* _NVIDIA_UVM_IOCTL_H_ */
