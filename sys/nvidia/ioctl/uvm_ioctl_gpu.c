/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_ioctl_gpu.c - the handlers of GPU, GPU VA space and channel registration, and the pageable memory queries that name a GPU (01 sections 5.1 to 5.4)
 */

#include "uvm.h"
#include "nvidia/ioctl/uvm_client_owner.h"
#include "nvidia/ioctl/uvm_ioctl_priv.h"

#include <sys/uio.h>
#include <sys/capsicum.h>
#include <sys/file.h>
#include <sys/filedesc.h>
#include <sys/vnode.h>
#include <vm/vm_object.h>
#include <fs/devfs/devfs_int.h>

NV_STATUS
uvm_h_register_gpu(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_REGISTER_GPU_PARAMS *p = params;

	(void)fd;
	return (uvm_client_run(td, UVM_OWNER_REGISTER_GPU, p->rmCtrlFd, p->hClient, p->hSmcPartRef, vas, params, uvm_vas_register_gpu));
}

NV_STATUS
uvm_h_pageable_mem_access(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_PAGEABLE_MEM_ACCESS_PARAMS *p = params;

	(void)fd; (void)vas; (void)td;
	p->pageableMemAccess = NV_FALSE;	/* no HMM, no ATS (11 sections 1 and 2) */
	return (NV_OK);
}

NV_STATUS
uvm_h_register_gpu_vaspace(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_REGISTER_GPU_VASPACE_PARAMS *p = params;

	(void)fd;
	return (uvm_client_run(td, UVM_OWNER_REGISTER_GPU_VASPACE, p->rmCtrlFd, p->hClient, 0, vas, params, uvm_vas_register_gpu_va_space));
}

NV_STATUS
uvm_h_pageable_mem_access_on_gpu(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_PAGEABLE_MEM_ACCESS_ON_GPU_PARAMS *p = params;

	(void)fd; (void)td;
	return (uvm_vas_pageable_on_gpu(vas, &p->gpu_uuid, &p->pageableMemAccess));
}

NV_STATUS
uvm_h_register_channel(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_REGISTER_CHANNEL_PARAMS *p = params;

	(void)fd;
	return (uvm_client_run(td, UVM_OWNER_REGISTER_CHANNEL, p->rmCtrlFd, p->hClient, 0, vas, params, uvm_vas_register_channel));
}
