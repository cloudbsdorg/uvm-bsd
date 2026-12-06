/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_owner_race_threads.h - the RM calls, the thread bodies and the thread runner of the race loops
 * Included by uvm_owner_race.c only, after its system includes: the functions are static and used there.
 */

#ifndef UVM_OWNER_RACE_THREADS_H
#define	UVM_OWNER_RACE_THREADS_H

#define	NV_ESC_RM_FREE		0x29
#define	NV_ESC_RM_MAP_MEMORY	0x4E

typedef struct { NvU32 hRoot, hObjectParent, hObjectOld, status; } race_nvos00;
typedef struct {
	NvU32 hClient, hDevice, hMemory;
	NvU64 offset __attribute__((aligned(8)));
	NvU64 length __attribute__((aligned(8)));
	NvU64 pLinearAddress __attribute__((aligned(8)));
	NvU32 status, flags;
} race_nvos33;
typedef struct { race_nvos33 params; int fd; } race_nvos33_fd;

#define	NLOOPS	5	/* the loops below; the watchdog, the range check and the usage text count them from here */
static int argc_saved;
static unsigned loop_mask;	/* the loops named on the command line, as parse_args validated them */
static int json, seconds = 10;

/*
 * a refusal of a free is EPERM from the ownership table (a file frees only the clients it owns) or the RM's
 * own refusal status; a handle that is no client answers with another status, never EPERM
 * (diagnostics never go into the JSON lines)
 */
static FILE *
diag(void)
{
	return (json ? stderr : stdout);
}
static atomic_int stop, progress, bad, last_bad;
static atomic_uint cur_handle;
static atomic_long iters_a, iters_b, refused, other, ioctl_failed, open_failed;

static int uvm_ioctl(int fd, unsigned long raw, void *p) { return (ioctl(fd, UVM_IOCTL_NATIVE(raw), p)); }

static NvU32
rm_alloc_client(int ctl)
{
	NvU32 client;

	if (uvm_rm_alloc_client(ctl, UVM_RM_CLASS_ROOT_CLIENT, &client, NULL) != 0)
		return (0);
	return (client);
}

#define	FREE_NONE	0	/* no client there (or the free failed some other way) */
#define	FREE_REFUSED	1	/* the free reached a client and was refused (EPERM from the table, or the RM refusal): a contact */
#define	FREE_DONE	2	/* the free freed a client */

static int
rm_free_client(int ctl, NvU32 h)
{
	race_nvos00 f = { h, h, h, 0 };

	if (ioctl(ctl, _IOWR(UVM_RM_IOCTL_MAGIC, NV_ESC_RM_FREE, race_nvos00), &f) != 0)
		return (errno == EPERM ? FREE_REFUSED : FREE_NONE);
	if (f.status == NV_ERR_INSUFFICIENT_PERMISSIONS)
		return (FREE_REFUSED);
	return (f.status == 0 ? FREE_DONE : FREE_NONE);
}

static int
register_channel(int uvm, int ctl, NvU32 client)
{
	UVM_REGISTER_CHANNEL_PARAMS p;

	memset(&p, 0, sizeof(p));
	p.rmCtrlFd = ctl;
	p.hClient = client;
	p.hChannel = client + 1;
	p.base = 0x10000;
	p.length = 0x10000;
	if (uvm_ioctl(uvm, UVM_REGISTER_CHANNEL, &p) != 0) {
		atomic_fetch_add(&ioctl_failed, 1);
		return (-1);
	}
	if (p.rmStatus == NV_ERR_INSUFFICIENT_PERMISSIONS)
		atomic_fetch_add(&refused, 1);
	else
		atomic_fetch_add(&other, 1);
	return ((int)p.rmStatus);
}

struct ctx { int ctl, uvm; };
static int open_pair(struct ctx *c, int init)
{
	UVM_INITIALIZE_PARAMS ip;

	c->ctl = open("/dev/nvidiactl", O_RDWR);
	c->uvm = open("/dev/nvidia-uvm", O_RDWR);
	if (c->ctl < 0 || c->uvm < 0)
		return (-1);
	memset(&ip, 0, sizeof(ip));
	if (init && (uvm_ioctl(c->uvm, UVM_INITIALIZE, &ip) != 0 || ip.rmStatus != NV_OK))
		return (-1);
	return (0);
}

static void *
t_register(void *arg)
{
	struct ctx *c = arg;

	while (!atomic_load(&stop)) {
		register_channel(c->uvm, c->ctl, atomic_load(&cur_handle));
		atomic_fetch_add(&iters_a, 1);
		atomic_fetch_add(&progress, 1);
	}
	return (NULL);
}

static void *
t_realloc(void *arg)
{
	struct ctx *c = arg;
	NvU32 h;

	while (!atomic_load(&stop)) {
		h = atomic_load(&cur_handle);
		rm_free_client(c->ctl, h);
		h = rm_alloc_client(c->ctl);
		if (h != 0)
			atomic_store(&cur_handle, h);
		atomic_fetch_add(&iters_b, 1);
		atomic_fetch_add(&progress, 1);
	}
	return (NULL);
}

static atomic_int pub_fd = -1;
static atomic_uint pub_handle;

/* loop 2, thread 2: a fresh nvidiactl file and client each time, published, then closed while a request may hold it */
static void *
t_open_close(void *arg)
{
	struct ctx *c = arg;
	NvU32 h;
	int fd;

	(void)c;
	while (!atomic_load(&stop)) {
		fd = open("/dev/nvidiactl", O_RDWR);
		if (fd < 0)
			continue;
		h = rm_alloc_client(fd);
		atomic_store(&pub_handle, h);
		atomic_store(&pub_fd, fd);
		sched_yield();
		close(fd);
		atomic_fetch_add(&iters_b, 1);
		atomic_fetch_add(&progress, 1);
	}
	return (NULL);
}

/* loop 2, thread 1: registrations on whatever file is published (it may be closing: refused or a normal RM status) */
static void *
t_register_pub(void *arg)
{
	struct ctx *c = arg;

	while (!atomic_load(&stop)) {
		register_channel(c->uvm, atomic_load(&pub_fd), atomic_load(&pub_handle));
		atomic_fetch_add(&iters_a, 1);
		atomic_fetch_add(&progress, 1);
	}
	return (NULL);
}

/* loop 4, thread 1: MAP_MEMORY naming a fresh nvidiactl file that thread 2 closes at once */
static void *
t_map_close(void *arg)
{
	struct ctx *c = arg;
	race_nvos33_fd m;
	int fd, old;

	while (!atomic_load(&stop)) {
		fd = open("/dev/nvidiactl", O_RDWR);
		if (fd < 0) {
			atomic_fetch_add(&open_failed, 1);	/* counted, not silent; the closer frees descriptors */
			sched_yield();
			continue;
		}
		old = atomic_exchange(&pub_fd, fd);
		if (old >= 0 && old != fd)	/* the closer takes its descriptor by exchange too, so each is closed once */
			close(old);	/* the closer did not get to it: never leak a descriptor */
		memset(&m, 0, sizeof(m));
		m.params.hClient = atomic_load(&cur_handle);
		m.fd = fd;
		(void)ioctl(c->ctl, _IOWR(UVM_RM_IOCTL_MAGIC, NV_ESC_RM_MAP_MEMORY, race_nvos33_fd), &m);
		atomic_fetch_add(&iters_a, 1);
		atomic_fetch_add(&progress, 1);
	}
	return (NULL);
}

static void *
t_closer(void *arg)
{
	int fd;

	(void)arg;
	while (!atomic_load(&stop)) {
		fd = atomic_exchange(&pub_fd, -1);
		if (fd >= 0)
			close(fd);	/* the last descriptor of that file: the close runs inside or after the RM call */
		atomic_fetch_add(&iters_b, 1);
	}
	return (NULL);
}

static void
run_threads(void *(*f1)(void *), void *(*f2)(void *), struct ctx *c)
{
	pthread_t t1, t2;
	int last = -1, stalled = 0, s;

	atomic_store(&stop, 0);
	atomic_store(&progress, 0);
	pthread_create(&t1, NULL, f1, c);
	pthread_create(&t2, NULL, f2, c);
	for (s = 0; s < seconds; s++) {
		sleep(1);
		if (atomic_load(&progress) == last) {
			if (++stalled >= 5) {
				atomic_store(&bad, 1);
				fprintf(diag(), "FAIL: no progress for 5 s: a deadlock\n");
				fflush(diag());
				_exit(3);	/* the threads are stuck in the kernel */
			}
		} else {
			stalled = 0;
			last = atomic_load(&progress);
		}
	}
	atomic_store(&stop, 1);
	pthread_join(t1, NULL);
	pthread_join(t2, NULL);
}

#endif /* UVM_OWNER_RACE_THREADS_H */
