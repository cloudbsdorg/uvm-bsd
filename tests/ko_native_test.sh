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
# The bridge's own Linuxulator dependency is checked too: it must be the interface of the architecture it was
# built for (arm64: linux64elf, amd64: linux64), never the 32-bit one, because the loader resolves a dependency
# against the MODULE_VERSION of the module it names.
#
# Needs a built tree (make build); without the .ko files it reports "skip" and exits 0 only when asked with
# KO_NATIVE_SKIP_OK=1 (a build host that cannot link), else it exits 1.  The native module is required; the
# bridge is optional (it is an optional module), so only its own checks are skipped when it is not built.
# Run: sh tests/ko_native_test.sh [SYSDIR]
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

if [ ! -f "$NATIVE" ]; then
	echo "skip $NATIVE is not built (make build first)"
	[ "${KO_NATIVE_SKIP_OK:-0}" = 1 ] && exit 0
	exit 1
fi
# the bridge is optional: the checks that need it are a skip, the checks of the native module are not
BRIDGE_BUILT=1
if [ ! -f "$BRIDGE" ]; then
	echo "skip $BRIDGE is not built (the bridge is optional; make build builds it)"
	BRIDGE_BUILT=0
fi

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

# kpi_symbols <outfile> <module...>: the symbols the given modules define
kpi_symbols() {
	_out=$1
	shift
	: > "$_out"
	for _m in "$@"; do
		[ -f "$_m" ] && nm -g --defined-only "$_m" 2> /dev/null | awk '{ print $NF }' >> "$_out"
	done
}

# kpi_defs: the symbol set the import comparison runs against, named in $kpi_set.  The LinuxKPI modules
# beside the running kernel are the set that matters; where they are not installed, every kernel module
# defines a superset of their symbols, so the comparison still runs and is stronger.  The modules the
# native module declares a dependency on are left out: the symbols it imports from them are the ones it
# must import.
kpi_defs() {
	kpi_set=
	kpi_symbols "$T/defs" "$KDIR"/linuxkpi*.ko "$KDIR"/lindebugfs.ko
	if [ -s "$T/defs" ]; then
		kpi_set="the LinuxKPI modules of $KDIR"
		return 0
	fi
	_dep=" $(deps "$NATIVE" | tr '\n' ' ') "
	: > "$T/defs"
	for _m in "$KDIR"/*.ko; do
		[ -f "$_m" ] || continue
		_n=$(basename "$_m" .ko)
		case "$_dep" in
		*" $_n "*) continue ;;
		esac
		nm -g --defined-only "$_m" 2> /dev/null | awk '{ print $NF }' >> "$T/defs"
	done
	[ -s "$T/defs" ] || return 1
	kpi_set="every kernel module of $KDIR but the ones the native module depends on"
	return 0
}

# kpi_imports <ko>: undefined symbols of <ko> that the set in $T/defs defines
kpi_imports() {
	{ sort -u "$T/defs"; nm -u "$1" 2> /dev/null | awk '{ print $NF }' | sort -u; } | sort | uniq -d | grep -Ev '^__(start|stop)_set_'
}

# --- the native module
d=$(linux_deps "$NATIVE"); s=$?
if [ "$s" = 2 ]; then bad "kldxref could not read $NATIVE"
elif [ -n "$d" ]; then bad "nvidia-uvm.ko declares a Linux-layer dependency: $d"
else ok "nvidia-uvm.ko declares no Linux-layer MODULE_DEPEND ($(deps "$NATIVE" | tr '\n' ' '))"; fi
u=$(linux_undef "$NATIVE")
[ -z "$u" ] && ok "nvidia-uvm.ko has no undefined linux_, lkpi_ or linuxkpi_ symbol" || bad "nvidia-uvm.ko has undefined Linux symbols: $u"
if kpi_defs; then
	k=$(kpi_imports "$NATIVE")
	if [ -n "$k" ]; then
		bad "nvidia-uvm.ko imports symbols LinuxKPI defines: $k"
	else
		ok "nvidia-uvm.ko imports nothing LinuxKPI defines (compared with $kpi_set)"
	fi
else
	echo "skip no module beside $KDIR: the LinuxKPI import comparison did not run"
fi
# the comparison must be able to fail: with the module's own undefined symbols in the definition set the
# comparison itself must report them.  The comparison is the one the check above uses (kpi_imports), not a
# copy of it, so a kpi_imports that always answers nothing turns this control red.
cp "$T/defs" "$T/defs.saved"
nm -u "$NATIVE" 2> /dev/null | awk '{ print $NF }' | sort -u >> "$T/defs"
_self=$(kpi_imports "$NATIVE")
cp "$T/defs.saved" "$T/defs"
if [ -n "$_self" ]; then
	ok "the LinuxKPI import comparison can fail"
else
	bad "the LinuxKPI import comparison cannot fail"
fi
nm -g --defined-only "$NATIVE" | awk '{ print $NF }' | grep -qx uvm_cdev_is_ours && ok "nvidia-uvm.ko exports uvm_cdev_is_ours for a provider" || bad "nvidia-uvm.ko does not export uvm_cdev_is_ours"
# the native module registers no Linux ioctl handler (negative: nothing of it in the symbol table or the source)
if nm "$NATIVE" | awk '{ print $NF }' | grep -Eq 'linux_ioctl|uvm_linux'; then bad "nvidia-uvm.ko still carries the Linux ioctl bridge"; else ok "nvidia-uvm.ko carries no Linux ioctl bridge symbol"; fi
if grep -Eq 'linux_ioctl_register_handler|compat/linux|MODULE_DEPEND\(nvidia_uvm, linux' "$REPO"/sys/*.c "$REPO"/sys/*.h; then bad "a native source names the Linuxulator"; else ok "no native source names the Linuxulator"; fi

# --- negative controls: the same checks must fail on the bridge
if [ "$BRIDGE_BUILT" = 1 ]; then
	d=$(linux_deps "$BRIDGE")
	case $d in *linux_common*) ok "control: the bridge declares linux_common, so the dependency check can fail" ;; *) bad "control: the dependency check did not see the bridge's Linux dependency ($d)" ;; esac
	u=$(linux_undef "$BRIDGE")
	case $u in *linux_ioctl_register_handler*) ok "control: the bridge imports linux_ioctl_register_handler, so the undefined-symbol check can fail" ;; *) bad "control: the undefined-symbol check did not see the bridge's import ($u)" ;; esac
	case $(deps "$BRIDGE" | tr '\n' ' ') in *nvidia_uvm*) ok "the bridge depends on nvidia_uvm: it cannot outlive the native module" ;; *) bad "the bridge does not depend on nvidia_uvm" ;; esac
	nm -u "$BRIDGE" | awk '{ print $NF }' | grep -qx uvm_cdev_is_ours && ok "the bridge imports uvm_cdev_is_ours from the native module" || bad "the bridge does not use uvm_cdev_is_ours"
	grep -q 'linux_ioctl_register_handler(&uvm_linux_handler)' "$REPO/sys/linux/uvm_linux.c" && ok "the bridge registers the handler" || bad "the bridge registers no handler"

	# --- the Linuxulator dependency of the bridge is the interface of the architecture
	# The loader resolves a dependency against the MODULE_VERSION of the module it names, and that name
	# is per architecture: arm64's Linuxulator is linux64elf, amd64's 64-bit one is linux64 and the
	# 32-bit one is linux.  A 64-bit Linux process needs the 64-bit interface, so the bridge must not
	# name the 32-bit one on a 64-bit architecture.
	case $(uname -m) in
	arm64 | arm64e)	iface=linux64elf ;;
	amd64)		iface=linux64 ;;
	*)		iface= ;;
	esac
	if [ -z "$iface" ]; then
		echo "skip $(uname -m) is not a known architecture: the interface name check did not run"
	else
		d=$(deps "$BRIDGE")
		if printf '%s\n' "$d" | grep -qx "$iface"; then
			ok "the bridge depends on the $iface interface of this architecture"
		else
			bad "the bridge does not depend on $iface (it declares: $(echo $d | tr '\n' ' '))"
		fi
		if printf '%s\n' "$d" | grep -qx 'linux'; then
			bad "the bridge depends on linux, the 32-bit Linuxulator, on a 64-bit architecture"
		else
			ok "the bridge does not depend on the 32-bit Linuxulator"
		fi
	fi
else
	echo "skip the checks of the optional bridge: $BRIDGE is not built"
fi
# the source must name the interface of every 64-bit architecture it builds for
for pair in 'linux64elf:arm64' 'linux64:amd64'; do
	_name=${pair%%:*}
	_arch=${pair##*:}
	if grep -q "MODULE_DEPEND(nvidia_uvm_linux, $_name, 1, 1, 1)" "$REPO/sys/linux/uvm_linux.c"; then
		ok "the bridge source names the $_arch interface $_name"
	else
		bad "the bridge source does not name the $_arch interface $_name"
	fi
done

# the request range has one definition, used by the check and by the handler; the header is self-contained
[ "$(grep -v '^[[:space:]]*\*' "$REPO/sys/linux/uvm_linux.c" | grep -c '\b2047\b')" = 1 ] && grep -q '\.high = UVM_LINUX_IOCTL_HIGH' "$REPO/sys/linux/uvm_linux.c" && ok "the bridge's request range is defined once" || bad "the bridge's request range is not defined once"
printf '#include "uvm_compat.h"\n' > "$T/hdr.c"
cc -fsyntax-only -nostdinc -D_KERNEL -I"$REPO/sys" -I"${SYSDIR:-/usr/src/sys}" "$T/hdr.c" 2> "$T/hdr.err" && ok "uvm_compat.h is self-contained" || bad "uvm_compat.h is not self-contained"

# The control above must be able to fail: this script with a kpi_imports that answers nothing has to turn
# it red.  The plant is a copy of this script in a tree that points at the same built modules.  The plant
# run does not plant again (UVM_TEST_NO_PLANT), so the copy cannot recurse.
if [ "${UVM_TEST_NO_PLANT:-0}" != 1 ]; then
	plant_repo=$T/plant-repo
	mkdir -p "$plant_repo/tests"
	ln -s "$REPO/sys" "$plant_repo/sys"
	ln -s "$REPO/man" "$plant_repo/man"
	sed 's|{ sort -u "$T/defs".*$|:|' "$REPO/tests/ko_native_test.sh" > "$plant_repo/tests/ko_native_test.sh"
	if cmp -s "$REPO/tests/ko_native_test.sh" "$plant_repo/tests/ko_native_test.sh"; then
		bad "the plant did not break kpi_imports"
	else
		UVM_TEST_NO_PLANT=1 sh "$plant_repo/tests/ko_native_test.sh" > "$T/plant.out" 2>&1
		r=$?
		if [ "$r" -ne 0 ] && grep -q 'the LinuxKPI import comparison cannot fail' "$T/plant.out"; then
			ok "the comparison control is red on a kpi_imports that answers nothing"
		else
			bad "the comparison control stays green on a kpi_imports that answers nothing (exit $r)"
			sed -n '1,40p' "$T/plant.out"
		fi
	fi
fi

[ $rc -eq 0 ] && echo "ok   ko_native_test"
exit $rc
