#!/bin/sh
# Copyright (c) 2026 REVYTECH, Inc.
# SPDX-License-Identifier: BSD-2-Clause
#
# rm_group.sh - the group of the RM nodes, for the callers of the probe and the race loops (Track #2363).
# The nodes are mode 0660 and owned by one group, and the driver lets a credential attach only when it is in
# that group, so the dropped test users take it.  One rule, in one place, so that the boot script and the
# stress script cannot drift apart.
#
# rm_group_ok <gid>: 0 when the dropped test users may take that group, 1 when they may not.  The group must be
# a whole decimal number from 1 to 4294967294, compared as a number (so 00 and 000 are the root group too).
# The root group (0, wheel) is refused: it owns /dev/mem and /dev/kmem, and the test users must never land in
# it.  4294967295 is left out, as in the probe: it is what a gid of -1 reads as.
#
# rm_node_group <node>: prints the group of the node when the users may take it, and nothing when they may
# not; it asks rm_group_ok, and has no copy of the rule.  The reason goes to stderr and names the cause, so the
# caller says what it found and does not guess: a node that cannot be read points at nvidia.ko, and only a
# group that may not be taken points at devfs rules.
#
# This file is sourced, not run.

rm_group_ok() {
	case "$1" in
	''|*[!0-9]*) return 1 ;;
	esac
	if [ "$1" -ge 1 ] 2>/dev/null && [ "$1" -le 4294967294 ] 2>/dev/null; then
		return 0
	fi
	return 1
}

rm_node_group() {
	_rg_gid=$(stat -f %g "$1" 2>/dev/null) || {
		echo "cannot read $1: is the RM module (nvidia.ko) loaded?" >&2
		return 1
	}
	if ! rm_group_ok "$_rg_gid"; then
		echo "the group of $1 is '$_rg_gid', which the test users must not take (the root group, or not a usable number): give the RM nodes their own group, for example with devfs rules" >&2
		return 1
	fi
	printf '%s\n' "$_rg_gid"
}
