/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_platform_arch.h - the CPU-architecture hooks of the channel code: the one place that picks the header of
 * the architecture the module is built for: an architecture with a header of its own under
 * sys/nvidia/platform/<arch>/ (arm64 today), else the generic one.  Every header defines the same hooks
 * (uvm_doorbell_barrier).
 */

#ifndef UVM_PLATFORM_ARCH_H
#define UVM_PLATFORM_ARCH_H

#if defined(__aarch64__)
#include "nvidia/platform/aarch64/uvm_arch_aarch64.h"
#else
#include "nvidia/platform/generic/uvm_arch_generic.h"
#endif

#endif /* UVM_PLATFORM_ARCH_H */
