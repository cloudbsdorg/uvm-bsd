#!/bin/sh
# Copyright (c) 2026 REVYTECH, Inc.
# SPDX-License-Identifier: BSD-2-Clause
#
# ko_native_test.sh - nvidia-uvm.ko needs no Linux layer (Track #2363).  The same three checks the native-tools
# test-boot kit runs on a module before it loads it (nvidia-gb10-freebsd tests/native-tools-testboot, rows ko-native-*):
#   1. the module declares no dependency on the Linuxulator or LinuxKPI (kldxref -d -v);
#   2. it has no undefined linux_, lkpi_ or linuxkpi_ symbol (nm -u);
#   3. it imports no symbol that the linuxkpi*.ko and lindebugfs.ko beside the running kernel define.
# Negative controls: the same checks run on the optional bridge nvidia-uvm-linux.ko must FAIL (they would pass a
# checker that sees nothing), the native module must not register a Linux ioctl handler or name the Linuxulator in
# MODULE_DEPEND, and the bridge must register one and depend on nvidia_uvm.
#
# Needs a built tree (make build); without the .ko files it reports "skip" and exits 0 only when asked with
# KO_NATIVE_SKIP_OK=1 (a build host that cannot link), else it exits 1.  Run: sh tests/ko_native_test.sh [SYSDIR]
set -u
PATH=/sbin:/bin:/usr/sbin:/usr/bin
export PATH LC_ALL=C
REPO=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
NATIVE=$REPO/sys/nvidia-uvm.ko
BRIDGE=$REPO/sys/linux/nvidia-uvm-linux.ko
KDIR=${KO_NATIVE_KERNEL_DIR:-/boot/kernel}
WORK=${GB10_WORK:-$HOME/work/gb10}
mkdir -p "$WORK/tmp"
T=$(mktemp -d "$WORK/tmp/uvm-konative.XXXXXXXX") || exit 2
trap 'rm -rf "$T"' EXIT HUP INT QUIT TERM
rc=0
ok() { echo "ok   $*"; }
bad() { echo "FAIL $*"; rc=1; }

for f in "$NATIVE" "$BRIDGE"; do
	if [ ! -f "$f" ]; then
		echo "skip $f is not built (make build first)"
		[ "${KO_NATIVE_SKIP_OK:-0}" = 1 ] && exit 0
		exit 1
	fi
done

# layer_name <module name>: the names of the Linux layer (env-before of the kit)
layer_name() {
	case $1 in linux | linux64 | linux64elf | linux_common | linux32 | linux_aarch64 | linuxkpi* | lindebugfs | linprocfs | linsysfs) return 0 ;; esac
	return 1
}

# deps <ko>: the modules a file declares a dependency on, one per line; "" for none; exit 2 when kldxref did not read it
deps() {
	_d=$T/kodep; rm -rf "$_d"; mkdir -p "$_d" && cp "$1" "$_d/" || return 2
	kldxref -d -v "$_d" > "$T/kx.out" 2>&1 || return 2
	grep -q '^[[:space:]]*module ' "$T/kx.out" || return 2	# positive control: it read the file
	sed -n 's/^[[:space:]]*depends on \([^.[:space:]]*\)\..*/\1/p' "$T/kx.out" | sort -u
}

# linux_deps <ko>: the declared dependencies that belong to the Linux layer
linux_deps() {
	_all=$(deps "$1") || { echo "ERROR"; return 2; }
	for _x in $_all; do layer_name "$_x" && echo "$_x"; done
	return 0
}

# linux_undef <ko>: undefined symbols named for the Linux layer
linux_undef() {
	nm -u "$1" 2> /dev/null | awk '{ print $NF }' | grep -E '^(linux_|lkpi_|linuxkpi_)' | sort -u
}

# kpi_imports <ko>: undefined symbols that a LinuxKPI module beside the kernel defines
kpi_imports() {
	_defs=$T/defs; : > "$_defs"
	for _m in "$KDIR"/linuxkpi*.ko "$KDIR"/lindebugfs.ko; do
		[ -f "$_m" ] && nm -g --defined-only "$_m" 2> /dev/null | awk '{ print $NF }' >> "$_defs"
	done
	[ -s "$_defs" ] || { echo "NOKPI"; return 2; }
	{ sort -u "$_defs"; nm -u "$1" 2> /dev/null | awk '{ print $NF }' | sort -u; } | sort | uniq -d | grep -Ev '^__(start|stop)_set_'
	return 0
}

# --- the native module
d=$(linux_deps "$NATIVE"); s=$?
if [ "$s" = 2 ]; then bad "kldxref could not read $NATIVE"
elif [ -n "$d" ]; then bad "nvidia-uvm.ko declares a Linux-layer dependency: $d"
else ok "nvidia-uvm.ko declares no Linux-layer MODULE_DEPEND ($(deps "$NATIVE" | tr '\n' ' '))"; fi
u=$(linux_undef "$NATIVE")
[ -z "$u" ] && ok "nvidia-uvm.ko has no undefined linux_, lkpi_ or linuxkpi_ symbol" || bad "nvidia-uvm.ko has undefined Linux symbols: $u"
k=$(kpi_imports "$NATIVE"); s=$?
if [ "$s" = 2 ]; then echo "skip no linuxkpi*.ko in $KDIR: the LinuxKPI import comparison did not run"
elif [ -n "$k" ]; then bad "nvidia-uvm.ko imports symbols LinuxKPI defines: $k"
else ok "nvidia-uvm.ko imports nothing LinuxKPI defines"; fi
nm -g --defined-only "$NATIVE" | awk '{ print $NF }' | grep -qx uvm_cdev_is_ours && ok "nvidia-uvm.ko exports uvm_cdev_is_ours for a provider" || bad "nvidia-uvm.ko does not export uvm_cdev_is_ours"
# the native module registers no Linux ioctl handler (negative: nothing of it in the symbol table or the source)
if nm "$NATIVE" | awk '{ print $NF }' | grep -Eq 'linux_ioctl|uvm_linux'; then bad "nvidia-uvm.ko still carries the Linux ioctl bridge"; else ok "nvidia-uvm.ko carries no Linux ioctl bridge symbol"; fi
if grep -Eq 'linux_ioctl_register_handler|compat/linux|MODULE_DEPEND\(nvidia_uvm, linux' "$REPO"/sys/*.c "$REPO"/sys/*.h; then bad "a native source names the Linuxulator"; else ok "no native source names the Linuxulator"; fi

# --- negative controls: the same checks must fail on the bridge
d=$(linux_deps "$BRIDGE")
case $d in *linux_common*) ok "control: the bridge declares linux_common, so the dependency check can fail" ;; *) bad "control: the dependency check did not see the bridge's Linux dependency ($d)" ;; esac
u=$(linux_undef "$BRIDGE")
case $u in *linux_ioctl_register_handler*) ok "control: the bridge imports linux_ioctl_register_handler, so the undefined-symbol check can fail" ;; *) bad "control: the undefined-symbol check did not see the bridge's import ($u)" ;; esac
case $(deps "$BRIDGE" | tr '\n' ' ') in *nvidia_uvm*) ok "the bridge depends on nvidia_uvm: it cannot outlive the native module" ;; *) bad "the bridge does not depend on nvidia_uvm" ;; esac
nm -u "$BRIDGE" | awk '{ print $NF }' | grep -qx uvm_cdev_is_ours && ok "the bridge imports uvm_cdev_is_ours from the native module" || bad "the bridge does not use uvm_cdev_is_ours"
grep -q 'linux_ioctl_register_handler(&uvm_linux_handler)' "$REPO/sys/linux/uvm_linux.c" && ok "the bridge registers the handler" || bad "the bridge registers no handler"

# the request range has one definition, used by the check and by the handler; the header is self-contained
[ "$(grep -v '^[[:space:]]*\*' "$REPO/sys/linux/uvm_linux.c" | grep -c '\b2047\b')" = 1 ] && grep -q '\.high = UVM_LINUX_IOCTL_HIGH' "$REPO/sys/linux/uvm_linux.c" && ok "the bridge's request range is defined once" || bad "the bridge's request range is not defined once"
printf '#include "uvm_compat.h"\n' > "$T/hdr.c"
cc -fsyntax-only -nostdinc -D_KERNEL -I"$REPO/sys" -I"${SYSDIR:-/usr/src/sys}" "$T/hdr.c" 2> "$T/hdr.err" && ok "uvm_compat.h is self-contained" || bad "uvm_compat.h is not self-contained"

[ $rc -eq 0 ] && echo "ok   ko_native_test"
exit $rc
