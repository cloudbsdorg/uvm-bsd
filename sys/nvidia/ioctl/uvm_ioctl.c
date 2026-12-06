/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_ioctl.c - the ioctl dispatcher, the fd state machine and one handler
 * per request.  uvm-spec r1, 01-user-abi.md sections 2 (conventions), 3
 * (fd states), 5 (requests) and 7 (the tools node); 13 "Phase 1" for what
 * answers in full and what reports its absence.
 *
 * Dispatch (01 section 2.2): copy the whole structure in (EFAULT), preset
 * rmStatus to the module's global status, refuse a VA-space request on an
 * fd that has no VA space with NV_ERR_ILLEGAL_ACTION, run the handler,
 * copy the whole structure out (EFAULT), return 0.  Every request first
 * tries the power-management lock for read; EAGAIN when it cannot.  An
 * unknown number is ENOSYS on the main node and EINVAL on the tools node.
 *
 * The status is written at the ABI's rmStatus offset
 * (UVM_RM_STATUS_OFFSET), not at the end of the structure: a structure
 * with tail padding carries rmStatus before that padding, and the user
 * (libcuda, the test harness) reads the field where the specification
 * puts it.
 *
 * Requests whose feature is a later phase answer as the spec says for the
 * state that exists: policy and migration requests succeed on managed
 * ranges (bookkeeping only: they are CPU resident and mapped on every GPU)
 * and return NV_ERR_INVALID_ADDRESS elsewhere; peer access, device P2P and the tools
 * trackers return NV_ERR_NOT_SUPPORTED, each with a rate-limited log line
 * naming the phase, never silently.
 */
#include "uvm.h"
#include "nvidia/ioctl/uvm_ioctl_priv.h"

/*
 * The request table: the rows of uvm_ioctl_rows.def.  Each shape has one entry macro that names the handler's
 * member of the union; the dispatcher calls it the way the shape says.
 */
#define	UVM_IOCTL_ENTRY(num, type, req_node, req_vas, req_shape, member, target)			\
	{ .number = num, .name = #num, .size = sizeof(type), .rm_status_offset = UVM_RM_STATUS_OFFSET(type),	\
	    .vas = UVM_REQ_VAS_##req_vas, .node = UVM_REQ_##req_node##_NODE,				\
	    .shape = UVM_REQ_SHAPE_##req_shape, .op.member = target }
#define	UVM_IOCTL_ROW(num, type, node, vas, shape, target) UVM_IOCTL_SHAPE_##shape(num, type, node, vas, target),
#define	UVM_IOCTL_SHAPE_FN(num, type, node, vas, target)	UVM_IOCTL_ENTRY(num, type, node, vas, FN, fn, target)
#define	UVM_IOCTL_SHAPE_PARAMS(num, type, node, vas, target)	UVM_IOCTL_ENTRY(num, type, node, vas, PARAMS, params, target)
#define	UVM_IOCTL_SHAPE_RANGE(num, type, node, vas, target)	UVM_IOCTL_ENTRY(num, type, node, vas, RANGE, range, target)
#define	UVM_IOCTL_SHAPE_UUID(num, type, node, vas, target)	UVM_IOCTL_ENTRY(num, type, node, vas, UUID, uuid, target)

static const struct uvm_request uvm_requests[] = {
#include "nvidia/ioctl/uvm_ioctl_rows.def"
};
#undef	UVM_IOCTL_ROW

/*
 * What the generic adapters read must be where the ABI puts it: a RANGE request starts with base and length (two
 * 64-bit words), a UUID request with the processor UUID, and only a request with a VA space has a shape other than FN.
 */
#define	UVM_IOCTL_CHECK_FN(type, vas)
#define	UVM_IOCTL_CHECK_PARAMS(type, vas)	_Static_assert(UVM_REQ_VAS_##vas == UVM_REQ_VAS_NEEDS, "a VA space operation needs a VA space");
#define	UVM_IOCTL_CHECK_RANGE(type, vas)							\
	_Static_assert(UVM_REQ_VAS_##vas == UVM_REQ_VAS_NEEDS && offsetof(type, length) == sizeof(uint64_t),	\
	    "the length is the second 64-bit word, after the base");
#define	UVM_IOCTL_CHECK_UUID(type, vas)	_Static_assert(UVM_REQ_VAS_##vas == UVM_REQ_VAS_NEEDS, "a VA space operation needs a VA space");
#define	UVM_IOCTL_ROW(num, type, node, vas, shape, target)	UVM_IOCTL_CHECK_##shape(type, vas)
#include "nvidia/ioctl/uvm_ioctl_rows.def"
#undef	UVM_IOCTL_ROW

static const struct uvm_request *
uvm_request_lookup(uint32_t number)
{
	size_t i;

	for (i = 0; i < nitems(uvm_requests); i++)
		if (uvm_requests[i].number == number)
			return (&uvm_requests[i]);
	return (NULL);
}

/*
 * uvm_rm_status_field - the rmStatus field of a parameter structure.
 *
 * The offset is the ABI's (UVM_RM_STATUS_OFFSET), not the end of the
 * structure: a structure with tail padding carries rmStatus before that
 * padding, and the user reads the field where the specification puts it
 * (01 section 2.2 step 4).
 */
static inline NV_STATUS *
uvm_rm_status_field(void *params, size_t offset)
{
	return ((NV_STATUS *)((uint8_t *)params + offset));
}

/*
 * uvm_request_run - call the handler the way the row's shape says: a full handler, a VA space operation on the
 * whole structure, on its first two words (base and length) or on its leading processor UUID.  The shapes are the
 * only adapters; every other request has a handler of its own.
 */
static NV_STATUS
uvm_request_run(const struct uvm_request *req, struct uvm_fd *fd, struct uvm_va_space *vas, void *params,
    struct thread *td)
{
	const uint64_t *range;

	switch (req->shape) {
	case UVM_REQ_SHAPE_PARAMS:
		return (req->op.params(vas, params));
	case UVM_REQ_SHAPE_RANGE:
		range = params;
		return (req->op.range(vas, range[0], range[1]));
	case UVM_REQ_SHAPE_UUID:
		return (req->op.uuid(vas, params));
	case UVM_REQ_SHAPE_FN:
		break;
	}
	return (req->op.fn(fd, vas, params, td));
}

#define	UVM_IOCTL_SMALL_SIZE	288

/*
 * uvm_ioctl_dispatch - 01 section 2.2.  Returns the syscall result; the
 * request's own result travels in rmStatus.
 */
int
uvm_ioctl_dispatch(struct uvm_fd *fd, bool tools_node, uint32_t request, void *user_ptr, struct thread *td)
{
	const struct uvm_request *req;
	struct uvm_va_space *vas;
	uint8_t small[UVM_IOCTL_SMALL_SIZE] __aligned(8);
	void *params;
	NV_STATUS status;
	int error = 0;

	if (request == UVM_DEINITIALIZE)
		return (0);	/* accepted on any fd, reads nothing, does nothing */
	req = uvm_request_lookup(request);
	if (req == NULL || (req->node == UVM_REQ_TOOLS_NODE) != tools_node) {
		if (uvm.builtin_tests && !tools_node)
			uvm_log_ratelimited("request %u: built-in tests are not implemented", request);
		return (tools_node ? EINVAL : ENOSYS);
	}
	if (!sx_try_slock(&uvm.pm_lock))
		return (EAGAIN);

	params = req->size <= sizeof(small) ? small : malloc(req->size, M_NVIDIA_UVM, M_WAITOK);
	error = copyin(user_ptr, params, req->size);
	if (error != 0) {
		error = EFAULT;
		goto out;
	}
	status = uvm_global_status();
	*uvm_rm_status_field(params, req->rm_status_offset) = status;
	if (status == NV_OK) {
		vas = uvm_fd_va_space(fd);
		if (req->vas == UVM_REQ_VAS_NEEDS && vas == NULL)
			status = NV_ERR_ILLEGAL_ACTION;
		else
			status = uvm_request_run(req, fd, vas, params, td);
		*uvm_rm_status_field(params, req->rm_status_offset) = status;
		if (status != NV_OK)
			uvm_log_slow("%s: rmStatus 0x%x", req->name, (unsigned)status);
	}
	if (copyout(params, user_ptr, req->size) != 0)
		error = EFAULT;
out:
	if (params != small)
		free(params, M_NVIDIA_UVM);
	sx_sunlock(&uvm.pm_lock);
	return (error);
}
