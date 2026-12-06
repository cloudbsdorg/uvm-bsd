/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_ioctl_test_base.h - the includes, the CHECK macro, the ioctl helpers and the node and fd state tests of the ioctl harness
 * Included by uvm_ioctl_test.c only, after its system includes: the functions are static and used there.
 */

#ifndef UVM_IOCTL_TEST_BASE_H
#define	UVM_IOCTL_TEST_BASE_H

#include <sys/types.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "nvidia/ioctl/nvidia_uvm_ioctl.h"
#include "uvm_rm_client.h"
#include "uvm_rm_node.h"

static int verbose;
static int fails, passes, skips;

#define	CHECK(cond, ...) do {						\
	if (cond) {							\
		passes++;						\
		if (verbose) { printf("ok   "); printf(__VA_ARGS__); printf("\n"); } \
	} else {							\
		fails++;						\
		printf("FAIL %s:%d: ", __FILE__, __LINE__);		\
		printf(__VA_ARGS__);					\
		printf(" (errno %d %s)\n", errno, strerror(errno));	\
	}								\
} while (0)

static int
uvm_ioctl(int fd, unsigned long raw, void *params)
{
	/*
	 * errno is cleared first so that the errno a failing check prints is
	 * this call's own: a call that succeeds leaves errno at zero, and a
	 * stale value from an earlier failure cannot be read as this one's.
	 */
	errno = 0;
	return (ioctl(fd, UVM_IOCTL_NATIVE(raw), params));
}

static int
open_main(void)
{
	int fd = open("/dev/nvidia-uvm", O_RDWR);

	if (fd < 0) {
		printf("cannot open /dev/nvidia-uvm: %s\n", strerror(errno));
		exit(2);
	}
	return (fd);
}

static int
initialize(int fd, NvU64 flags, NV_STATUS *status)
{
	UVM_INITIALIZE_PARAMS p;
	int r;

	memset(&p, 0, sizeof(p));
	p.flags = flags;
	r = uvm_ioctl(fd, UVM_INITIALIZE, &p);
	*status = p.rmStatus;
	return (r);
}

static void
test_nodes_and_unknown(void)
{
	int fd, tfd, r;
	UVM_REGISTER_GPU_PARAMS rg;

	fd = open_main();
	tfd = open("/dev/nvidia-uvm-tools", O_RDWR);
	CHECK(tfd >= 0, "open /dev/nvidia-uvm-tools");

	/* unknown number 1000 on the main node: ENOSYS; 37 on the tools node: EINVAL */
	errno = 0;
	r = uvm_ioctl(fd, 1000, &rg);
	CHECK(r == -1 && errno == ENOSYS, "unknown ioctl 1000 fails with ENOSYS");
	memset(&rg, 0, sizeof(rg));
	errno = 0;
	r = uvm_ioctl(tfd, UVM_REGISTER_GPU, &rg);
	CHECK(r == -1 && errno == EINVAL, "ioctl 37 on the tools node fails with EINVAL");
	/* retired numbers 1-7, 9, 10-22, 35 and 2047: ENOSYS */
	errno = 0;
	r = uvm_ioctl(fd, 9, &rg);
	CHECK(r == -1 && errno == ENOSYS, "retired ioctl 9 fails with ENOSYS");
	errno = 0;
	r = uvm_ioctl(fd, 35, &rg);
	CHECK(r == -1 && errno == ENOSYS, "retired ioctl 35 fails with ENOSYS");
	{
		UVM_IS_8_SUPPORTED_PARAMS p8;

		memset(&p8, 0, sizeof(p8));
		errno = 0;
		r = uvm_ioctl(fd, UVM_IS_8_SUPPORTED, &p8);
		CHECK(r == -1 && errno == ENOSYS, "UVM_IS_8_SUPPORTED (2047) fails with ENOSYS");
	}
	/* a bad parameter pointer: EFAULT */
	errno = 0;
	r = uvm_ioctl(fd, UVM_PAGEABLE_MEM_ACCESS, (void *)(uintptr_t)0x10);
	CHECK(r == -1 && errno == EFAULT, "unreadable parameter memory fails with EFAULT");
	/* DEINITIALIZE on an uninitialised fd: 0 */
	r = uvm_ioctl(fd, UVM_DEINITIALIZE, NULL);
	CHECK(r == 0, "UVM_DEINITIALIZE on an uninitialised fd returns 0");
	if (tfd >= 0)
		close(tfd);
	close(fd);
}

static void
test_fd_states(void)
{
	UVM_PAGEABLE_MEM_ACCESS_PARAMS pma;
	UVM_MM_INITIALIZE_PARAMS mm;
	NV_STATUS st;
	int fd, fd2, r;

	fd = open_main();
	/* a VA-space ioctl before UVM_INITIALIZE: syscall 0, rmStatus NV_ERR_ILLEGAL_ACTION */
	memset(&pma, 0, sizeof(pma));
	r = uvm_ioctl(fd, UVM_PAGEABLE_MEM_ACCESS, &pma);
	CHECK(r == 0 && pma.rmStatus == NV_ERR_ILLEGAL_ACTION, "ioctl before INITIALIZE: rmStatus ILLEGAL_ACTION, r=%d st=%#x",
	    r, pma.rmStatus);
	/* an invalid flag */
	r = initialize(fd, 1ULL << 5, &st);
	CHECK(r == 0 && st == NV_ERR_INVALID_ARGUMENT, "INITIALIZE with an unknown flag: INVALID_ARGUMENT (%#x)", st);
	/* then a good one */
	r = initialize(fd, UVM_INIT_FLAGS_DISABLE_HMM, &st);
	CHECK(r == 0 && st == NV_OK, "INITIALIZE: NV_OK (%#x)", st);
	/* twice: same flags NV_OK, different flags INVALID_ARGUMENT */
	r = initialize(fd, UVM_INIT_FLAGS_DISABLE_HMM, &st);
	CHECK(r == 0 && st == NV_OK, "INITIALIZE again, same flags: NV_OK (%#x)", st);
	r = initialize(fd, 0, &st);
	CHECK(r == 0 && st == NV_ERR_INVALID_ARGUMENT, "INITIALIZE again, other flags: INVALID_ARGUMENT (%#x)", st);
	/* pageable memory access: 0 */
	memset(&pma, 0xff, sizeof(pma));
	r = uvm_ioctl(fd, UVM_PAGEABLE_MEM_ACCESS, &pma);
	CHECK(r == 0 && pma.rmStatus == NV_OK && pma.pageableMemAccess == 0, "PAGEABLE_MEM_ACCESS is 0");

	/* MM_INITIALIZE: a second fd bound to the first; this platform answers NOTHING_TO_DO or NV_OK */
	fd2 = open_main();
	memset(&mm, 0, sizeof(mm));
	mm.uvmFd = fd;
	r = uvm_ioctl(fd2, UVM_MM_INITIALIZE, &mm);
	CHECK(r == 0 && mm.rmStatus == NV_OK, "MM_INITIALIZE on a VA-space fd: NV_OK (%#x)", mm.rmStatus);
	/* the fd is MM now: asking again on it, or on the VA-space fd itself, is IN_USE (01 section 3.4) */
	mm.uvmFd = fd;
	r = uvm_ioctl(fd2, UVM_MM_INITIALIZE, &mm);
	CHECK(r == 0 && mm.rmStatus == NV_ERR_IN_USE, "MM_INITIALIZE on an MM fd: IN_USE (%#x)", mm.rmStatus);
	r = uvm_ioctl(fd, UVM_MM_INITIALIZE, &mm);
	CHECK(r == 0 && mm.rmStatus == NV_ERR_IN_USE, "MM_INITIALIZE on a VA-space fd: IN_USE (%#x)", mm.rmStatus);
	/* the binding is ALIVE: a second MM fd for the same VA space is INVALID_STATE */
	{
		int fd4 = open_main();

		r = uvm_ioctl(fd4, UVM_MM_INITIALIZE, &mm);
		CHECK(r == 0 && mm.rmStatus == NV_ERR_INVALID_STATE, "second MM fd: INVALID_STATE (%#x)", mm.rmStatus);
		close(fd4);
	}
	/* an MM fd accepts no VA-space ioctl */
	memset(&pma, 0, sizeof(pma));
	r = uvm_ioctl(fd2, UVM_PAGEABLE_MEM_ACCESS, &pma);
	CHECK(r == 0 && pma.rmStatus == NV_ERR_ILLEGAL_ACTION, "VA-space ioctl on an MM fd: ILLEGAL_ACTION (%#x)",
	    pma.rmStatus);
	/* with a bad fd */
	mm.uvmFd = -1;
	r = uvm_ioctl(fd2, UVM_MM_INITIALIZE, &mm);
	CHECK(r == 0 && mm.rmStatus == NV_ERR_INVALID_ARGUMENT, "MM_INITIALIZE with a closed fd: INVALID_ARGUMENT (%#x)",
	    mm.rmStatus);
	/* with an uninitialised UVM fd */
	{
		int fd3 = open_main();

		mm.uvmFd = fd3;
		r = uvm_ioctl(fd2, UVM_MM_INITIALIZE, &mm);
		CHECK(r == 0 && mm.rmStatus == NV_ERR_INVALID_ARGUMENT,
		    "MM_INITIALIZE naming an uninitialised fd: INVALID_ARGUMENT (%#x)", mm.rmStatus);
		close(fd3);
	}
	close(fd2);
	close(fd);
}

#endif /* UVM_IOCTL_TEST_BASE_H */
