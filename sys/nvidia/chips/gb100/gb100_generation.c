/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * gb100_generation.c - the HAL generation description of the GB100 family (uvm-spec r1, 12-hal-per-generation.md section 1), registered in the generation registry
 */

#include "nvidia/chips/gb100/uvm_gb100.h"

static const struct uvm_hal_generation uvm_gb100_generation = {
	.name = "Blackwell GB100",
	.arch = GB100_ARCH,
	.host_class = GB100_HOST_CLASS,
	.ce_class = GB100_CE_CLASS,
	.mmu_version = UVM_MMU_VERSION_3,
	.max_channel_va = UVM_CHANNEL_VA_LIMIT_57BIT,
	.rm_va_size = UVM_RM_VA_SIZE_64PB,
	.cancel_engine_id_bits = UVM_CANCEL_ENGINE_ID_9BIT,
	.needs_pb_segment_base = true,
	/* .supported stays false: this implementation has no HAL for the generation yet */
	.engines = {
		.ce = { GB100_CE_ID_FIRST, GB100_CE_ID_LAST },
		.host = { GB100_HOST_ID_FIRST, GB100_HOST_ID_LAST },
		.graphics_base = GB100_GRAPHICS_ID_BASE,
		.bar1 = GB100_BAR1_ID,
		.bar2 = GB100_BAR2_ID,
	},
};

UVM_HAL_GENERATION_REGISTER(uvm_gb100_generation);
