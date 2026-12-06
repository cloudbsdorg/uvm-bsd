#!/bin/sh
# Copyright (c) 2026 REVYTECH, Inc.
# SPDX-License-Identifier: BSD-2-Clause
#
# amd64_cross_check.sh - compile every module source for amd64 with the
# kernel's own flags (cc -target x86_64-unknown-freebsd16.0, -Werror) on
# an arm64 host, against the same SYSDIR the arm64 build uses.  A build
# that only ever ran on one architecture hides sign, size and header
# differences; this is the amd64 half of "target amd64 and arm64".
#
# It is a compile check (no link): the kernel's amd64 objects are not on
# this host.  Run: sh tests/amd64_cross_check.sh [SYSDIR]

set -eu
PATH=/sbin:/bin:/usr/sbin:/usr/bin:/usr/local/bin
export PATH LC_ALL=C

TESTSDIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
REPO=$(CDPATH= cd -- "$TESTSDIR/.." && pwd)
SYSDIR=${1:-${SYSDIR:-/usr/src/sys}}
WORK=${GB10_WORK:-$HOME/work/gb10}
mkdir -p "$WORK/tmp"
T=$(mktemp -d "$WORK/tmp/uvm-amd64.XXXXXXXX")
trap 'rm -rf "$T"' EXIT HUP INT QUIT TERM

# the include layout bsd.kmod.mk gives a module: machine -> <arch>/include, x86 -> x86/include
ln -s "$SYSDIR/amd64/include" "$T/machine"
ln -s "$SYSDIR/x86/include" "$T/x86"
for h in opt_global.h opt_acpi.h; do : > "$T/$h"; done
# the interface headers a module build generates (bsd.kmod.mk does the same)
(cd "$T" && awk -f "$SYSDIR/tools/makeobjops.awk" "$SYSDIR/kern/bus_if.m" -h \
    && awk -f "$SYSDIR/tools/makeobjops.awk" "$SYSDIR/kern/device_if.m" -h \
    && awk -f "$SYSDIR/tools/vnode_if.awk" "$SYSDIR/kern/vnode_if.src" -h \
    && awk -f "$SYSDIR/tools/vnode_if.awk" "$SYSDIR/kern/vnode_if.src" -q \
    && awk -f "$SYSDIR/tools/vnode_if.awk" "$SYSDIR/kern/vnode_if.src" -p)

CFLAGS="-target x86_64-unknown-freebsd16.0 -O2 -pipe -fno-strict-aliasing -Werror -D_KERNEL \
-DKLD_MODULE -nostdinc -I$T -I$REPO/sys -I$SYSDIR -I$SYSDIR/contrib/ck/include -include $T/opt_global.h \
-fno-common -ffreestanding -fwrapv -fstack-protector -mcmodel=kernel -mno-red-zone -mno-mmx -mno-sse \
-msoft-float -fno-asynchronous-unwind-tables -fno-omit-frame-pointer -mno-omit-leaf-frame-pointer \
-MD -MF /dev/null -std=gnu17 -Wall -Wextra -Wno-unused-parameter -Wmissing-prototypes -Wstrict-prototypes \
-Wpointer-arith -Wcast-qual -Wundef -Wno-pointer-sign -D__printf__=__freebsd_kprintf__ -Wmissing-include-dirs \
-Wno-unknown-pragmas -Wswitch -Wno-error=tautological-compare -Wno-error=empty-body \
-Wno-error=parentheses-equality -Wno-error=unused-function -Wno-error=pointer-sign \
-Wno-error=shift-negative-value -Wno-address-of-packed-member -Wno-format-zero-length"

rc=0
# every module source of the tree, in whatever directory its domain put it
for src in $(find "$REPO/sys" -name '*.c' | sort); do
	# shellcheck disable=SC2086
	if cc $CFLAGS -fsyntax-only "$src" 2> "$T/err"; then
		echo "ok   amd64: $(basename "$src")"
	else
		echo "FAIL amd64: $(basename "$src")"
		head -n 20 "$T/err"
		rc=1
	fi
done

# The bridge's Linuxulator dependency is per architecture and the loader resolves it against the
# MODULE_VERSION of the module it names: amd64's 64-bit Linuxulator is linux64, while linux is the
# 32-bit one.  A syntax-only check cannot see the name, so the amd64 object is built and read.
if cc $CFLAGS -c -o "$T/uvm_linux.o" "$REPO/sys/linux/uvm_linux.c" 2> "$T/bridge.err"; then
	dep_syms=$(nm "$T/uvm_linux.o" 2>/dev/null | awk '{ print $NF }' |
	    sed -n 's/^__set_modmetadata_set_sym__mod_metadata_nvidia_uvm_linux_depend_on_//p' | sort -u)
	if printf '%s\n' "$dep_syms" | grep -qx 'linux64'; then
		echo "ok   amd64: the bridge object depends on the linux64 interface"
	else
		echo "FAIL amd64: the bridge object does not depend on linux64 (it declares: $(echo $dep_syms | tr '\n' ' '))"
		rc=1
	fi
	if printf '%s\n' "$dep_syms" | grep -qx 'linux'; then
		echo "FAIL amd64: the bridge object depends on linux, the 32-bit Linuxulator"
		rc=1
	else
		echo "ok   amd64: the bridge object does not depend on the 32-bit Linuxulator"
	fi
else
	echo "FAIL amd64: the bridge object does not compile"
	head -n 20 "$T/bridge.err"
	rc=1
fi
exit $rc
