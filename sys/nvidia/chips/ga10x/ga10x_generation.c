/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * ga10x_generation.c - the HAL generation description of the GA10x family (uvm-spec r1, 12-hal-per-generation.md section 1), registered in the generation registry
 */

#include "nvidia/chips/ga10x/uvm_ga10x.h"

static const struct uvm_hal_generation uvm_ga10x_generation = {
	.name = "Ampere",
	.arch = GA10X_ARCH,
	.host_class = GA10X_HOST_CLASS,
	.ce_class = GA10X_CE_CLASS,
	.ce_class_alt = GA10X_CE_CLASS_ALT,
	.mmu_version = UVM_MMU_VERSION_2,
	.max_channel_va = UVM_CHANNEL_VA_LIMIT_40BIT,
	.rm_va_size = UVM_RM_VA_SIZE_128TB,
	.cancel_engine_id_bits = UVM_CANCEL_ENGINE_ID_7BIT,
	.needs_pb_segment_base = false,
	/* .supported stays false: this implementation has no HAL for the generation yet */
	.engines = {
		.ce = { GA10X_CE_ID_FIRST, GA10X_CE_ID_LAST },
		.host = { GA10X_HOST_ID_FIRST, GA10X_HOST_ID_LAST },
		.graphics_base = GA10X_GRAPHICS_ID_BASE,
		.bar1 = GA10X_BAR1_ID,
		.bar2 = GA10X_BAR2_ID,
	},
};

UVM_HAL_GENERATION_REGISTER(uvm_ga10x_generation);
