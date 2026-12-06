/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * ioctl_table_test.c - the request table of sys/nvidia/ioctl/uvm_ioctl_rows.def: for every row the request number,
 * the size of its parameter structure, where rmStatus sits, whether it needs a VA space, its node, the shape and the
 * name of its handler.  The dump is compared with tests/data/ioctl_table.expected (written from the table that
 * preceded the data-driven one, adapter names mapped to the operations they called), so a request that changes
 * number, size, status offset, node or handler shows up as a difference, and so does a request added without the
 * expected file.  The checks below run on the same rows: no number twice, every status field inside its structure, a shape other than FN only with a VA space.
 *
 * Run alone it prints the dump and exits 0 when the checks hold; tests/run_unit_tests.sh diffs the dump.
 */

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "nvidia/ioctl/uvm_ioctl_table.h"

struct row {
	const char		*name;
	uint32_t		number;
	size_t			size;
	size_t			status_offset;
	enum uvm_req_vas	vas;
	enum uvm_req_node	node;
	enum uvm_req_shape	shape;
	const char		*target;
};

#define	UVM_IOCTL_ROW(num, type, req_node, req_vas, req_shape, target)				\
	{ #num, num, sizeof(type), UVM_RM_STATUS_OFFSET(type), UVM_REQ_VAS_##req_vas,		\
	    UVM_REQ_##req_node##_NODE, UVM_REQ_SHAPE_##req_shape, #target },
static const struct row rows[] = {
#include "nvidia/ioctl/uvm_ioctl_rows.def"
};
#undef	UVM_IOCTL_ROW

static const char *const vas_names[] = { "NONE", "NEEDS" };
static const char *const node_names[] = { "MAIN", "TOOLS" };
static const char *const shape_names[] = { "FN", "PARAMS", "RANGE", "UUID" };

int
main(void)
{
	size_t i, j;
	int fails = 0;

	for (i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		const struct row *r = &rows[i];

		printf("%s %#x %zu %zu %s %s %s %s\n", r->name, r->number, r->size, r->status_offset, vas_names[r->vas],
		    node_names[r->node], shape_names[r->shape], r->target);
		for (j = 0; j < i; j++)
			if (rows[j].number == r->number) {
				fprintf(stderr, "FAIL %s: the request number is in the table twice\n", r->name);
				fails++;
			}
		if (r->status_offset + sizeof(NV_STATUS) > r->size) {
			fprintf(stderr, "FAIL %s: size %zu, status at %zu\n", r->name, r->size, r->status_offset);
			fails++;
		}
		if (r->shape != UVM_REQ_SHAPE_FN && r->vas != UVM_REQ_VAS_NEEDS) {
			fprintf(stderr, "FAIL %s: a VA space operation without a VA space\n", r->name);
			fails++;
		}
	}
	return (fails != 0);
}
