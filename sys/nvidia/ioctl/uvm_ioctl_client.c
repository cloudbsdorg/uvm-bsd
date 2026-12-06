/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_ioctl_client.c - the client ownership hold: before RM resolves a client handle the handle must belong to the nvidiactl file the caller names (Track #2373)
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

/*
 * uvm_client_hold - Track #2373.  The five requests that carry an rmCtrlFd
 * hand RM a client handle that RM resolves with kernel privilege; before any
 * RM call the handle must belong to the nvidiactl file the caller names, and
 * it must stay that file's until the request is done (nvidia.ko holds the
 * client between the hold and the release: a free of it waits, so a handle
 * freed and reused by another user cannot slip in).  The rule is
 * uvm_owner_verdict (sys/uvm_client_owner.h): a closed fd, an fd without
 * the ioctl right, a file that is not an nvidiactl file and a handle
 * that file does not own are all NV_ERR_INSUFFICIENT_PERMISSIONS (EPERM
 * where a status becomes an errno).  The hold keeps its own reference on the
 * file, so ours is dropped at once; the release drops the hold's.
 */

NV_STATUS
uvm_client_hold(struct thread *td, enum uvm_owner_request req, NvS32 rmCtrlFd, NvHandle hClient,
    NvHandle hSmcPartRef, struct uvm_owner_hold *h)
{
	cap_rights_t rights;
	struct filecaps caps;
	struct file *fp;
	NV_STATUS owner, verdict;
	int error, limited;

	h->fp = NULL;
	h->held = false;
	if (!uvm_owner_needed(req, hClient, hSmcPartRef))
		return (NV_OK);
	error = fget_cap(td, rmCtrlFd, cap_rights_init_one(&rights, CAP_IOCTL), NULL, &fp, &caps);
	if (error != 0) {
		uvm_log_slow("client ownership: rmCtrlFd %d %s (error %d)", (int)rmCtrlFd,
		    error == EBADF ? "is not an open descriptor" : "lacks the CAP_IOCTL right", error);
		return (uvm_owner_verdict(error, NV_OK));
	}
	/*
	 * The descriptor's ioctl allowlist (cap_ioctls_limit(2)) is enforced only by
	 * kern_ioctl, which this path never goes through: a holder limited to a few
	 * escapes must not be able to drive the client through the kernel instead.
	 * Fail closed on any limited descriptor.
	 */
	/* -1 is the only value for "no list"; an empty list (cap_ioctls_limit(fd, NULL, 0)) is NULL with 0 */
	limited = caps.fc_nioctls != -1;
	filecaps_free(&caps);
	if (limited) {
		uvm_log_slow("client ownership: rmCtrlFd %d has a limited ioctl list (cap_ioctls_limit)", (int)rmCtrlFd);
		fdrop(fp, td);
		return (uvm_owner_verdict(ENOTCAPABLE, NV_OK));
	}
	owner = nvUvmInterfaceClientHold(fp, hClient);
	verdict = uvm_owner_verdict(0, owner);
	if (verdict != NV_OK)
		uvm_log_slow("client ownership: rmCtrlFd %d is not an nvidiactl file, or does not own client 0x%x "
		    "(allocate the root client on /dev/nvidiactl and pass that descriptor)", (int)rmCtrlFd, (unsigned)hClient);
	if (verdict == NV_OK) {
		h->fp = fp;
		h->hClient = hClient;
		h->held = true;
	}
	fdrop(fp, td);	/* the hold has its own reference */
	return (verdict);
}

void
uvm_client_release(struct thread *td, struct uvm_owner_hold *h)
{
	(void)td;
	if (h->held)
		nvUvmInterfaceClientRelease(h->fp, h->hClient);
	h->held = false;
	h->fp = NULL;
}

/*
 * uvm_client_run - the four requests that name an RM client and then do VA space work: hold the client, refuse when
 * the hold is refused, run the operation, release.  The check comes before the work and the release after it, in
 * this one place (tests/client_owner_pins_test.sh pins the order).
 */
NV_STATUS
uvm_client_run(struct thread *td, enum uvm_owner_request req, NvS32 rmCtrlFd, NvHandle hClient, NvHandle hSmcPartRef,
    struct uvm_va_space *vas, void *params, uvm_vas_params_op_t *op)
{
	struct uvm_owner_hold hold;
	NV_STATUS status;

	status = uvm_client_hold(td, req, rmCtrlFd, hClient, hSmcPartRef, &hold);
	if (status != NV_OK)
		return (status);
	status = op(vas, params);
	uvm_client_release(td, &hold);
	return (status);
}
