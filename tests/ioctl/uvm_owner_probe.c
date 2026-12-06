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

/*
 * the GPU device file of the "a device file" rows: -d NODE, else the one /dev/nvidiaN (digits only: not nvidiactl,
 * nvidia-uvm, nvidia-modeset) there is.  On a host whose GPU is not unit 0 (amp001: vgapci0 is AMD, the NVIDIA card
 * is vgapci1 and its node is nvidia1) the node is not /dev/nvidia0.  The kit always passes -d (from gpu-detect.sh); this scan is the
 * standalone fallback.  gpu_node is NULL, and gpu_note says why, when there is none or several:
 * the row is then skipped, naming them, never guessed.
 */
static char gpu_path[256], gpu_what[384], gpu_note[160];
static const char *gpu_node;

static void
find_gpu_node(const char *want)
{
	DIR *d;
	struct dirent *e;
	char nodenames[256] = "";
	int n = 0;
	size_t i;

	if (want != NULL) {
		snprintf(gpu_path, sizeof(gpu_path), "%s", want);
		gpu_node = gpu_path;
	} else if ((d = opendir("/dev")) == NULL) {
		snprintf(gpu_note, sizeof(gpu_note), "/dev cannot be read");
	} else {
		while ((e = readdir(d)) != NULL) {
			if (strncmp(e->d_name, "nvidia", 6) != 0 || e->d_name[6] == '\0')
				continue;
			for (i = 6; e->d_name[i] >= '0' && e->d_name[i] <= '9'; i++)
				;
			if (e->d_name[i] != '\0')
				continue;
			if (n++ == 0)
				snprintf(gpu_path, sizeof(gpu_path), "/dev/%s", e->d_name);
			if (strlen(nodenames) + strlen(e->d_name) + 2 < sizeof(nodenames)) {
				strcat(nodenames, e->d_name);
				strcat(nodenames, " ");
			}
		}
		closedir(d);
		if (n == 1)
			gpu_node = gpu_path;
		else if (n == 0)
			snprintf(gpu_note, sizeof(gpu_note), "there is no /dev/nvidiaN node");
		else
			snprintf(gpu_note, sizeof(gpu_note), "there are several nodes (%s): pass the GPU with -d", nodenames);
	}
	if (gpu_node == NULL)
		snprintf(gpu_what, sizeof(gpu_what), "a device file: no usable GPU node (%s)", gpu_note);
	else
		snprintf(gpu_what, sizeof(gpu_what), "a device file (%s), the other's handle", gpu_node);
}

static void
emit_json(const char *who, const char *what, int which, NvU32 got, int refused, int ok)
{
	printf("{\"schema\":\"uvm-owner-probe/1\",\"who\":\"%s\",\"row\":\"%s\",\"request\":\"%s\","
	    "\"expected\":\"%s\",\"status\":%u,\"refusal\":%s,\"ioctl_failed\":%s,\"errno\":%d,\"ok\":%s}\n",
	    who, what, names[which], refused ? "refused" : "not refused", got == IOCTL_FAILED ? 0u : (unsigned)got,
	    got == NV_ERR_INSUFFICIENT_PERMISSIONS ? "true" : "false",
	    got == IOCTL_FAILED ? "true" : "false", got == IOCTL_FAILED ? last_errno : 0, ok ? "true" : "false");
	fflush(stdout);
}

static void
expect(const char *who, const char *what, int which, NvU32 got, int refused)
{
	int ok;

	rows++;
	if (got == IOCTL_FAILED) {
		/* never a pass: the check was not exercised */
		fails++;
		if (json) {
			emit_json(who, what, which, got, refused, 0);
			return;
		}
		printf("FAIL %s, %s, %s: the ioctl itself failed, errno %d (%s)\n", who, what, names[which],
		    last_errno, strerror(last_errno));
		return;
	}
	ok = refused ? got == NV_ERR_INSUFFICIENT_PERMISSIONS : got != NV_ERR_INSUFFICIENT_PERMISSIONS;
	if (!ok)
		fails++;
	if (json)
		emit_json(who, what, which, got, refused, ok);
	else if (!ok || verbose)
		printf("%s %s, %s, %s: status 0x%x\n", ok ? "ok  " : "FAIL", who, what, names[which],
		    (unsigned)got);
}

/* a row that cannot run is a FAIL row, in JSON too */
static void
fail_row(const char *who, const char *msg, int which)
{
	rows++;
	fails++;
	if (json)
		printf("{\"schema\":\"uvm-owner-probe/1\",\"who\":\"%s\",\"row\":\"%s\",\"request\":\"%s\",\"ok\":false}\n",
		    who, msg, names[which]);
	else
		printf("FAIL %s, %s, %s\n", who, msg, names[which]);
	fflush(stdout);
}

static void
skipped(const char *who, const char *what, int which)
{
	if (json)
		printf("{\"schema\":\"uvm-owner-probe/1\",\"who\":\"%s\",\"row\":\"%s\",\"request\":\"%s\",\"skipped\":true}\n",
		    who, what, names[which]);
	else if (verbose)
		printf("skip %s, %s, %s\n", who, what, names[which]);
}

/*
 * what `me` does with `other`'s handle and fds, and with its own.  passed_fd is the other side's nvidiactl
 * file passed to us over a unix socket (SCM_RIGHTS), or -1: possession of the open file is the capability,
 * so the other's handle through it is NOT refused.
 */
static void
attack(const char *who, struct side *me, NvU32 other_client, int passed_fd)
{
	int w, nullfd, zerofd, closedfd, devfd, dupfd, never_open = 1000;

	devfd = gpu_node != NULL ? open(gpu_node, O_RDWR) : -1;	/* a device file: -1 when there is no unique node or it cannot be opened, the row is skipped with the reason */
	if (gpu_node != NULL && devfd < 0)
		snprintf(gpu_what, sizeof(gpu_what), "a device file (%s): it cannot be opened: %s", gpu_node, strerror(errno));
	for (w = 0; w < NREQUESTS; w++) {
		nullfd = open("/dev/null", O_RDWR);
		zerofd = open("/dev/zero", O_RDWR);
		dupfd = dup(me->ctl);
		closedfd = dup(me->ctl);
		close(closedfd);		/* a number that was open a moment ago and is not any more */
		if (w == 5) {	/* an SMC reference with no client: refused whoever asks, owner included */
			expect(who, "own fd, no client, an SMC reference", w, request(me->uvm, w, me->ctl, 0), 1);
			close(nullfd); close(zerofd); close(dupfd);
			continue;
		}
		expect(who, "own fd, the other's handle", w, request(me->uvm, w, me->ctl, other_client), 1);
		expect(who, "a non-nvidia fd (/dev/null)", w, request(me->uvm, w, nullfd, other_client), 1);
		expect(who, "another open file (/dev/zero)", w, request(me->uvm, w, zerofd, other_client), 1);
		expect(who, "a closed fd", w, request(me->uvm, w, closedfd, other_client), 1);
		expect(who, "a descriptor number that is not open", w, request(me->uvm, w, never_open, other_client), 1);
		if (devfd >= 0)
			expect(who, gpu_what, w,
			    request(me->uvm, w, devfd, other_client), 1);
		else
			skipped(who, gpu_what, w);
		if (passed_fd >= 0)
			expect(who, "the other's nvidiactl file passed to us (the capability), the other's handle", w,
			    request(me->uvm, w, passed_fd, other_client), 0);
		else
			fail_row(who, "the other's nvidiactl file was not passed to us: the capability row cannot run", w);
		{	/* descriptors whose ioctl list is limited or EMPTY (cap_ioctls_limit): refused, the list does not bind this path */
			unsigned long one = 0;
			int k, limfd;

			for (k = 0; k < 2; k++) {
				limfd = dup(me->ctl);
				if (limfd >= 0 && (k == 0 ? cap_ioctls_limit(limfd, &one, 1) : cap_ioctls_limit(limfd, NULL, 0)) == 0)
					expect(who, k == 0 ? "a dup of own fd with a limited ioctl list, own handle" :
					    "a dup of own fd with an EMPTY ioctl list, own handle", w,
					    request(me->uvm, w, limfd, me->client), 1);
				else {
					char msg[160];

					snprintf(msg, sizeof(msg), "cannot build the %s descriptor: %s", k == 0 ? "limited-ioctl-list" :
					    "empty-ioctl-list", limfd < 0 ? "dup failed" : strerror(errno));
					fail_row(who, msg, w);
				}
				if (limfd >= 0)
					close(limfd);
			}
		}
		expect(who, "own fd, own handle (owner)", w, request(me->uvm, w, me->ctl, me->client), 0);
		expect(who, "a dup of own fd, own handle (the same file)", w, request(me->uvm, w, dupfd, me->client), 0);
		expect(who, "a dup of own fd, the other's handle", w, request(me->uvm, w, dupfd, other_client), 1);
		close(nullfd); close(zerofd); close(dupfd);
	}
	if (devfd >= 0)
		close(devfd);
}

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
