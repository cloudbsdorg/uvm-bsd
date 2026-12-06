/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_ioctl_priv.h - what the ioctl files share: the handlers of the request table, declared from the table itself,
 * and the log line of a request whose feature is a later phase
 */

#ifndef UVM_IOCTL_PRIV_H
#define UVM_IOCTL_PRIV_H

#include "uvm.h"
#include "nvidia/ioctl/uvm_client_owner.h"
#include "nvidia/ioctl/uvm_ioctl_table.h"

#define	UVM_NOT_YET(what, phase)						\
	uvm_log_slow("%s is not available yet (%s); answering NV_ERR_NOT_SUPPORTED", what, phase)

struct uvm_owner_hold {
	struct file	*fp;	/* the file the hold keeps referenced; valid while held */
	NvHandle	hClient;
	bool		held;
};

/* the client ownership hold (uvm_ioctl_client.c): the request's own hold, taken before RM is called with the handle */
NV_STATUS uvm_client_hold(struct thread *td, enum uvm_owner_request req, NvS32 rmCtrlFd, NvHandle hClient,
    NvHandle hSmcPartRef, struct uvm_owner_hold *h);
void uvm_client_release(struct thread *td, struct uvm_owner_hold *h);
NV_STATUS uvm_client_run(struct thread *td, enum uvm_owner_request req, NvS32 rmCtrlFd, NvHandle hClient,
    NvHandle hSmcPartRef, struct uvm_va_space *vas, void *params, uvm_vas_params_op_t *op);

/* the handlers of the shape FN: one declaration per row of uvm_ioctl_rows.def (a handler may be named by several rows) */
#define	UVM_IOCTL_DECL_FN(fn)		NV_STATUS fn(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
#define	UVM_IOCTL_DECL_PARAMS(op)
#define	UVM_IOCTL_DECL_RANGE(op)
#define	UVM_IOCTL_DECL_UUID(op)
#define	UVM_IOCTL_ROW(num, type, node, vas, shape, target)	UVM_IOCTL_DECL_##shape(target);
#include "nvidia/ioctl/uvm_ioctl_rows.def"
#undef	UVM_IOCTL_ROW

#endif /* UVM_IOCTL_PRIV_H */
