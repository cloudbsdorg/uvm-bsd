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

#include <sys/types.h>
#include <ctype.h>
#include <errno.h>
#include <stdlib.h>

/* the group of the test users must not be 0 (the root group, which owns /dev/mem and /dev/kmem), as uid 0 is refused */
#define	UVM_OWNER_GID_MIN	1LL
#define	UVM_OWNER_GID_MAX	0xFFFFFFFELL	/* 4294967294: the largest gid_t.  4294967295 is left out: it is what a gid of -1 reads as */
/* the same for a uid: not 0 (root), and not 4294967295, which is (uid_t)-1, "no change" to setuid, and as the fallback gid it would be the -1 gid */
#define	UVM_OWNER_UID_MIN	1LL
#define	UVM_OWNER_UID_MAX	0xFFFFFFFELL

/* returns 0 and stores the value, or -1 (nothing stored) when arg is not such a number */
static inline int
uvm_owner_parse_num(const char *arg, long long lo, long long hi, long long *out)
{
	char *end;
	long long v;

	if (!isdigit((unsigned char)*arg))
		return (-1);
	errno = 0;
	v = strtoll(arg, &end, 10);
	/* strtoll saturates at LLONG_MAX and says so in errno: the range check rejects the saturated value as well */
	if (*end != '\0' || errno == ERANGE || v < lo || v > hi)
		return (-1);
	*out = v;
	return (0);
}

/*
 * the group the dropped test users take: the one given with -g, or their own uid when there is none.  Never the
 * root group: -g refuses 0 and the uid of a test user is never 0 either (uid 0 is refused), so neither branch of
 * this rule can name group 0 (wheel), and the users never land in the group that owns /dev/mem and /dev/kmem.
 */
static inline gid_t
uvm_owner_take_gid(long long access_gid, unsigned uid)
{
	if (access_gid >= 0)
		return ((gid_t)access_gid);
	return ((gid_t)uid);
}

#endif
