/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_owner_probe_rows.h - the GPU node choice, the result rows and the attack of the ownership probe
 * Included by uvm_owner_probe.c only, after its system includes: the functions are static and used there.
 */

#ifndef UVM_OWNER_PROBE_ROWS_H
#define	UVM_OWNER_PROBE_ROWS_H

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

#endif /* UVM_OWNER_PROBE_ROWS_H */
