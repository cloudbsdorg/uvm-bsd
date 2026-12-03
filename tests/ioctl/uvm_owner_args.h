/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_owner_args.h - the one rule for a numeric option of uvm_owner_probe and uvm_owner_race (Track #2363): a whole
 * decimal number, digits only (no space, sign, hex or trailing text), inside [lo, hi].  -g and -t use it, so the two
 * programs refuse the same inputs.
 */
#ifndef UVM_OWNER_ARGS_H
#define UVM_OWNER_ARGS_H

#include <ctype.h>
#include <errno.h>
#include <stdlib.h>

/* the group of the test users must not be 0 (the root group, which owns /dev/mem and /dev/kmem), as uid 0 is refused */
#define	UVM_OWNER_GID_MIN	1LL
#define	UVM_OWNER_GID_MAX	0xFFFFFFFELL	/* the largest gid_t that is not the (gid_t)-1 "no change" value */

/* returns 0 and stores the value, or -1 (nothing stored) when arg is not such a number */
static int
uvm_owner_parse_num(const char *arg, long long lo, long long hi, long long *out)
{
	char *end;
	long long v;

	if (!isdigit((unsigned char)*arg))
		return (-1);
	errno = 0;
	v = strtoll(arg, &end, 10);
	if (*end != '\0' || errno == ERANGE || v < lo || v > hi)
		return (-1);
	*out = v;
	return (0);
}

#endif
