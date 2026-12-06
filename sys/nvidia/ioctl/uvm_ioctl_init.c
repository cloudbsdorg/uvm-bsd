/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_ioctl_init.c - the handlers of UVM_INITIALIZE and UVM_MM_INITIALIZE (01 section 3.4 and 5.1)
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
uvm_h_initialize(struct uvm_fd *fd, struct uvm_va_space *unused, void *params, struct thread *td)
{
	UVM_INITIALIZE_PARAMS *p = params;
	struct uvm_va_space *vas, *existing;
	NV_STATUS status;
	uintptr_t state;

	(void)unused; (void)td;
	/* exactly one thread creates; the compare-and-swap decides who */
	if (!atomic_cmpset_ptr(&fd->state, 0, UVM_FD_INITIALIZING)) {
		state = atomic_load_acq_ptr(&fd->state);
		if (state == UVM_FD_INITIALIZING)
			return (NV_ERR_BUSY_RETRY);
		if ((state & UVM_FD_TAG_MM) != 0)
			return (NV_ERR_INVALID_ARGUMENT);
		existing = uvm_fd_va_space(fd);
		return (existing != NULL && existing->init_flags == p->flags ? NV_OK : NV_ERR_INVALID_ARGUMENT);
	}
	status = uvm_va_space_create(p->flags, &vas);
	if (status != NV_OK) {
		atomic_store_rel_ptr(&fd->state, 0);
		return (status);
	}
	atomic_store_rel_ptr(&fd->state, (uintptr_t)vas);
	return (NV_OK);
}

NV_STATUS
uvm_h_mm_initialize(struct uvm_fd *fd, struct uvm_va_space *unused, void *params, struct thread *td)
{
	UVM_MM_INITIALIZE_PARAMS *p = params;
	struct file *fp;
	struct uvm_fd *other;
	struct uvm_va_space *vas;
	enum uvm_mm_caller caller;
	cap_rights_t rights;
	uintptr_t state;
	NV_STATUS status;
	int error;

	(void)unused;
	/* the target must be one of our fds in the VA-space state */
	error = fget(td, p->uvmFd, cap_rights_init_one(&rights, CAP_IOCTL), &fp);
	if (error != 0)
		return (NV_ERR_INVALID_ARGUMENT);
	if (fp->f_type != DTYPE_VNODE || fp->f_vnode == NULL || fp->f_vnode->v_type != VCHR ||
	    fp->f_vnode->v_rdev != uvm.cdev_main) {
		fdrop(fp, td);
		return (NV_ERR_INVALID_ARGUMENT);
	}
	/* the other file's per-open state, as devfs keeps it for its own d_ioctl */
	other = fp->f_cdevpriv != NULL ? fp->f_cdevpriv->cdpd_data : NULL;
	vas = other != NULL ? uvm_fd_va_space(other) : NULL;
	if (vas != NULL)
		uvm_va_space_ref(vas);	/* ours if the fd becomes an MM fd; the open file cannot close under us */
	fdrop(fp, td);
	if (vas == NULL)
		return (NV_ERR_INVALID_ARGUMENT);

	/*
	 * 01 section 3.4: bind a secondary fd to the process's memory map so
	 * that its release runs the mm shutdown while the map still exists.
	 * The calling fd moves uninitialised -> initialising -> MM by the
	 * same compare-and-swap as UVM_INITIALIZE (3.2).
	 */
	if (atomic_cmpset_ptr(&fd->state, 0, UVM_FD_INITIALIZING)) {
		caller = UVM_MM_CALLER_UNINIT;
	} else {
		state = atomic_load_acq_ptr(&fd->state);
		if (state == UVM_FD_INITIALIZING)
			caller = UVM_MM_CALLER_INITIALISING;
		else if ((state & UVM_FD_TAG_MM) != 0)
			caller = UVM_MM_CALLER_MM;
		else
			caller = UVM_MM_CALLER_VA_SPACE;
	}
	status = uvm_va_space_mm_bind(vas, caller);
	if (status == NV_OK) {
		atomic_store_rel_ptr(&fd->state, (uintptr_t)vas | UVM_FD_TAG_MM);
		return (NV_OK);
	}
	if (caller == UVM_MM_CALLER_UNINIT)
		atomic_store_rel_ptr(&fd->state, 0);
	uvm_va_space_unref(vas);
	return (status);
}
