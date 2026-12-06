/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_va_space_gpu.c - GPU registration and the processor UUID table (03 section 3; 01 sections 5.2 and 5.11)
 */

#include "va_space/uvm_va_space_priv.h"

NV_STATUS
uvm_vas_register_gpu(struct uvm_va_space *vas, void *params)
{
	UVM_REGISTER_GPU_PARAMS *p = params;
	struct uvm_gpu *gpu;
	struct uvm_core_device *dev;
	UvmGpuClientInfo client = { p->hClient, p->hSmcPartRef };
	NV_STATUS status;
	int error;

	status = uvm_gpu_retain_by_uuid_client(&p->gpu_uuid, &client, &gpu);
	if (status != NV_OK)
		return (status);
	/*
	 * Two references: the one above carries the caller's RM client
	 * handles (backend-side; a second vendor has none), the core's
	 * device reference below makes the GPU a device of the core.  The
	 * unregister path drops both.
	 */
	error = uvm_core_device_probe(&p->gpu_uuid, sizeof(p->gpu_uuid), &dev);
	if (error != 0) {
		uvm_gpu_release(gpu);
		return (uvm_nvidia_core_status(error));
	}
	sx_xlock(&vas->lock);
	if (vas->gpus[gpu->id] != NULL) {
		sx_xunlock(&vas->lock);
		uvm_core_device_release(dev);
		uvm_gpu_release(gpu);
		return (NV_ERR_INVALID_DEVICE);
	}
	if (vas->disallow_new_registers) {
		sx_xunlock(&vas->lock);
		uvm_core_device_release(dev);
		uvm_gpu_release(gpu);
		return (NV_ERR_PAGE_TABLE_NOT_AVAIL);
	}
	vas->gpus[gpu->id] = gpu;
	uvm_gpu_mask_set(&vas->registered, gpu->id);
	uvm_gpu_mask_set(&vas->sys_wide_atomics, gpu->id);
	sx_xunlock(&vas->lock);
	p->numaEnabled = NV_FALSE;
	p->numaNodeId = -1;
	return (NV_OK);
}

NV_STATUS
uvm_vas_unregister_gpu(struct uvm_va_space *vas, const NvProcessorUuid *uuid)
{
	struct uvm_gpu *gpu;
	struct uvm_gpu_va_space *gvas;
	struct uvm_range *r, *next;

	sx_xlock(&vas->lock);
	gpu = uvm_vas_gpu_locked(vas, uuid);
	if (gpu == NULL || uvm_gpu_mask_test(&vas->unregister_in_progress, gpu->id)) {
		sx_xunlock(&vas->lock);
		return (NV_ERR_INVALID_DEVICE);
	}
	uvm_gpu_mask_set(&vas->unregister_in_progress, gpu->id);
	sx_xunlock(&vas->lock);

	gvas = vas->gvas[gpu->id];
	if (gvas != NULL)
		(void)uvm_vas_unregister_gpu_va_space(vas, uuid);

	sx_xlock(&vas->serialize);
	sx_slock(&vas->lock);
	for (r = uvm_range_first(vas); r != NULL; r = next) {
		next = uvm_range_next(vas, r);
		if (r->type == UVM_RANGE_EXTERNAL)
			uvm_ext_range_unmap_gpu(r, gpu);
	}
	sx_sunlock(&vas->lock);
	sx_xlock(&vas->lock);
	vas->gpus[gpu->id] = NULL;
	uvm_gpu_mask_clear(&vas->registered, gpu->id);
	uvm_gpu_mask_clear(&vas->sys_wide_atomics, gpu->id);
	uvm_gpu_mask_clear(&vas->unregister_in_progress, gpu->id);
	sx_xunlock(&vas->lock);
	sx_xunlock(&vas->serialize);
	/* the core device reference the registration took, then the RM one */
	if (gpu->core_dev != NULL)
		uvm_core_device_release(gpu->core_dev);
	uvm_gpu_release(gpu);
	return (NV_OK);
}

NV_STATUS
uvm_vas_set_sys_wide_atomics(struct uvm_va_space *vas, const NvProcessorUuid *uuid, bool enable)
{
	struct uvm_gpu *gpu;

	sx_xlock(&vas->lock);
	gpu = uvm_vas_gpu_locked(vas, uuid);
	if (gpu == NULL) {
		sx_xunlock(&vas->lock);
		return (NV_ERR_INVALID_DEVICE);
	}
	/* bookkeeping only: no managed mappings exist whose atomic permission could change */
	if (enable)
		uvm_gpu_mask_set(&vas->sys_wide_atomics, gpu->id);
	else
		uvm_gpu_mask_clear(&vas->sys_wide_atomics, gpu->id);
	sx_xunlock(&vas->lock);
	return (NV_OK);
}

NV_STATUS
uvm_vas_pageable_on_gpu(struct uvm_va_space *vas, const NvProcessorUuid *uuid, NvBool *out)
{
	NV_STATUS status = uvm_vas_gpu_registered(vas, uuid, NULL);

	*out = NV_FALSE;	/* no HMM or ATS on this platform (11 sections 1, 2) */
	return (status);
}

NV_STATUS
uvm_vas_processor_uuid_table(struct uvm_va_space *vas, NvU64 user_ptr, bool v2)
{
	unsigned entries = v2 ? UVM_MAX_GPUS + 1 : UVM_MAX_GPUS_V1 + 1;
	NvProcessorUuid *table;
	unsigned i;
	int error;

	table = malloc(sizeof(*table) * entries, M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	table[0] = NV_PROCESSOR_UUID_CPU_DEFAULT;
	sx_slock(&vas->lock);
	for (i = 1; i < entries; i++)
		if (vas->gpus[i] != NULL)
			table[i] = vas->gpus[i]->uuid;
	sx_sunlock(&vas->lock);
	error = copyout(table, (void *)(uintptr_t)user_ptr, sizeof(*table) * entries);
	free(table, M_NVIDIA_UVM);
	return (error == 0 ? NV_OK : NV_ERR_INVALID_ADDRESS);
}
