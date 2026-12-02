#!/bin/sh
# Copyright (c) 2026 REVYTECH, Inc.
# SPDX-License-Identifier: BSD-2-Clause
#
# bridge_doc_test.sh - the optional Linux bridge (nvidia-uvm-linux.ko) documents what it does in the two places
# that matter: its own source and its manual page.  Three contracts are checked, each with a plant that must
# turn the matching check red:
#   1. the Linuxulator interface belongs to the architecture the bridge is built for.  ONE table below holds
#      the (architecture, source macro, interface) rows and the shared dependency; the manual page's
#      associations and the source's conditional branches are both compared against that table, so the two
#      files cannot drift apart, and every other architecture is refused by the source with an #error.  That
#      refusal is checked by compiling the source, not by matching text.
#   2. the descriptor re-resolution window is documented.  The handler resolves the descriptor with fget(),
#      checks it and releases it; the kernel then resolves it again by number for the ioctl itself, so a
#      descriptor that another thread of the same process closes and reuses in between can receive the
#      translated request.  The source says so at the check, and the manual page says what a caller sees.
#      The close, the reuse and the same-process claims are required separately in each file, so a page that
#      denies them cannot pass on the strength of the other words.
#   3. the two files name the same interfaces.
#
# Run: sh tests/bridge_doc_test.sh

set -u
PATH=/sbin:/bin:/usr/sbin:/usr/bin:/usr/local/bin
LC_ALL=C
export PATH LC_ALL

TESTSDIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
REPO=$(CDPATH= cd -- "$TESTSDIR/.." && pwd)
WORK=${GB10_WORK:-$HOME/work/gb10}
mkdir -p "$WORK/tmp"
T=$(mktemp -d "$WORK/tmp/uvm-bridgedoc.XXXXXXXX") || exit 2
trap 'rm -rf "$T"' EXIT HUP INT QUIT TERM
rc=0
ok() { echo "ok   $*"; }
bad() {
	echo "FAIL $*"
	rc=1
}
show() {
	[ ! -f "$1" ] || sed -n '1,40p' "$1"
}

SRC=$REPO/sys/linux/uvm_linux.c
MAN=$REPO/man/nvidia-uvm-linux.4

# THE table: one row per supported architecture, with the macro the source tests and the interface the
# loader resolves the dependency against.  The shared dependency is the one every architecture names.
# Nothing below repeats a row of this table: the manual page and the source are compared against it.
TABLE='arm64 __aarch64__ linux64elf
amd64 __amd64__ linux64'
COMMON=linux_common
# the message the source refuses an unsupported architecture with
ARCH_ERROR='nvidia-uvm-linux.ko supports only arm64 (linux64elf) and amd64 (linux64)'
# the three claims the window documentation must carry, one phrase each, in each file
CLOSE_CLAIM='close that descriptor'
REUSE_CLAIM='number reused'
SAME_CLAIM='the same process'

# --- 1. the interfaces of the architectures

# man_names <file> <iface> <arch>: the page names <iface> and puts (<arch>) next to it.
man_names() {	# man_names <file> <iface> <arch>
	_f=$1
	_i=$2
	_a=$3
	awk -v iface="$_i" -v arch="$_a" '
	{
		line[NR] = $0
		if ($1 == ".Dv" && $2 == iface) dv[NR] = 1
	}
	END {
		found = 0
		for (i = 1; i <= NR; i++) {
			if (!dv[i]) continue
			for (j = i + 1; j <= i + 2 && j <= NR; j++) {
				if (match(line[j], /\(([A-Za-z0-9_]+)\)/)) {
					a = substr(line[j], RSTART + 1, RLENGTH - 2)
					if (a == arch) found = 1
					else printf "the page names %s next to (%s)\n", iface, a
				}
			}
		}
		exit (found ? 0 : 1)
	}' "$_f"
}

# man_arch_points_at <file> <iface> <arch>: every (arch) in the page belongs to <iface>, so a page that
# swaps the two architectures sends the reader to the wrong interface.
man_arch_points_at() {	# man_arch_points_at <file> <iface> <arch>
	_f=$1
	_i=$2
	_a=$3
	awk -v iface="$_i" -v arch="$_a" '
	{
		if (match($0, /\(([A-Za-z0-9_]+)\)/)) {
			a = substr($0, RSTART + 1, RLENGTH - 2)
			if (a == arch) {
				prev = ""
				for (j = NR - 1; j >= 1 && j >= NR - 2; j--)
					if (line[j] ~ /^\.Dv /) { prev = line[j]; break }
				if (prev != ".Dv " iface) {
					printf "(%s) follows %s\n", a, (prev == "" ? "no interface" : prev)
					bad = 1
				}
			}
		}
		line[NR] = $0
	}
	END { exit bad }' "$_f"
}

# man_has_dv <file> <iface>: the page names the interface at all.
man_has_dv() {	# man_has_dv <file> <iface>
	awk -v iface="$2" '$1 == ".Dv" && $2 == iface { found = 1 } END { exit !found }' "$1"
}

# src_branches <file>: the Linuxulator interfaces the source declares, with the macro of the branch that
# declares them (empty when the declaration does not depend on the architecture).
src_branches() {	# src_branches <file>
	awk '
	/^[[:space:]]*#[[:space:]]*if/ { depth++; cond[depth] = $0; next }
	/^[[:space:]]*#[[:space:]]*elif/ { cond[depth] = $0; next }
	/^[[:space:]]*#[[:space:]]*else/ { cond[depth] = "#else"; next }
	/^[[:space:]]*#[[:space:]]*endif/ { delete cond[depth]; depth--; next }
	/MODULE_DEPEND\(nvidia_uvm_linux,/ {
		l = $0
		sub(/^.*MODULE_DEPEND\(nvidia_uvm_linux,[[:space:]]*/, "", l)
		sub(/,.*$/, "", l)
		gsub(/[[:space:]]/, "", l)
		c = (depth > 0 ? cond[depth] : "")
		m = ""
		if (match(c, /__[A-Za-z0-9_]+__/)) m = substr(c, RSTART, RLENGTH)
		print l " " m
	}' "$1"
}

# src_matches_table <file>: the architecture-dependent interfaces the source declares are exactly the
# rows of the table, each in the branch of its own architecture.
src_matches_table() {	# src_matches_table <file>
	src_branches "$1" | awk '$2 != "" { print }' | sort > "$T/x-branches"
	printf '%s\n' "$TABLE" | awk '{ print $3 " " $2 }' | sort > "$T/x-table"
	cmp -s "$T/x-branches" "$T/x-table"
}

# the source must refuse every architecture that is not in the table: the #else of the selection must
# carry an #error and no dependency.
src_else_refuses() {	# src_else_refuses <file>
	awk '
	/^[[:space:]]*#[[:space:]]*if/ { inelse = 0; next }
	/^[[:space:]]*#[[:space:]]*elif/ { inelse = 0; next }
	/^[[:space:]]*#[[:space:]]*else/ { inelse = 1; err = 0; dep = 0; next }
	/^[[:space:]]*#[[:space:]]*endif/ {
		if (inelse) { print (err && !dep) ? "refused" : "open"; inelse = 0 }
		next
	}
	inelse {
		if ($0 ~ /#[[:space:]]*error/) err = 1
		if ($0 ~ /MODULE_DEPEND/) dep = 1
	}' "$1" | grep -qx refused
}

# the compile check: the source must build for the architectures of the table and refuse every other one.
# Every header the source includes is stubbed empty, so the only diagnostic left is the one under test.
stub_headers() {	# stub_headers <src> <dir>
	sed -n 's/^#include[[:space:]]*<\([^>]*\)>.*/\1/p; s/^#include[[:space:]]*"\([^"]*\)".*/\1/p' "$1" |
	while read -r _h; do
		[ -n "$_h" ] || continue
		mkdir -p "$2/$(dirname -- "$_h")" || return 1
		: > "$2/$_h" || return 1
	done
}

stub_headers "$SRC" "$T/stub"
if [ -d "$T/stub" ]; then
	# arm64 and amd64 build, and each of them names the interface of its own row
	while read -r _arch _macro _iface; do
		case $_arch in
		arm64) _flags="-U__amd64__ -D__aarch64__" ;;
		amd64) _flags="-U__aarch64__ -D__amd64__" ;;
		*) _flags="-U__aarch64__ -U__amd64__ -D__${_arch}" ;;
		esac
		# shellcheck disable=SC2086
		if cc -E -nostdinc -I"$T/stub" $_flags "$SRC" > "$T/$_arch.i" 2> "$T/$_arch.err"; then
			if grep -q "MODULE_DEPEND(nvidia_uvm_linux, $_iface," "$T/$_arch.i" &&
			    ! grep -q 'MODULE_DEPEND(nvidia_uvm_linux, linux,' "$T/$_arch.i"; then
				ok "the bridge source builds for $_arch and names the $_iface interface"
			else
				bad "the bridge source does not name the $_iface interface for $_arch"
				show "$T/$_arch.err"
			fi
		else
			bad "the bridge source does not build for $_arch"
			show "$T/$_arch.err"
		fi
	done <<EOF
$TABLE
EOF
	# every other architecture is refused with the message, not silently bound to another interface
	for other in powerpc64 i386; do
		if cc -E -nostdinc -I"$T/stub" -U__aarch64__ -U__amd64__ "-D__$other" "$SRC" \
		    > "$T/$other.i" 2> "$T/$other.err"; then
			bad "the bridge source builds for $other instead of refusing it"
		elif grep -qF "$ARCH_ERROR" "$T/$other.err"; then
			ok "the bridge source refuses $other with the unsupported-architecture error"
		else
			bad "the bridge source refuses $other without naming the supported architectures"
			show "$T/$other.err"
		fi
	done
else
	bad "could not build the stub header tree for the compile check"
fi

# the manual page and the source must agree with the table
src_branches "$SRC" > "$T/branches"
while read -r _arch _macro _iface; do
	if man_names "$MAN" "$_iface" "$_arch"; then
		ok "the manual page names the $_iface interface of $_arch"
	else
		bad "the manual page does not name the $_iface interface of $_arch"
		show "$MAN"
	fi
	if man_arch_points_at "$MAN" "$_iface" "$_arch"; then
		ok "the manual page does not send $_arch to another interface"
	else
		bad "the manual page sends $_arch to the wrong interface"
		show "$MAN"
	fi
	if grep -qx "$_iface $_macro" "$T/branches"; then
		ok "the bridge source names the $_iface interface for $_arch"
	else
		bad "the bridge source does not name the $_iface interface for $_arch"
		show "$T/branches"
	fi
done <<EOF
$TABLE
EOF
# no other architecture may be declared, and the shared dependency is declared once, unconditionally
if src_matches_table "$SRC"; then
	ok "the bridge source declares exactly the interfaces of the table"
else
	bad "the bridge source declares an interface that is not in the table"
	show "$T/branches"
fi
if grep -qx "$COMMON " "$T/branches"; then
	ok "the bridge source declares the shared $COMMON dependency"
else
	bad "the bridge source does not declare the shared $COMMON dependency"
	show "$T/branches"
fi
if man_has_dv "$MAN" "$COMMON"; then
	ok "the manual page names the shared $COMMON dependency"
else
	bad "the manual page does not name the shared $COMMON dependency"
	show "$MAN"
fi
if src_else_refuses "$SRC"; then
	ok "the bridge source refuses every architecture outside the table"
else
	bad "the bridge source does not refuse the architectures outside the table"
	show "$SRC"
fi

# --- 2. the descriptor re-resolution window
# The window is documented: the descriptor is resolved, checked, released and resolved again by number;
# the source says how long the window is and what a device answers; the page says what a caller sees.  The
# close, the reuse and the same-process claims are checked one by one, in each file: a page that denies the
# race while keeping the other words must not pass.
check_window() {	# check_window <file>
	grep -q 'again by number' "$1" && grep -q 'window' "$1" && grep -q 'ENOTTY' "$1" &&
	    grep -qF "$CLOSE_CLAIM" "$1" && grep -qF "$REUSE_CLAIM" "$1" && grep -qF "$SAME_CLAIM" "$1"
}

if check_window "$SRC"; then
	ok "the bridge source documents the descriptor re-resolution window"
else
	bad "the bridge source does not document the descriptor re-resolution window"
	show "$SRC"
fi
if check_window "$MAN"; then
	ok "the manual page documents the descriptor re-resolution window"
else
	bad "the manual page does not document the descriptor re-resolution window"
	show "$MAN"
fi

# --- 3. the two files name the same interfaces
while read -r _arch _macro _iface; do
	if grep -q "MODULE_DEPEND(nvidia_uvm_linux, $_iface, 1, 1, 1)" "$SRC" &&
	    man_has_dv "$MAN" "$_iface"; then
		ok "the source and the manual page both name the $_iface interface"
	else
		bad "the source and the manual page do not agree on the $_iface interface"
	fi
done <<EOF
$TABLE
EOF

# plants: each check must go red when the thing it checks is taken away
sed 's/again by number/again/' "$SRC" > "$T/plant-src.c"
if check_window "$T/plant-src.c"; then
	bad "the source window check stays green on a source without the window"
else
	ok "the source window check is red on a source without the window"
fi
sed "s/$CLOSE_CLAIM/relinquish that descriptor/" "$SRC" > "$T/plant-src-close.c"
if check_window "$T/plant-src-close.c"; then
	bad "the source window check stays green on a source that never closes the descriptor"
else
	ok "the source window check is red on a source that never closes the descriptor"
fi
sed "s/$REUSE_CLAIM/number taken/" "$MAN" > "$T/plant-man-reuse.4"
if check_window "$T/plant-man-reuse.4"; then
	bad "the manual window check stays green on a page that denies the reuse"
else
	ok "the manual window check is red on a page that denies the reuse"
fi
sed "s/$SAME_CLAIM/the process/g" "$MAN" > "$T/plant-man-same.4"
if check_window "$T/plant-man-same.4"; then
	bad "the manual window check stays green on a page that drops the same-process claim"
else
	ok "the manual window check is red on a page that drops the same-process claim"
fi
# the interfaces swapped: the page sends each architecture to the other one
sed -e 's/(arm64)/(ARCHX)/' -e 's/(amd64)/(arm64)/' -e 's/(ARCHX)/(amd64)/' \
    "$MAN" > "$T/plant-man-swap.4"
if man_names "$T/plant-man-swap.4" linux64elf arm64; then
	bad "the name check stays green on a page with the architectures swapped"
else
	ok "the name check is red on a page with the architectures swapped"
fi
# the interfaces swapped in the source
sed -e 's/linux64elf/linux64elfX/' -e 's/linux64,/linux64elf,/' -e 's/linux64elfX/linux64/' \
    "$SRC" > "$T/plant-src-swap.c"
if src_matches_table "$T/plant-src-swap.c"; then
	bad "the source branch check stays green with the interfaces swapped"
else
	ok "the source branch check is red with the interfaces swapped"
fi
# the shared dependency taken away, in the source and in the page
grep -v "MODULE_DEPEND(nvidia_uvm_linux, $COMMON," "$SRC" > "$T/plant-src-nocommon.c"
src_branches "$T/plant-src-nocommon.c" > "$T/plant-src-nocommon.branches"
if grep -qx "$COMMON " "$T/plant-src-nocommon.branches"; then
	bad "the source check stays green without the shared $COMMON dependency"
else
	ok "the source check is red without the shared $COMMON dependency"
fi
grep -v "^\.Dv $COMMON" "$MAN" > "$T/plant-man-nocommon.4"
if man_has_dv "$T/plant-man-nocommon.4" "$COMMON"; then
	bad "the manual check stays green without the shared $COMMON dependency"
else
	ok "the manual check is red without the shared $COMMON dependency"
fi

if [ "$rc" = 0 ]; then echo "ok   bridge_doc_test"; else echo "FAIL bridge_doc_test"; fi
exit $rc
