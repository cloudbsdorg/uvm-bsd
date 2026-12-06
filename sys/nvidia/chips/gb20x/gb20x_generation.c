/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * gb20x_generation.c - the HAL generation description of the GB20x family (uvm-spec r1, 12-hal-per-generation.md section 1), registered in the generation registry; the generation this implementation drives
 */

#include "nvidia/chips/gb20x/uvm_gb20x.h"

static const struct uvm_hal_generation uvm_gb20x_generation = {
	.name = "Blackwell GB20x",
	.arch = GB20X_ARCH,
	.host_class = GB20X_HOST_CLASS,
	.ce_class = GB20X_CE_CLASS,
	.host_class_alt = GB20X_HOST_CLASS_ALT,
	.ce_class_alt = GB20X_CE_CLASS_ALT,
	.mmu_version = UVM_MMU_VERSION_3,
	.max_channel_va = UVM_CHANNEL_VA_LIMIT_57BIT,
	.rm_va_size = UVM_RM_VA_SIZE_64PB,
	.cancel_engine_id_bits = UVM_CANCEL_ENGINE_ID_9BIT,
	.needs_pb_segment_base = true,
	.supported = true,
	.engines = {
		.ce = { GB20X_CE_ID_FIRST, GB20X_CE_ID_LAST },
		.host = { GB20X_HOST_ID_FIRST, GB20X_HOST_ID_LAST },
		.graphics_base = GB20X_GRAPHICS_ID_BASE,
		.bar1 = GB20X_BAR1_ID,
		.bar2 = GB20X_BAR2_ID,
	},
};

UVM_HAL_GENERATION_REGISTER(uvm_gb20x_generation);
