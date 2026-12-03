/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * rm_node_test.c - the environment of the owned-client row of the ioctl suite (Track #2363).  The RM node
 * /dev/nvidiactl is mode 0660 and owned by one group, so a caller outside that group cannot open it.  That is
 * a fact about the caller, not a failure of the driver: the row is skipped and the reason is said.  The rules
 * live in tests/ioctl/uvm_rm_node.h, and this test runs them on fixtures:
 *
 *   1. the node opened: the row runs;
 *   2. the open was refused with a permission error: the row is skipped and the diagnosis names the group and
 *      the mode of the node (when they could be read), and says the caller must be a member of that group or
 *      root;
 *   3. the node is not there: the RM module is not loaded, which is not a fact about the group: the row fails
 *      (the suite exits non-zero) and the diagnosis names the RM module, not the group;
 *   4. any other error is not a fact about the group either: the row fails, so a broken node cannot pass for a
 *      host that is not set up.
 *
 * The diagnosis never names a group or a mode it could not read, and never blames the module when the real
 * cause is the caller's group.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "uvm_rm_node.h"

static int fails;

#define	CHECK(cond, ...) do {						\
	if (!(cond)) {							\
		fails++;						\
		printf("FAIL %s:%d: ", __FILE__, __LINE__);		\
		printf(__VA_ARGS__);					\
		printf("\n");						\
	}								\
} while (0)

/* the diagnosis holds this text */
static int
says(const char *text, const char *what)
{
	return (strstr(text, what) != NULL);
}

/* #lizard forgives -- the rows of the environment, one branch each */
int
main(void)
{
	struct uvm_rm_node node;
	char reason[512];

	/* ---- the node opened: the row runs ---- */
	CHECK(uvm_rm_node_verdict(0) == UVM_RM_NODE_RUN, "an open node runs the row");

	/* ---- the caller is not in the group: the row is skipped ---- */
	CHECK(uvm_rm_node_verdict(EACCES) == UVM_RM_NODE_SKIP, "a permission error skips the row");
	CHECK(uvm_rm_node_verdict(EPERM) == UVM_RM_NODE_SKIP, "a permission error skips the row");

	memset(&node, 0, sizeof(node));
	node.known = 1;
	node.group = 44;
	node.mode = 0660;
	uvm_rm_node_reason(reason, sizeof(reason), UVM_RM_NODE_SKIP, EACCES, &node, 1001);
	CHECK(says(reason, "group 44"), "the diagnosis names the group of the node: %s", reason);
	CHECK(says(reason, "0660"), "the diagnosis names the mode of the node: %s", reason);
	CHECK(says(reason, "uid 1001"), "the diagnosis names the caller: %s", reason);
	CHECK(says(reason, "getent group 44"), "the diagnosis says how to find the name of the group: %s", reason);
	CHECK(says(reason, "id -Gn"), "the diagnosis says how to see the groups of the caller: %s", reason);
	CHECK(!says(reason, "nvidia.ko"), "the diagnosis does not blame the module: %s", reason);
	CHECK(!says(reason, "is not loaded"), "the diagnosis does not blame the module: %s", reason);

	/* the root group is named as it is: it is the group that owns /dev/mem */
	node.group = 0;
	uvm_rm_node_reason(reason, sizeof(reason), UVM_RM_NODE_SKIP, EPERM, &node, 1001);
	CHECK(says(reason, "group 0"), "the diagnosis names the root group: %s", reason);
	CHECK(!says(reason, "nvidia.ko"), "the diagnosis does not blame the module: %s", reason);

	/* the group could not be read: the diagnosis says so and names no group */
	memset(&node, 0, sizeof(node));
	node.known = 0;
	uvm_rm_node_reason(reason, sizeof(reason), UVM_RM_NODE_SKIP, EACCES, &node, 1001);
	CHECK(says(reason, "could not be read"), "the diagnosis says the group could not be read: %s", reason);
	CHECK(says(reason, "ls -l /dev/nvidiactl"), "the diagnosis says how to see the group: %s", reason);
	CHECK(!says(reason, "that group"), "the diagnosis does not point at a group it never named: %s", reason);
	CHECK(!says(reason, "nvidia.ko"), "the diagnosis does not blame the module: %s", reason);
	CHECK(!says(reason, "group 0"), "the diagnosis names no group it did not read: %s", reason);

	/* ---- the node is not there: the RM module is not loaded; the row fails, and the module is named, not the group ---- */
	memset(&node, 0, sizeof(node));
	node.known = 1;
	node.group = 44;
	node.mode = 0660;
	CHECK(uvm_rm_node_verdict(ENOENT) == UVM_RM_NODE_FAIL, "a missing node fails the row: the suite needs nvidia.ko");
	uvm_rm_node_reason(reason, sizeof(reason), UVM_RM_NODE_FAIL, ENOENT, &node, 1001);
	CHECK(says(reason, "nvidia.ko"), "the diagnosis names the RM module: %s", reason);
	CHECK(says(reason, "not loaded"), "the diagnosis says the module is not loaded: %s", reason);
	CHECK(!says(reason, "owned by group"), "the diagnosis does not blame the group: %s", reason);
	CHECK(!says(reason, "uid 1001"), "the diagnosis does not blame the caller: %s", reason);
	CHECK(!says(reason, "permission denied"), "the diagnosis does not call it a permission error: %s", reason);
	/* ---- any other error fails the row ---- */
	CHECK(uvm_rm_node_verdict(EIO) == UVM_RM_NODE_FAIL, "another error fails the row");
	CHECK(uvm_rm_node_verdict(EMFILE) == UVM_RM_NODE_FAIL, "another error fails the row");
	uvm_rm_node_reason(reason, sizeof(reason), UVM_RM_NODE_FAIL, EIO, &node, 1001);
	CHECK(says(reason, strerror(EIO)), "the diagnosis gives the error: %s", reason);
	CHECK(!says(reason, "owned by group"), "a general failure does not blame the group: %s", reason);

	/* the count: a skipped row is not a failure, a failed row is, and each says its own word */
	{
		int f = 0, k = 0;
		const char *w;

		w = uvm_rm_node_count(UVM_RM_NODE_SKIP, &f, &k);
		CHECK(f == 0 && k == 1 && strcmp(w, "SKIP") == 0, "a skipped row counts as a skip only (%d, %d, %s)", f, k, w);
		w = uvm_rm_node_count(UVM_RM_NODE_FAIL, &f, &k);
		CHECK(f == 1 && k == 1 && strcmp(w, "FAIL") == 0, "a failed row counts as a failure only (%d, %d, %s)", f, k, w);
		/* the verdict of each open error, through the count: only a permission error is a skip */
		f = k = 0;
		(void)uvm_rm_node_count(uvm_rm_node_verdict(ENOENT), &f, &k);
		CHECK(f == 1 && k == 0, "a missing node counts as a failure, which makes the suite exit non-zero (%d, %d)", f, k);
		f = k = 0;
		(void)uvm_rm_node_count(uvm_rm_node_verdict(EACCES), &f, &k);
		CHECK(f == 0 && k == 1, "a permission error counts as a skip (%d, %d)", f, k);
	}

	/* the node that is read is the one the caller asked about: a node that is not there is not read */
	memset(&node, 0, sizeof(node));
	node.known = 1;
	CHECK(uvm_rm_node_stat("/dev/nvidiactl.no-such-node", &node) != 0 && !node.known,
	    "a node that is not there is not read");

	if (fails != 0)
		printf("rm_node_test: %d checks failed\n", fails);
	return (fails != 0);
}
