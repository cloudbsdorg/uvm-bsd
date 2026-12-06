/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_owner_probe_req.h - the output helpers, the two sides, the ioctl and the request of the ownership probe
 * Included by uvm_owner_probe.c only, after its system includes: the functions are static and used there.
 */

#ifndef UVM_OWNER_PROBE_REQ_H
#define	UVM_OWNER_PROBE_REQ_H

static int verbose, fails, rows, json;

/*
 * the human messages go to stderr when the JSON lines are wanted (-j), so the JSON stream holds only JSON; in
 * the plain mode they go to stdout, where a person reads them.
 */
static FILE *
diag(void)
{
	return (json ? stderr : stdout);
}

struct side {
	int	ctl;		/* this side's nvidiactl fd */
	int	uvm;		/* this side's nvidia-uvm fd */
	NvU32	client;		/* the RM client allocated on ctl */
};

static int
uvm_ioctl(int fd, unsigned long raw, void *params)
{
	errno = 0;
	return (ioctl(fd, UVM_IOCTL_NATIVE(raw), params));
}

static int
setup(struct side *s)
{
	UVM_INITIALIZE_PARAMS ip;
	NvU32 client, status;

	s->ctl = open("/dev/nvidiactl", O_RDWR);
	if (s->ctl < 0) {
		fprintf(diag(), "cannot open /dev/nvidiactl: %s (is nvidia.ko loaded?)\n", strerror(errno));
		return (-1);
	}
	s->uvm = open("/dev/nvidia-uvm", O_RDWR);
	if (s->uvm < 0) {
		fprintf(diag(), "cannot open /dev/nvidia-uvm: %s (is nvidia-uvm.ko loaded?)\n", strerror(errno));
		return (-1);
	}
	if (uvm_rm_alloc_client(s->ctl, UVM_RM_CLASS_ROOT, &client, &status) != 0) {
		fprintf(diag(), "RM client allocation failed: errno %d status 0x%x\n", errno, (unsigned)status);
		return (-1);
	}
	s->client = client;
	memset(&ip, 0, sizeof(ip));
	if (uvm_ioctl(s->uvm, UVM_INITIALIZE, &ip) != 0 || ip.rmStatus != NV_OK) {
		fprintf(diag(), "UVM_INITIALIZE failed: errno %d status 0x%x\n", errno, ip.rmStatus);
		return (-1);
	}
	return (0);
}

#define	IOCTL_FAILED	(~0u)

static int last_errno;

/* the four requests; returns rmStatus, or IOCTL_FAILED when the ioctl itself failed (errno in last_errno) */
static NvU32
request(int uvm, int which, int ctl_fd, NvU32 client)
{
	NvU32 st;
	int r;

	switch (which) {
	case 0: {
		UVM_REGISTER_GPU_PARAMS p;

		memset(&p, 0, sizeof(p));
		p.rmCtrlFd = ctl_fd;
		p.hClient = client;
		r = uvm_ioctl(uvm, UVM_REGISTER_GPU, &p);
		st = p.rmStatus;
		break;
	}
	case 1: {
		UVM_REGISTER_GPU_VASPACE_PARAMS p;

		memset(&p, 0, sizeof(p));
		p.rmCtrlFd = ctl_fd;
		p.hClient = client;
		p.hVaSpace = client + 1;
		r = uvm_ioctl(uvm, UVM_REGISTER_GPU_VASPACE, &p);
		st = p.rmStatus;
		break;
	}
	case 2: {
		UVM_REGISTER_CHANNEL_PARAMS p;

		memset(&p, 0, sizeof(p));
		p.rmCtrlFd = ctl_fd;
		p.hClient = client;
		p.hChannel = client + 1;
		p.base = 0x10000;
		p.length = 0x10000;
		r = uvm_ioctl(uvm, UVM_REGISTER_CHANNEL, &p);
		st = p.rmStatus;
		break;
	}
	case 4: {
		UVM_ALLOC_DEVICE_P2P_PARAMS p;

		memset(&p, 0, sizeof(p));
		p.rmCtrlFd = ctl_fd;
		p.hClient = client;
		p.hMemory = client + 1;
		p.length = 0x10000;
		r = uvm_ioctl(uvm, UVM_ALLOC_DEVICE_P2P, &p);
		st = p.rmStatus;
		break;
	}
	case 5: {		/* an SMC partition reference without its client */
		UVM_REGISTER_GPU_PARAMS p;

		memset(&p, 0, sizeof(p));
		p.rmCtrlFd = ctl_fd;
		p.hClient = 0;
		p.hSmcPartRef = 5;
		r = uvm_ioctl(uvm, UVM_REGISTER_GPU, &p);
		st = p.rmStatus;
		break;
	}
	default: {
		UVM_MAP_EXTERNAL_ALLOCATION_PARAMS p;

		memset(&p, 0, sizeof(p));
		p.base = 0x200000;
		p.length = 0x10000;
		p.rmCtrlFd = ctl_fd;
		p.hClient = client;
		p.hMemory = client + 1;
		p.gpuAttributesCount = 1;
		r = uvm_ioctl(uvm, UVM_MAP_EXTERNAL_ALLOCATION, &p);
		st = p.rmStatus;
		break;
	}
	}
	last_errno = errno;
	return (r != 0 ? IOCTL_FAILED : st);
}

#define	NREQUESTS	6
static const char *const names[] = { "register GPU", "register GPU VA space", "register channel",
    "map external allocation", "alloc device P2P", "register GPU (SMC reference, no client)" };

#endif /* UVM_OWNER_PROBE_REQ_H */
