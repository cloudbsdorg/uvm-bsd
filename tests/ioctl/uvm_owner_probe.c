/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_owner_probe.c - the two-user adversarial probe of Track #2373: user B
 * names user A's RM client handle in the four requests that carry an
 * rmCtrlFd and reach RM, and every attempt must be refused with
 * NV_ERR_INSUFFICIENT_PERMISSIONS before RM sees the handle.
 *
 *   cc -I sys -o uvm_owner_probe tests/ioctl/uvm_owner_probe.c
 *   (as root, with nvidia.ko and nvidia-uvm.ko loaded; needs no GPU registration)
 *   ./uvm_owner_probe [-v] [-j] [-a uidA] [-b uidB]     (defaults 65534 and 65533; -j: one JSON object per row)
 *   -g gid: the group both users take (the group that owns /dev/nvidiactl and the other RM nodes, mode 0660: a user outside it
 *   cannot attach); without it each user's uid is its gid, which only works where the nodes are open to everyone
 *
 * Each user, in its own process (supplementary groups dropped), opens /dev/nvidiactl
 * and /dev/nvidia-uvm, allocates an RM client (NV01_ROOT_CLIENT, the RM assigns the
 * handle), initialises UVM and passes its nvidiactl file to the other over a unix
 * socket.  Then, for register GPU, register GPU VA space, register channel, map
 * external allocation and alloc device P2P (and register GPU with an SMC reference but
 * no client), with the OTHER's handle:
 *   - own nvidiactl fd, /dev/null, /dev/zero, a closed fd, an unopened number,
 *     the GPU device file (-d, else the one /dev/nvidiaN), a dup of the own fd  -> refused
 *   - the other's nvidiactl file passed to us (the capability)  -> NOT refused
 * and with the own handle: the own fd and a dup of it -> NOT refused for ownership
 * (the request fails later for want of a registered GPU, which is the point: the check
 * let it through); an SMC reference with no client is refused even for the owner.
 * An ioctl that fails itself is a FAIL, never a pass.  -j prints one JSON object per
 * row (schema uvm-owner-probe/1) and a summary object per user.
 * The handles are printed: they are predictable (base 0xC1D00000), which is
 * why a handle is a name and not a secret.  Exit 0 only when every row held.
 */

#include <sys/types.h>
#include <sys/capsicum.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <unistd.h>

#include "nvidia/ioctl/nvidia_uvm_ioctl.h"
#include "uvm_owner_args.h"
#include "uvm_rm_client.h"

#include "uvm_owner_probe_req.h"

#include "uvm_owner_probe_rows.h"
/*
 * The group both users take instead of their own gid (-g): the group that owns /dev/nvidiactl and the other RM nodes,
 * which the driver requires of a credential that attaches (mode 0660, no longer 0666). -1: the uid is used as the gid, as before.
 */
static long long access_gid = -1;

/* -g: a whole number from 1 (not the root group) to the largest gid_t; the refusal goes to stderr, never into the JSON lines */
static int
parse_gid(const char *arg)
{
	if (uvm_owner_parse_num(arg, UVM_OWNER_GID_MIN, UVM_OWNER_GID_MAX, &access_gid) != 0) {
		fprintf(stderr, "not a usable gid: '%s' (a whole number from 1 to 4294967294: the root group is refused)\n", arg);
		return (-1);
	}
	return (0);
}

/* -a, -b: the same rule as -g, from 1 (not root) to the largest uid_t that is not -1; the refusal goes to stderr */
static int
parse_uid(const char *arg, uid_t *out)
{
	long long v;

	if (uvm_owner_parse_num(arg, UVM_OWNER_UID_MIN, UVM_OWNER_UID_MAX, &v) != 0) {
		fprintf(stderr, "not a usable uid: '%s' (a whole number from 1 to 4294967294: 0 is refused)\n", arg);
		return (-1);
	}
	*out = (uid_t)v;
	return (0);
}

static int
become(uid_t u)
{
	gid_t gid;

	/* the group the users take: the one given with -g, or their own uid; never the root group */
	gid = uvm_owner_take_gid(access_gid, (unsigned)u);

	/* the order matters: the groups and the gid go while the process is still root, then the uid */
	if (setgroups(0, NULL) != 0 || setgid(gid) != 0 || setuid(u) != 0) {
		fprintf(stderr, "cannot become uid %u (gid %lu): %s\n", (unsigned)u, (unsigned long)gid, strerror(errno));
		return (-1);
	}
	return (0);
}

static int
send_fd(int sock, int fd)
{
	struct msghdr m;
	struct iovec iov;
	char b = 'F', ctl[CMSG_SPACE(sizeof(int))];
	struct cmsghdr *c;

	memset(&m, 0, sizeof(m));
	memset(ctl, 0, sizeof(ctl));
	iov.iov_base = &b;
	iov.iov_len = 1;
	m.msg_iov = &iov;
	m.msg_iovlen = 1;
	m.msg_control = ctl;
	m.msg_controllen = sizeof(ctl);
	c = CMSG_FIRSTHDR(&m);
	c->cmsg_level = SOL_SOCKET;
	c->cmsg_type = SCM_RIGHTS;
	c->cmsg_len = CMSG_LEN(sizeof(int));
	memcpy(CMSG_DATA(c), &fd, sizeof(int));
	return (sendmsg(sock, &m, 0) == 1 ? 0 : -1);
}

static int
recv_fd(int sock)
{
	struct msghdr m;
	struct iovec iov;
	char b, ctl[CMSG_SPACE(sizeof(int))];
	struct cmsghdr *c;
	int fd = -1;

	memset(&m, 0, sizeof(m));
	iov.iov_base = &b;
	iov.iov_len = 1;
	m.msg_iov = &iov;
	m.msg_iovlen = 1;
	m.msg_control = ctl;
	m.msg_controllen = sizeof(ctl);
	if (recvmsg(sock, &m, 0) != 1)
		return (-1);
	c = CMSG_FIRSTHDR(&m);
	if (c != NULL && c->cmsg_type == SCM_RIGHTS)
		memcpy(&fd, CMSG_DATA(c), sizeof(int));
	return (fd);
}

struct peer {
	NvU32	client;
	int	ctl;
};

/* user B, in the child: allocate, send the handle and fd number, receive A's, then attack */
static void
run_b(uid_t ub, int to_a, int from_a, int sock)
{
	struct side b;
	struct peer mine, theirs;

	if (become(ub) != 0 || setup(&b) != 0)
		_exit(2);
	mine.client = b.client;
	mine.ctl = b.ctl;
	if (write(to_a, &mine, sizeof(mine)) != sizeof(mine) || read(from_a, &theirs, sizeof(theirs)) != sizeof(theirs))
		_exit(2);
	if (send_fd(sock, b.ctl) != 0)
		_exit(2);
	if (!json)
		printf("B uid %u: client 0x%x; A's client 0x%x\n", (unsigned)getuid(), b.client, theirs.client);
	attack("B", &b, theirs.client, recv_fd(sock));
	if (!json)
		printf("B: %d rows, %d failed\n", rows, fails);
	else
		printf("{\"schema\":\"uvm-owner-probe/1\",\"who\":\"B\",\"summary\":true,\"rows\":%d,\"failed\":%d}\n", rows, fails);
	fflush(stdout);
	_exit(fails != 0);
}

/* user A, in the parent: the same, against B's handle */
static int
run_a(uid_t ua, pid_t pid, int from_b, int to_b, int sock)
{
	struct side a;
	struct peer mine, theirs;
	int status;

	if (become(ua) != 0 || setup(&a) != 0) {
		kill(pid, 9);
		return (2);
	}
	mine.client = a.client;
	mine.ctl = a.ctl;
	if (read(from_b, &theirs, sizeof(theirs)) != sizeof(theirs) || write(to_b, &mine, sizeof(mine)) != sizeof(mine)) {
		kill(pid, 9);
		return (2);
	}
	if (send_fd(sock, a.ctl) != 0) {
		kill(pid, 9);
		return (2);
	}
	attack("A", &a, theirs.client, recv_fd(sock));
	if (!json)
		printf("A: %d rows, %d failed\n", rows, fails);
	else
		printf("{\"schema\":\"uvm-owner-probe/1\",\"who\":\"A\",\"summary\":true,\"rows\":%d,\"failed\":%d}\n", rows, fails);
	if (waitpid(pid, &status, 0) < 0)
		return (2);
	if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
		printf("B's run failed (status 0x%x)\n", status);
		return (1);
	}
	return (fails != 0);
}

int
main(int argc, char **argv)
{
	const char *dopt = NULL;
	int parse_only = 0;
	uid_t ua = 65534, ub = 65533;	/* the two users; the defaults are the probe's own */
	int pa[2], pb[2], sp[2], c;
	pid_t pid;

	while ((c = getopt(argc, argv, "vjna:b:d:g:")) != -1) {
		if (c == 'v')
			verbose = 1;
		else if (c == 'j')
			json = 1;
		else if (c == 'n')
			parse_only = 1;
		else if (c == 'a' || c == 'b') {
			if (parse_uid(optarg, c == 'a' ? &ua : &ub) != 0)
				return (2);
		}
		else if (c == 'd')
			dopt = optarg;
		else if (c == 'g') {
			if (parse_gid(optarg) != 0)
				return (2);
		} else {
			fprintf(stderr, "usage: uvm_owner_probe [-v] [-j (one JSON object per line)] [-n (check the options and stop; nothing is opened)] [-a uidA] [-b uidB] [-d NODE (the GPU device file, default: the one /dev/nvidiaN)] [-g gid (the group that owns the RM nodes; both users take it as their group)]\n");
			return (2);
		}
	}
	if (ua == ub) {	/* the numbers, not the words: 5 and 05 are one user */
		fprintf(diag(), "-a and -b must differ: both are uid %u (the defaults are -a 65534 and -b 65533), and the probe needs two users: pass a different -a or -b\n", (unsigned)ua);
		return (2);
	}
	if (parse_only)
		return (0);
	find_gpu_node(dopt);
	if (geteuid() != 0) {
		fprintf(diag(), "run as root: the two users are made with setuid\n");
		return (2);
	}
	if (pipe(pa) != 0 || pipe(pb) != 0 || socketpair(AF_UNIX, SOCK_STREAM, 0, sp) != 0)
		return (2);
	fflush(stdout);
	pid = fork();
	if (pid < 0)
		return (2);
	if (pid == 0) {
		close(pa[0]);
		close(pb[1]);
		close(sp[0]);
		run_b(ub, pa[1], pb[0], sp[1]);
	}
	close(pa[1]);
	close(pb[0]);
	close(sp[1]);
	return (run_a(ua, pid, pa[0], pb[1], sp[0]));
}
