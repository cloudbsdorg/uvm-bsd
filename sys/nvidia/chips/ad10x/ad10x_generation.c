/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * ad10x_generation.c - the HAL generation description of the AD10x family (uvm-spec r1, 12-hal-per-generation.md section 1), registered in the generation registry
 */

#include "nvidia/chips/ad10x/uvm_ad10x.h"

static const struct uvm_hal_generation uvm_ad10x_generation = {
	.name = "AD10x",
	.arch = AD10X_ARCH,
	.host_class = AD10X_HOST_CLASS,
	.ce_class = AD10X_CE_CLASS,
	.mmu_version = UVM_MMU_VERSION_2,
	.max_channel_va = UVM_CHANNEL_VA_LIMIT_40BIT,
	.rm_va_size = UVM_RM_VA_SIZE_128TB,
	.cancel_engine_id_bits = UVM_CANCEL_ENGINE_ID_7BIT,
	.needs_pb_segment_base = false,
	/* .supported stays false: this implementation has no HAL for the generation yet */
	.engines = {
		.ce = { AD10X_CE_ID_FIRST, AD10X_CE_ID_LAST },
		.host = { AD10X_HOST_ID_FIRST, AD10X_HOST_ID_LAST },
		.graphics_base = AD10X_GRAPHICS_ID_BASE,
		.bar1 = AD10X_BAR1_ID,
		.bar2 = AD10X_BAR2_ID,
	},
};

UVM_HAL_GENERATION_REGISTER(uvm_ad10x_generation);
