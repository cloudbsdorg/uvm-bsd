/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * gh100_generation.c - the HAL generation description of the GH100 family (uvm-spec r1, 12-hal-per-generation.md section 1), registered in the generation registry
 */

#include "nvidia/chips/gh100/uvm_gh100.h"

static const struct uvm_hal_generation uvm_gh100_generation = {
	.name = "Hopper",
	.arch = GH100_ARCH,
	.host_class = GH100_HOST_CLASS,
	.ce_class = GH100_CE_CLASS,
	.mmu_version = UVM_MMU_VERSION_3,
	.max_channel_va = UVM_CHANNEL_VA_LIMIT_57BIT,
	.rm_va_size = UVM_RM_VA_SIZE_64PB,
	.cancel_engine_id_bits = UVM_CANCEL_ENGINE_ID_9BIT,
	.needs_pb_segment_base = true,
	/* .supported stays false: this implementation has no HAL for the generation yet */
	.engines = {
		.ce = { GH100_CE_ID_FIRST, GH100_CE_ID_LAST },
		.host = { GH100_HOST_ID_FIRST, GH100_HOST_ID_LAST },
		.graphics_base = GH100_GRAPHICS_ID_BASE,
		.bar1 = GH100_BAR1_ID,
		.bar2 = GH100_BAR2_ID,
	},
};

UVM_HAL_GENERATION_REGISTER(uvm_gh100_generation);
