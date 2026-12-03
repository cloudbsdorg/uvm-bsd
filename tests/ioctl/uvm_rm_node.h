/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_rm_node.h - the RM node /dev/nvidiactl: mode 0660, owned by one group.  A caller outside that group
 * cannot open it.  That is a fact about the caller, not a failure of the driver: the ioctl suite says so and
 * skips the row that needs the node, instead of failing as if the driver were broken.  A node that is not there
 * is not a fact about the caller: the suite runs with nvidia.ko loaded, so the row fails.  The rules are here, and
 * not in the suite, so that a test can run them on fixtures (tests/unit/rm_node_test.c).
 */
#ifndef UVM_RM_NODE_H
#define UVM_RM_NODE_H

#include <sys/types.h>
#include <sys/stat.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* what the owned-client row of the ioctl suite may do */
#define	UVM_RM_NODE_RUN		0	/* the node opened: the row runs */
#define	UVM_RM_NODE_SKIP	1	/* this caller may not open the node: the row is skipped */
#define	UVM_RM_NODE_FAIL	2	/* the node is not there, or something else went wrong: the row fails */

/* what the node is: its group and its mode, when the node could be read */
struct uvm_rm_node {
	int	known;		/* 1 when the node was read */
	gid_t	group;
	mode_t	mode;
};

/* uvm_rm_node_stat <path> <node>: reads the group and the mode of the node; 0 when it could be read */
static inline int
uvm_rm_node_stat(const char *path, struct uvm_rm_node *node)
{
	struct stat st;

	memset(node, 0, sizeof(*node));
	if (stat(path, &st) != 0)
		return (-1);
	node->known = 1;
	node->group = st.st_gid;
	node->mode = st.st_mode;
	return (0);
}

/*
 * uvm_rm_node_verdict <open errno>: what the owned-client row may do.  Only a permission error is a fact about
 * the caller's group: the row is skipped.  A missing node means the RM module is not loaded, which breaks the
 * suite's setup, and any other error is not a fact about the group either: the row fails, so a broken node
 * cannot pass for a host that is not set up, and a run without nvidia.ko cannot exit 0.
 */
static inline int
uvm_rm_node_verdict(int err)
{
	if (err == 0)
		return (UVM_RM_NODE_RUN);
	if (err == EACCES || err == EPERM)
		return (UVM_RM_NODE_SKIP);
	return (UVM_RM_NODE_FAIL);
}

/*
 * uvm_rm_node_count <verdict> <fails> <skips>: counts a row that did not run, and returns the word its line
 * starts with: a FAIL counts as a failure (and the suite exits non-zero), a SKIP only as a skip.  It is here, and
 * not in the suite, so that a test can run it.
 */
static inline const char *
uvm_rm_node_count(int verdict, int *fails, int *skips)
{
	if (verdict == UVM_RM_NODE_FAIL) {
		(*fails)++;
		return ("FAIL");
	}
	(*skips)++;
	return ("SKIP");
}

/*
 * uvm_rm_node_reason <buffer> <length> <verdict> <open errno> <node> <uid>: the diagnosis of a row that did not run
 * (the verdict is SKIP or FAIL), one line.  It never
 * blames the module when the real cause is the caller's group, and it never names a group or a mode it could
 * not read.
 */
static inline void
uvm_rm_node_reason(char *buf, size_t len, int verdict, int err, const struct uvm_rm_node *node, uid_t uid)
{
	if (err == ENOENT) {
		snprintf(buf, len, "/dev/nvidiactl is not there: the RM module (nvidia.ko) is not loaded, and "
		    "this suite needs it");
		return;
	}
	if (verdict == UVM_RM_NODE_FAIL) {
		snprintf(buf, len, "cannot open /dev/nvidiactl: %s: the owned-client row cannot run",
		    strerror(err));
		return;
	}
	if (!node->known) {
		snprintf(buf, len, "this user (uid %u) may not open /dev/nvidiactl (permission denied) and its "
		    "group and mode could not be read, so the owned-client row cannot run: see its group with "
		    "ls -l /dev/nvidiactl, then run this suite as a member of it, or as root", (unsigned)uid);
		return;
	}
	snprintf(buf, len, "/dev/nvidiactl is mode %04o and owned by group %u, and this user (uid %u) may not "
	    "open it (permission denied), so the owned-client row cannot run: run this suite as a member of that "
	    "group, or as root, to run it (the name of the group: getent group %u; the groups of this user: id -Gn)",
	    (unsigned)(node->mode & 07777), (unsigned)node->group, (unsigned)uid, (unsigned)node->group);
}

#endif
