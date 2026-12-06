/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_owner_race_procs.h - the two-process helpers and loops 3 and 4 of the race loops
 * Included by uvm_owner_race.c only, after its system includes: the functions are static and used there.
 */

#ifndef UVM_OWNER_RACE_PROCS_H
#define	UVM_OWNER_RACE_PROCS_H

/* the group that owns the RM nodes (-g), which both users take; -1: each user's uid is its gid, as before */
static long long access_gid = -1;

static int
become(unsigned uid)
{
	/* the group the users take: the one given with -g, or their own uid; never the root group */
	gid_t gid = uvm_owner_take_gid(access_gid, uid);

	/* the order matters: the groups and the gid go while the process is still root, then the uid */
	if (setgroups(0, NULL) != 0 || setgid(gid) != 0 || setuid(uid) != 0) {
		fprintf(stderr, "cannot become uid %u (gid %lu): %s\n", uid, (unsigned long)gid, strerror(errno));
		return (-1);
	}
	return (0);
}

struct shared {
	atomic_uint a_handle;	/* user A's latest client handle */
	atomic_long violations;	/* a foreign handle that was not refused */
	atomic_long foreign;	/* foreign-handle registrations made */
	atomic_long allocs;	/* B's client allocations */
	atomic_uint v_handle;	/* loop 5: the victim's newest client handle */
	atomic_long stuck;	/* loop 5: clients refused on every retry */
	atomic_long first_refused;	/* loop 5: clients refused on the first request (the free in flight) */
	atomic_long v_clients;	/* loop 5: clients the victim allocated and used */
	atomic_long s_frees;	/* loop 5: the stranger's rounds */
	atomic_long s_freed;	/* loop 5: clients the stranger freed (a violation) */
	atomic_long v_free_refused;	/* loop 5: the victim's own free of its client refused (a violation) */
	atomic_long s_hits;	/* loop 5: the stranger's frees that met a client (and were refused) */
	atomic_int v_done;	/* loop 5: the victim finished */
};

static void
user_a(struct shared *sh)
{
	struct ctx c;
	NvU32 h;
	time_t end = time(NULL) + seconds;

	if (become(65534) != 0 || open_pair(&c, 0) != 0)
		_exit(2);
	while (time(NULL) < end) {
		h = rm_alloc_client(c.ctl);
		if (h != 0) {
			atomic_store(&sh->a_handle, h);
			rm_free_client(c.ctl, h);
		}
	}
	_exit(0);
}

static void
user_b(struct shared *sh)
{
	struct ctx c;
	NvU32 h, a;
	int st;
	time_t end = time(NULL) + seconds;

	if (become(65533) != 0 || open_pair(&c, 1) != 0)
		_exit(2);
	while (time(NULL) < end) {
		h = rm_alloc_client(c.ctl);
		if (h != 0) {
			atomic_fetch_add(&sh->allocs, 1);
			register_channel(c.uvm, c.ctl, h);		/* its own handle */
			a = atomic_load(&sh->a_handle);
			if (a != 0 && a != h) {			/* A's handle, on B's own file: always refused */
				st = register_channel(c.uvm, c.ctl, a);
				atomic_fetch_add(&sh->foreign, 1);
				if (st != (int)NV_ERR_INSUFFICIENT_PERMISSIONS)
					atomic_fetch_add(&sh->violations, 1);
			}
			rm_free_client(c.ctl, h);
		}
	}
	_exit(atomic_load(&sh->violations) != 0 ? 1 : 0);
}

/* shared counters and two child processes, each running f(shared); NULL when either could not start */
static struct shared *
spawn_two(void (*f1)(struct shared *), void (*f2)(struct shared *), pid_t *p1, pid_t *p2)
{
	struct shared *sh;

	sh = mmap(NULL, sizeof(*sh), PROT_READ | PROT_WRITE, MAP_ANON | MAP_SHARED, -1, 0);
	if (sh == MAP_FAILED)
		return (NULL);
	memset(sh, 0, sizeof(*sh));
	*p1 = fork();
	if (*p1 == 0)
		f1(sh);
	if (*p1 < 0) {
		munmap(sh, sizeof(*sh));
		return (NULL);
	}
	*p2 = fork();
	if (*p2 == 0)
		f2(sh);
	if (*p2 < 0) {		/* never leave the first child running */
		kill(*p1, SIGKILL);
		waitpid(*p1, NULL, 0);
		munmap(sh, sizeof(*sh));
		return (NULL);
	}
	return (sh);
}

static int
loop3(void)
{
	struct shared *sh;
	pid_t pa, pb;
	int sa, sb;

	sh = spawn_two(user_a, user_b, &pa, &pb);
	if (sh == NULL)
		return (2);
	waitpid(pa, &sa, 0);
	waitpid(pb, &sb, 0);
	atomic_store(&iters_a, atomic_load(&sh->foreign));
	atomic_store(&iters_b, atomic_load(&sh->allocs));
	if (atomic_load(&sh->violations) != 0) {
		atomic_store(&bad, 1);
		fprintf(diag(), "FAIL: %ld foreign-handle requests were not refused\n", (long)atomic_load(&sh->violations));
	}
	if (!WIFEXITED(sa) || WEXITSTATUS(sa) != 0 || !WIFEXITED(sb) || WEXITSTATUS(sb) != 0) {
		atomic_store(&bad, 1);
		fprintf(diag(), "FAIL: loop 3: a user process did not exit 0 (2: could not change uid or open the device)\n");
	}
	report(3, "two users allocating, freeing and registering (iterations_a = foreign-handle requests, iterations_b = allocations)");
	return (atomic_load(&last_bad));
}

static int
loop4(void)
{
	pid_t pid;
	struct ctx c;
	NvU32 h;
	int s;

	pid = fork();
	if (pid < 0)
		return (2);
	if (pid == 0) {		/* another process: root client allocation and free */
		time_t end = time(NULL) + seconds;

		if (open_pair(&c, 0) != 0)
			_exit(2);
		while (time(NULL) < end) {
			h = rm_alloc_client(c.ctl);
			if (h != 0)
				rm_free_client(c.ctl, h);
		}
		_exit(0);
	}
	if (open_pair(&c, 0) != 0)
		return (2);
	atomic_store(&cur_handle, rm_alloc_client(c.ctl));
	atomic_store(&pub_fd, -1);
	run_threads(t_map_close, t_closer, &c);
	if (atomic_load(&pub_fd) >= 0)
		close(atomic_exchange(&pub_fd, -1));	/* the descriptor still published when the loop stopped */
	waitpid(pid, &s, 0);
	if (!WIFEXITED(s) || WEXITSTATUS(s) != 0) {
		atomic_store(&bad, 1);
		fprintf(diag(), "FAIL: loop 4: the allocator process did not exit 0 (2: could not open the device)\n");
	}
	report(4, "MAP_MEMORY naming a file that is closed meanwhile, against client allocation and free");
	return (atomic_load(&last_bad));
}

#endif /* UVM_OWNER_RACE_PROCS_H */
