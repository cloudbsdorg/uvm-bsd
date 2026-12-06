/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_ioctl_table.h - the types of the request table: the row, its node, VA space need and handler shape
 */

#ifndef UVM_IOCTL_TABLE_H
#define UVM_IOCTL_TABLE_H

#include "nvidia/ioctl/nvidia_uvm_ioctl.h"

struct uvm_fd;
struct uvm_va_space;
struct thread;

/* the device node a request is accepted on */
enum uvm_req_node {
	UVM_REQ_MAIN_NODE,	/* /dev/nvidia-uvm */
	UVM_REQ_TOOLS_NODE	/* /dev/nvidia-uvm-tools */
};

/* whether the fd must have a VA space (NV_ERR_ILLEGAL_ACTION otherwise) */
enum uvm_req_vas {
	UVM_REQ_VAS_NONE,
	UVM_REQ_VAS_NEEDS
};

/* how the dispatcher calls the handler */
enum uvm_req_shape {
	UVM_REQ_SHAPE_FN,	/* handler(fd, vas, params, td) */
	UVM_REQ_SHAPE_PARAMS,	/* op(vas, params) */
	UVM_REQ_SHAPE_RANGE,	/* op(vas, base, length): the first two 64-bit words of the parameters */
	UVM_REQ_SHAPE_UUID	/* op(vas, uuid): the processor UUID at offset 0 of the parameters */
};

typedef NV_STATUS uvm_handler_t(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td);
typedef NV_STATUS uvm_vas_params_op_t(struct uvm_va_space *vas, void *params);
typedef NV_STATUS uvm_vas_range_op_t(struct uvm_va_space *vas, uint64_t base, uint64_t length);
typedef NV_STATUS uvm_vas_uuid_op_t(struct uvm_va_space *vas, const NvProcessorUuid *uuid);

struct uvm_request {
	uint32_t		number;
	const char		*name;
	size_t			size;
	size_t			rm_status_offset;	/* where rmStatus sits in the structure */
	enum uvm_req_vas	vas;
	enum uvm_req_node	node;
	enum uvm_req_shape	shape;
	union {
		uvm_handler_t		*fn;
		uvm_vas_params_op_t	*params;
		uvm_vas_range_op_t	*range;
		uvm_vas_uuid_op_t	*uuid;
	} op;
};

#endif /* UVM_IOCTL_TABLE_H */
