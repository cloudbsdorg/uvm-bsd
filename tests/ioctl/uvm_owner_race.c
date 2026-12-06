/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_owner_race.c - the race loops of Track #2373 for a test boot (not run
 * on a build host: they need nvidia.ko and nvidia-uvm.ko loaded).  Each loop
 * runs for -t seconds and passes when it makes progress the whole time (a
 * watchdog fails a stall), prints how many iterations ran and the statuses it
 * saw, and leaves nothing behind; tests/ioctl/run_owner_boot.sh then checks the
 * console, wait channels (nvcobusy) and open files.
 *
 *   1 same-process free race: T1 loops UVM_REGISTER_CHANNEL with its own fd and
 *     handle while T2 loops NV_ESC_RM_FREE plus re-allocation of that client
 *   2 close race: T1 loops registrations on the nvidiactl file T2 has just opened
 *     and allocated a client on; T2 closes it right away (the last descriptor goes
 *     while a request may hold the file)
 *   3 two users, reuse race: A loops client allocation and free; B loops
 *     allocation, free and registrations with its own handle and with A's
 *     last-seen handle (which must always be refused)
 *   4 the lock-order reproducer: one thread loops NV_ESC_RM_MAP_MEMORY naming a
 *     fresh nvidiactl fd that a second thread closes meanwhile, while another
 *     process loops root client allocation and free (the unfixed order hangs the
 *     RM here); a watchdog fails any run that does not finish
 *   5 a stranger's free of the handles next to the victim's: process S loops
 *     NV_ESC_RM_FREE of the handles just after the victim's newest client, on its
 *     own file (iterations_b counts the frees that met a client, recorded or not), while victim V loops client allocation and UVM_REGISTER_CHANNEL
 *     with its own fd and handle.  V's request may be refused while one such free
 *     is in flight, so each client is retried; a client that is refused every
 *     time (its record was lost to the stranger) fails the loop
 *
 * A loop that proves nothing is not ok: it prints RE-RUN and the program exits 4 (a loop that failed
 * exits 1, and 3 is the watchdog).  A loop is vacuous when either iteration count is 0 or, in loop 4,
 * when its open failures are at least its successful opens: a run in which the opens failed is a
 * re-run, not a pass.
 *
 *   cc -I sys -o uvm_owner_race tests/ioctl/uvm_owner_race.c -lpthread
 *   ./uvm_owner_race [-j] [-t seconds] [-g gid] [1|2|3|4|5 ...]     (root, for loops 3, 4 and 5)
 *   -g gid: the group both dropped users take (the group that owns /dev/nvidiactl and the other RM nodes, mode 0660);
 *   without it each user's uid is its gid, which only works where the nodes are open to everyone
 */
#include <sys/types.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "nvidia/ioctl/nvidia_uvm_ioctl.h"
#include "uvm_owner_args.h"
#include "uvm_rm_client.h"

#include "uvm_owner_race_threads.h"

/* the one rule: vacuous when either count is 0 or, in loop 4, when the open failures are at least the successful opens (no division) */
static int
vacuous_loop(int loop, long a, long b, long open_fail)
{
	return (a == 0 || b == 0 || (loop == 4 && 2 * open_fail >= a + open_fail));
}

static void
report(int loop, const char *what)
{
	long a = atomic_load(&iters_a), b = atomic_load(&iters_b);
	int vac = vacuous_loop(loop, a, b, (long)atomic_load(&open_failed));
	int failed = atomic_load(&bad);	/* a check that failed before the vacuity rule: never hidden by it */

	if (vac) {
		atomic_store(&bad, 1);
		fprintf(diag(), "RE-RUN: loop %d is vacuous (iterations %ld + %ld, %ld open failures): nothing was proved\n",
		    loop, a, b, (long)atomic_load(&open_failed));
	}
	if (json)
		printf("{\"schema\":\"uvm-owner-race/1\",\"loop\":%d,\"what\":\"%s\",\"seconds\":%d,\"iterations_a\":%ld,"
		    "\"iterations_b\":%ld,\"refused\":%ld,\"other_status\":%ld,\"ioctl_failed\":%ld,\"open_failed\":%ld,\"failed\":%s,\"vacuous\":%s,\"ok\":%s}\n",
		    loop, what, seconds, a, b, (long)atomic_load(&refused), (long)atomic_load(&other),
		    (long)atomic_load(&ioctl_failed), (long)atomic_load(&open_failed), failed ? "true" : "false",
		    vac ? "true" : "false", atomic_load(&bad) ? "false" : "true");
	else
		printf("%s loop %d (%s): %ld + %ld iterations, %ld refused, %ld other statuses, %ld ioctl failures, %ld open failures\n",
		    failed ? "FAIL" : (vac ? "RE-RUN" : "ok  "), loop, what, a, b, (long)atomic_load(&refused),
		    (long)atomic_load(&other), (long)atomic_load(&ioctl_failed), (long)atomic_load(&open_failed));
	fflush(stdout);
	atomic_store(&iters_a, 0); atomic_store(&iters_b, 0); atomic_store(&refused, 0);
	atomic_store(&other, 0); atomic_store(&ioctl_failed, 0); atomic_store(&open_failed, 0);
	/* this loop's verdict (1 failed, 4 vacuous only); the next loop starts clean */
	atomic_store(&last_bad, failed ? 1 : (vac ? 4 : 0));
	atomic_store(&bad, 0);
}

static int
loop1(void)
{
	struct ctx c;

	if (open_pair(&c, 1) != 0)
		return (2);
	atomic_store(&cur_handle, rm_alloc_client(c.ctl));
	run_threads(t_register, t_realloc, &c);
	report(1, "same-process free and re-allocation against registrations");
	close(c.ctl); close(c.uvm);
	return (atomic_load(&last_bad));
}

static int
loop2(void)
{
	struct ctx c;

	if (open_pair(&c, 1) != 0)
		return (2);
	atomic_store(&pub_fd, -1);
	run_threads(t_register_pub, t_open_close, &c);
	report(2, "registrations against a nvidiactl file closed while in use");
	close(c.ctl); close(c.uvm);
	return (atomic_load(&last_bad));
}

#include "uvm_owner_race_procs.h"

#define	STRANGER_FREES	3	/* the handles after the victim's newest one that the stranger frees each time: it assumes
				 * the RM hands client handles out in sequence; s_hits counts the frees that met a client, and
				 * a loop with no hit is vacuous */
#define	UID_STRANGER	60001	/* dedicated uids: the loop frees handles that may be someone else's if the rule is wrong */
#define	UID_VICTIM	60002
#define	RETRIES		200	/* a refusal that outlasts this many retries (a free is over in microseconds) is a lost record */

static void
stranger(struct shared *sh)
{
	struct ctx c;
	NvU32 h;
	int k, r;
	time_t end = time(NULL) + seconds + 5;	/* a backstop: the victim ends the loop, a dead parent must not leave this running */

	if (become(UID_STRANGER) != 0)
		_exit(2);
	c.ctl = open("/dev/nvidiactl", O_RDWR);
	if (c.ctl < 0)
		_exit(2);
	while (!atomic_load(&sh->v_done) && time(NULL) < end) {
		h = atomic_load(&sh->v_handle);
		if (h == 0) {
			sched_yield();
			continue;
		}
		for (k = 1; k <= STRANGER_FREES; k++) {
			r = rm_free_client(c.ctl, h + k);	/* the next handles: not recorded yet, or not clients */
			if (r == FREE_REFUSED)
				atomic_fetch_add(&sh->s_hits, 1);
			else if (r == FREE_DONE)
				atomic_fetch_add(&sh->s_freed, 1);	/* the stranger owns no client: any it freed is a violation */
		}
		atomic_fetch_add(&sh->s_frees, 1);
	}
	_exit(0);
}

static void
victim(struct shared *sh)
{
	struct ctx c;
	NvU32 h;
	int i, st = 0;
	time_t end = time(NULL) + seconds;

	if (become(UID_VICTIM) != 0 || open_pair(&c, 1) != 0)
		_exit(2);
	while (time(NULL) < end) {
		h = rm_alloc_client(c.ctl);
		if (h == 0)
			continue;
		atomic_store(&sh->v_handle, h);
		for (i = 0; i < RETRIES; i++) {
			st = register_channel(c.uvm, c.ctl, h);
			if (st != (int)NV_ERR_INSUFFICIENT_PERMISSIONS)
				break;
			if (i == 0)
				atomic_fetch_add(&sh->first_refused, 1);
			usleep(100);
		}
		if (st == (int)NV_ERR_INSUFFICIENT_PERMISSIONS)
			atomic_fetch_add(&sh->stuck, 1);	/* the owner never got its client back */
		atomic_fetch_add(&sh->v_clients, 1);
		if (rm_free_client(c.ctl, h) == FREE_REFUSED)
			atomic_fetch_add(&sh->v_free_refused, 1);	/* the owner could not free its own client */
	}
	atomic_store(&sh->v_done, 1);
	_exit(atomic_load(&sh->stuck) != 0 || atomic_load(&sh->v_free_refused) != 0 ? 1 : 0);
}

static int
loop5(void)
{
	struct shared *sh;
	pid_t ps, pv;
	int ss, sv;

	sh = spawn_two(stranger, victim, &ps, &pv);
	if (sh == NULL)
		return (2);
	waitpid(pv, &sv, 0);
	atomic_store(&sh->v_done, 1);
	waitpid(ps, &ss, 0);
	atomic_store(&iters_a, atomic_load(&sh->v_clients));
	atomic_store(&iters_b, atomic_load(&sh->s_hits));
	atomic_store(&refused, atomic_load(&sh->first_refused));
	if (atomic_load(&sh->s_freed) != 0 || atomic_load(&sh->v_free_refused) != 0) {
		atomic_store(&bad, 1);
		fprintf(diag(), "FAIL: the stranger freed %ld clients it does not own, the victim was refused %ld frees of its own\n",
		    (long)atomic_load(&sh->s_freed), (long)atomic_load(&sh->v_free_refused));
	}
	if (atomic_load(&sh->stuck) != 0) {
		atomic_store(&bad, 1);
		fprintf(diag(), "FAIL: %ld clients were refused on every one of %d retries: a stranger's free cost the owner its record\n",
		    (long)atomic_load(&sh->stuck), RETRIES);
	}
	if (!WIFEXITED(sv) || WEXITSTATUS(sv) != 0 || !WIFEXITED(ss) || WEXITSTATUS(ss) != 0) {
		atomic_store(&bad, 1);
		fprintf(diag(), "FAIL: loop 5: the victim or the stranger did not exit 0 (2: could not change uid or open the device)\n");
	}
	report(5, "a stranger frees the handles after the victim's newest client (iterations_a = victim clients, iterations_b = stranger frees that met a client, refused = first requests refused)");
	return (atomic_load(&last_bad));
}

static void
watchdog(int sig)
{
	(void)sig;
	fprintf(diag(), "FAIL: the run did not finish in time: a deadlock\n");
	fflush(diag());
	_exit(3);
}

/* the refusals of the options go to stderr: in -j mode stdout holds only JSON lines */
static int
parse_args(int argc, char **argv)
{
	int c, i;
	long long v;

	while ((c = getopt(argc, argv, "jt:g:")) != -1) {
		if (c == 'j')
			json = 1;
		else if (c == 't') {
			if (uvm_owner_parse_num(optarg, 1, 86400, &v) != 0) {
				fprintf(stderr, "not a usable -t: '%s' (whole seconds, 1 to 86400)\n", optarg);
				return (-1);
			}
			seconds = (int)v;
		} else if (c == 'g') {
			if (uvm_owner_parse_num(optarg, UVM_OWNER_GID_MIN, UVM_OWNER_GID_MAX, &access_gid) != 0) {
				fprintf(stderr, "not a usable gid: '%s' (a whole number from 1 to 4294967294: the root group is refused)\n", optarg);
				return (-1);
			}
		} else
			goto usage;
	}
	for (i = optind; i < argc; i++) {
		if (uvm_owner_parse_num(argv[i], 1, NLOOPS, &v) != 0) {
			fprintf(stderr, "unknown loop '%s' (1 to %d)\n", argv[i], NLOOPS);
			return (-1);
		}
		loop_mask |= 1u << (v - 1);	/* the number, as it was validated: nothing is parsed twice */
	}
	return (0);
usage:
	fprintf(stderr, "usage: uvm_owner_race [-j] [-t seconds] [-g gid (the group that owns the RM nodes)] [1|2|3|4|5 ...]\n");
	return (-1);
}

static int
run_loop(int which)
{
	switch (which) {
	case 1: return (loop1());
	case 2: return (loop2());
	case 3: return (loop3());
	case 4: return (loop4());
	case 5: return (loop5());
	default: return (2);	/* a loop number that parse_args let through but nobody runs: never a pass */
	}
}

static int
wanted_loop(int c)
{
	if (optind >= argc_saved)	/* no loop number named: all of them */
		return (1);
	return ((loop_mask & (1u << (c - 1))) != 0);
}

static int
wanted_loops(void)
{
	int c, n = 0;

	for (c = 1; c <= NLOOPS; c++)
		n += wanted_loop(c);
	return (n);
}

int
main(int argc, char **argv)
{
	int c, r, rc = 0, ran = 0;

	argc_saved = argc;
	if (parse_args(argc, argv) != 0)
		return (2);
	signal(SIGALRM, watchdog);
	alarm((unsigned)(seconds * wanted_loops() + 40));	/* every loop, including the process loops, is under a watchdog */
	for (c = 1; c <= NLOOPS; c++) {
		if (!wanted_loop(c))
			continue;
		r = run_loop(c);
		ran++;
		if (r != 0 && (r == 1 || rc == 0 || rc == 4))	/* a failed loop (1) outranks everything; vacuous (4) ranks last */
			rc = r;
	}
	return (ran == 0 ? 2 : rc);
}
