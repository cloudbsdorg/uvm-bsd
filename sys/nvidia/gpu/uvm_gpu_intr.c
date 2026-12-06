/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 SkunkWerks, GmbH
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_gpu_intr.c - the interrupt top half entry and system sleep (02 section 5)
 */

#include "uvm.h"
#include "nvidia/gpu/uvm_gpu_priv.h"

NV_STATUS
uvm_gpu_isr_top_half(const NvProcessorUuid *uuid)
{
	struct uvm_gpu *gpu = NULL;
	int i;

	mtx_lock_spin(&uvm.gpu_table_lock);
	for (i = UVM_ID_GPU_FIRST; i <= UVM_ID_GPU_LAST; i++) {
		if (uvm.gpus[i] != NULL && uvm_uuid_eq(&uvm.gpus[i]->uuid, uuid)) {
			gpu = uvm.gpus[i];
			break;
		}
	}
	mtx_unlock_spin(&uvm.gpu_table_lock);
	if (gpu == NULL)
		return (NV_ERR_NO_INTR_PENDING);
	gpu->isr_top_halves++;
	return (uvm_gpu_fault_top_half(gpu));
}

NV_STATUS
uvm_gpu_suspend_all(void)
{
	int i;

	sx_slock(&uvm.lock);
	for (i = UVM_ID_GPU_FIRST; i <= UVM_ID_GPU_LAST; i++) {
		if (uvm.gpus[i] != NULL) {
			sx_sunlock(&uvm.lock);
			uvm_log("suspend refused: gpu%d is registered with a VA space (suspend/resume is a later phase)",
			    i);
			return (NV_ERR_NOT_SUPPORTED);
		}
	}
	uvm.suspended = true;
	sx_sunlock(&uvm.lock);
	return (NV_OK);
}

NV_STATUS
uvm_gpu_resume_all(void)
{
	uvm.suspended = false;
	return (NV_OK);
}
