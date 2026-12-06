#!/bin/sh
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 SkunkWerks, GmbH
# SPDX-License-Identifier: BSD-2-Clause
#
# run_unit_tests.sh - build and run the userland unit tests of the pure
# parts (ABI layouts, RM structure layouts, method and PTE encoders) with
# -Werror, natively; then syntax-check them for amd64.  Exit 1 on any
# failure.  Run: sh tests/run_unit_tests.sh

set -eu
PATH=/sbin:/bin:/usr/sbin:/usr/bin:/usr/local/bin
export PATH LC_ALL=C
TESTSDIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
REPO=$(CDPATH= cd -- "$TESTSDIR/.." && pwd)
WORK=${GB10_WORK:-$HOME/work/gb10}
mkdir -p "$WORK/tmp"
T=$(mktemp -d "$WORK/tmp/uvm-unit.XXXXXXXX")
trap 'rm -rf "$T"' EXIT HUP INT QUIT TERM
rc=0
for src in "$REPO"/tests/unit/*_test.c; do
	name=$(basename "$src" .c)
	# a test of the core is built together with the core source it checks
	extra=
	case "$name" in
	core_range_test|managed_state_test)	extra="$REPO/sys/core/uvm_core_range.c" ;;
	core_group_test)	extra="$REPO/sys/core/uvm_core_group.c" ;;
	core_device_test)	extra="$REPO/sys/core/uvm_core_device.c -lpthread" ;;
	# the generation registry is a linker set: link the generation files the test looks up
	hal_*_test)	extra=$(ls "$REPO"/sys/nvidia/chips/*/*_generation.c) ;;
	esac
	# shellcheck disable=SC2086
	if ! cc -std=c11 -Wall -Wextra -Werror -I "$REPO/sys" -I "$REPO/tests/ioctl" -o "$T/$name" "$src" $extra; then
		echo "FAIL $name: does not compile"
		rc=1
		continue
	fi
	if "$T/$name"; then
		echo "ok   $name"
	else
		echo "FAIL $name"
		rc=1
	fi
	if cc -target x86_64-unknown-freebsd16.0 -std=c11 -Wall -Wextra -Werror -I "$REPO/sys" -I "$REPO/tests/ioctl" -fsyntax-only "$src"; then
		echo "ok   $name (amd64 syntax)"
	else
		echo "FAIL $name (amd64 syntax)"
		rc=1
	fi
done
# the request table: number -> parameter size, status offset, node, shape and handler, against the table that preceded the
# data-driven one (tests/data/ioctl_table.expected)
if "$T/ioctl_table_test" > "$T/ioctl_table.out" 2>&1 && diff "$T/ioctl_table.out" "$REPO/tests/data/ioctl_table.expected" > "$T/ioctl_table.diff"; then
	echo "ok   the request table maps every ioctl number to the expected size, node, shape and handler ($(grep -c . "$T/ioctl_table.out") rows)"
else
	head -5 "$T/ioctl_table.diff"
	echo "FAIL the request table differs from tests/data/ioctl_table.expected"
	rc=1
fi
# the control: a table whose expected file names another handler must be reported
sed 's/ uvm_h_initialize$/ uvm_h_planted/' "$REPO/tests/data/ioctl_table.expected" > "$T/ioctl_table.planted"
if diff "$T/ioctl_table.out" "$T/ioctl_table.planted" > /dev/null; then
	echo "FAIL the request table check does not see a changed handler"
	rc=1
else
	echo "ok   the request table check sees a changed handler"
fi
if cc -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -I "$REPO/sys" -o "$T/uvm_owner_race" "$REPO/tests/ioctl/uvm_owner_race.c" -lpthread; then
	echo "ok   uvm_owner_race builds (run it with the modules loaded)"
else
	echo "FAIL uvm_owner_race does not compile"
	rc=1
fi
if cc -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -I "$REPO/sys" -o "$T/uvm_owner_probe" "$REPO/tests/ioctl/uvm_owner_probe.c"; then
	echo "ok   uvm_owner_probe builds (run it as root with the modules loaded)"
else
	echo "FAIL uvm_owner_probe does not compile"
	rc=1
fi
if cc -std=c11 -Wall -Wextra -Werror -I "$REPO/sys" -o "$T/uvm_ioctl_test" "$REPO/tests/ioctl/uvm_ioctl_test.c"; then
	echo "ok   uvm_ioctl_test builds (run it with the modules loaded)"
else
	echo "FAIL uvm_ioctl_test does not compile"
	rc=1
fi
# the generations the module is built with (the CHIPS line of sys/Makefile) are the generation directories of the tree:
# the unit tests link every directory, so a directory missing from the line would pass here and be absent from the module
chips_line=$(sed -n 's/^CHIPS=[[:space:]]*//p' "$REPO/sys/Makefile" | tr ' ' '\n' | sed '/^$/d' | sort)
chips_dirs=$(ls "$REPO/sys/nvidia/chips" | sort)
if [ -n "$chips_line" ] && [ "$chips_line" = "$chips_dirs" ]; then
	echo "ok   the CHIPS line of sys/Makefile names every directory of sys/nvidia/chips"
else
	echo "FAIL the CHIPS line of sys/Makefile ($(echo $chips_line)) differs from the directories of sys/nvidia/chips ($(echo $chips_dirs))"
	rc=1
fi

# domain layout (skills/domain-layout): the module code outside sys/nvidia/platform names no platform and no CPU
# architecture; the GB10 specifics live in sys/nvidia/platform/gb10 and the architecture hooks in
# sys/nvidia/platform/<arch>.  The check has a control: a planted file with each word must be found.
LAYOUT_WORDS='gb10($|[^0-9])|gb20b|ga10x|ad10x|gh100|gb100|gb20x|(^|[^[:alnum:]])(hopper|blackwell|ampere|volta|pascal|turing)([^[:alnum:]]|$)|__aarch64__|__amd64__|__x86_64__|__i386__|__riscv|__arm__|__powerpc'
layout_hits() {	# layout_hits <dir>: lines naming a platform, a GPU generation or a CPU architecture
	[ -n "$(find "$1" -type f -name '*.c' | head -1)" ] || { echo "layout_hits: no source under $1"; return; }
	# excluded: the platform and chip directories (their business), the Linux bridge (its own module), the headers a
	# module build generates
	find "$1" -type f \( -name '*.c' -o -name '*.h' \) ! -path '*/nvidia/platform/*' ! -path '*/nvidia/chips/*' ! -path '*/sys/linux/*' \
	    ! -name '*_if.h' ! -name 'vnode_if*.h' ! -name 'opt_*.h' \
	    -exec grep -nEi "$LAYOUT_WORDS" {} +
}
# the control: one planted file per word, each must be found on its own; an empty tree must be reported, not read as clean
layout_ok=1
mkdir -p "$T/layout-plant"
for word in __aarch64__ __amd64__ __x86_64__ __i386__ __riscv GB10 GB20B GB20x Hopper Blackwell Ampere; do
	rm -f "$T/layout-plant"/*.c
	printf '%s\n' "/* $word */" > "$T/layout-plant/x.c"
	[ -n "$(layout_hits "$T/layout-plant")" ] || { echo "FAIL the layout check does not find $word"; layout_ok=0; rc=1; }
done
printf '%s\n' "/* capturing structuring voltage amperes shopper */" > "$T/layout-plant/x.c"
[ -z "$(layout_hits "$T/layout-plant")" ] || { echo "FAIL the layout check flags ordinary words (capturing, voltage, shopper)"; layout_ok=0; rc=1; }
mkdir -p "$T/layout-empty"
[ -n "$(layout_hits "$T/layout-empty")" ] || { echo "FAIL the layout check reads an empty tree as clean"; layout_ok=0; rc=1; }
if [ "$layout_ok" = 1 ] && [ -z "$(layout_hits "$REPO/sys")" ]; then
	echo "ok   no platform, GPU generation or CPU architecture is named outside sys/nvidia/platform and sys/nvidia/chips (and each planted word is found)"
else
	[ "$layout_ok" = 1 ] && echo "FAIL a platform or CPU architecture is named outside sys/nvidia/platform:" && layout_hits "$REPO/sys" | head -5
	rc=1
fi

# map against the code (skills/domain-layout): every source and header of sys/ is a row of the README layout table,
# and every sys/ path in that table exists; the core and chip directories are rows of their own
map_missing() {	# map_missing <repo>: prints each file not on the map and each map row without a file
	( cd "$1" || exit 1
	find sys -type f \( -name '*.c' -o -name '*.h' \) ! -name '*_if*.h' ! -name 'opt_*.h' ! -path 'sys/core/*' ! -path 'sys/nvidia/chips/*' |
	    sort | while read -r _f; do grep -qF "\`$_f\`" README.md || echo "not on the map: $_f"; done
	sed -n 's/^| `\(sys\/[^`]*\)` |.*/\1/p' README.md | grep -v '<generation>' | while read -r _p; do
		[ -e "$_p" ] || echo "map row without a file: $_p"
	done )
}
mkdir -p "$T/map-plant/sys/x" "$T/map-plant/sys/nvidia"
cp "$REPO/README.md" "$T/map-plant/README.md"
cp -R "$REPO/sys/core" "$REPO/sys/va_space" "$REPO/sys/linux" "$REPO/sys/nvidia" "$T/map-plant/sys/" 2>/dev/null
cp "$REPO"/sys/*.c "$REPO"/sys/*.h "$T/map-plant/sys/" 2>/dev/null
: > "$T/map-plant/sys/x/new_file.c"
printf '%s\n' '| `sys/bogus.c` | a row without a file |' >> "$T/map-plant/README.md"
_plant_out=$(map_missing "$T/map-plant")
if [ -z "$(map_missing "$REPO")" ] && printf '%s\n' "$_plant_out" | grep -qx 'not on the map: sys/x/new_file.c' &&
    printf '%s\n' "$_plant_out" | grep -qx 'map row without a file: sys/bogus.c'; then
	echo "ok   every source and header of sys/ is on the README map and every map row has a file (both directions are caught on a planted tree)"
else
	echo "FAIL the README map and the tree disagree (or a planted difference was not caught):"
	map_missing "$REPO" | head -8
	rc=1
fi

# the pure rules only protect the module if the kernel code calls them: a
# removed call leaves the userland tests green, so pin the call sites
for pat in 'sys/uvm_main.c:uvm_open_admit(uvm.unloading)' 'sys/uvm_main.c:uvm_unload_busy(' \
    'sys/uvm_main.c:uvm.unloading = true' 'sys/uvm_main.c:sysctl_ctx_free(&uvm_sysctl_ctx)' \
    'sys/uvm_mmap.c:uvm_pager_ctor_mem_refs()' 'sys/uvm_mmap.c:uvm_pager_mapper_drops_ref(' \
    'sys/uvm_main.c:MODULE_DEPEND(nvidia_uvm, nvidia, 2, 2, 2)'; do
	if grep -qF -- "${pat#*:}" "$REPO/${pat%%:*}"; then
		echo "ok   ${pat%%:*} uses ${pat#*:}"
	else
		echo "FAIL ${pat%%:*} does not use ${pat#*:}"
		rc=1
	fi
done

# nvidia-uvm.ko needs no Linux layer (Track #2363).  The module checks need a built tree.
# The default path (make test) builds the modules first and runs the checks strictly, so a missing module
# fails instead of being skipped.  The script on its own runs the pure userland tests and prints an
# explicit skip for the module checks, so a developer without a built tree still gets the userland
# results.  A direct "sh tests/ko_native_test.sh" without KO_NATIVE_SKIP_OK still fails on an unbuilt
# tree, so a gate that has built the modules is not weakened.
if [ "${UVM_TEST_REQUIRE_MODULES:-0}" = 1 ]; then
	run_ko_native() {	# the checks are required: a missing module must fail
		sh "$@"
	}
else
	run_ko_native() {	# the checks are a skip: the modules are not built
		KO_NATIVE_SKIP_OK=1 sh "$@"
	}
fi

if run_ko_native "$REPO/tests/ko_native_test.sh" > "$T/ko_native.out" 2>&1; then
	cat "$T/ko_native.out" | grep -E '^(skip|ok   ko_native_test)'
else
	cat "$T/ko_native.out"
	echo "FAIL ko_native_test"
	rc=1
fi

# The skip must really be a skip, and the strict run must really refuse: the same helper on a tree without the
# built modules exits 0 and says which file is missing, while the script alone still fails.  Both are checked
# here, so the unit-test run cannot pass by hiding a broken module check.
mkdir -p "$T/unbuilt/tests"
cp "$REPO/tests/ko_native_test.sh" "$T/unbuilt/tests/ko_native_test.sh"
if sh "$T/unbuilt/tests/ko_native_test.sh" > "$T/ko_native-unbuilt-strict.out" 2>&1; then
	echo "FAIL the module checks pass on an unbuilt tree when they are required"
	rc=1
else
	echo "ok   the module checks still refuse an unbuilt tree when they are required"
fi
if [ "${UVM_TEST_REQUIRE_MODULES:-0}" = 1 ]; then
	# the required mode: the module check must have run, not skipped
	if grep -q 'is not built' "$T/ko_native.out"; then
		echo "FAIL the module checks were skipped in a run that requires them"
		rc=1
	else
		echo "ok   the module checks ran in a run that requires them"
	fi
else
	if KO_NATIVE_SKIP_OK=1 sh "$T/unbuilt/tests/ko_native_test.sh" > "$T/ko_native-unbuilt.out" 2>&1 &&
	    grep -q '^skip .* is not built' "$T/ko_native-unbuilt.out"; then
		echo "ok   the module checks are a skip on a checkout without the built modules"
	else
		cat "$T/ko_native-unbuilt.out"
		echo "FAIL the module checks do not skip on a checkout without the built modules"
		rc=1
	fi
fi

# The frame buffer rules live in sys/nvidia/gpu/uvm_fb_state.h, and the unit test above
# checks what they decide.  That only protects the module if the kernel code
# asks the rules instead of deciding on its own, so the two call sites are
# pinned: the registration must take the PMA path from the verdict, and the
# channel manager must take the GPFIFO path from the verdict and must read
# the tunable once.  A pin that cannot fail is decoration, so every pin is
# shown to be able to fail below: a mutant that ignores the helper result is
# built, and the pin must catch it.

# check_gpu_fb_wiring <file> - the registration takes the PMA path from the
# verdict of the helper, not from the raw status of the RM call.
check_gpu_fb_wiring() {
	_f=$1
	_rc=0
	for _pat in 'gpu->fb_state = uvm_fb_info_state(status, &gpu->fb);' \
	    'pma_verdict = uvm_fb_pma_judge(gpu->fb_state, status);' \
	    'if (pma_verdict.decision == UVM_FB_PMA_FAIL) {' \
	    'if (pma_verdict.decision == UVM_FB_PMA_ABSENT) {'; do
		grep -qF -- "$_pat" "$_f" || {
			echo "    missing: $_pat"
			_rc=1
		}
	done
	return $_rc
}

# check_channel_fb_wiring <file> - the channel manager takes the GPFIFO
# placement from the helper and reads the tunable once.
check_channel_fb_wiring() {
	_f=$1
	_rc=0
	for _pat in 'sysmem_requested = (uvm.sysmem_gpfifo != 0);' \
	    'place = uvm_fb_gpfifo_place(sysmem_requested, gpu->fb_state);' \
	    'mgr->gpfifo_sysmem = uvm_fb_gpfifo_is_sysmem(place);' \
	    'case UVM_FB_GPFIFO_SYSMEM_NO_VIDEO:'; do
		grep -qF -- "$_pat" "$_f" || {
			echo "    missing: $_pat"
			_rc=1
		}
	done
	# the tunable is read once per decision: a second read can make the
	# message and the placement disagree
	_n=$(grep -oE '[^_A-Za-z0-9]uvm\.sysmem_gpfifo' "$_f" | wc -l)
	if [ "$_n" -ne 1 ]; then
		echo "    the tunable is read $_n times, it must be read once"
		_rc=1
	fi
	return $_rc
}

# mutant_differs <original> <mutant> <name> - a mutant that is the same file
# as the original proves nothing.
mutant_differs() {
	if cmp -s "$1" "$2"; then
		echo "FAIL $3: the mutant is the same file as the original"
		return 1
	fi
	return 0
}

if check_gpu_fb_wiring "$REPO/sys/nvidia/gpu/uvm_gpu.c"; then
	echo "ok   sys/nvidia/gpu/uvm_gpu.c takes the PMA path from the frame buffer verdict"
else
	echo "FAIL sys/nvidia/gpu/uvm_gpu.c does not take the PMA path from the frame buffer verdict"
	rc=1
fi
if check_channel_fb_wiring "$REPO/sys/nvidia/channel/uvm_channel.c"; then
	echo "ok   sys/nvidia/channel/uvm_channel.c takes the GPFIFO path from the frame buffer verdict"
else
	echo "FAIL sys/nvidia/channel/uvm_channel.c does not take the GPFIFO path from the frame buffer verdict"
	rc=1
fi

# the unit test must fail when the rules themselves are broken
mkdir -p "$T/mutant_hdr/nvidia/gpu"
sed 's/return (UVM_FB_BROKEN);/return (UVM_FB_ABSENT);/' "$REPO/sys/nvidia/gpu/uvm_fb_state.h" \
    >"$T/mutant_hdr/nvidia/gpu/uvm_fb_state.h"
if ! mutant_differs "$REPO/sys/nvidia/gpu/uvm_fb_state.h" "$T/mutant_hdr/nvidia/gpu/uvm_fb_state.h" \
    "the broken-frame-buffer mutant"; then
	rc=1
elif ! cc -std=c11 -Wall -Wextra -Werror -I "$T/mutant_hdr" -I "$REPO/sys" \
    -o "$T/fb_mutant_absent" "$REPO/tests/unit/fb_state_test.c" 2>"$T/mutant_hdr/absent.err"; then
	echo "FAIL the broken-frame-buffer mutant does not compile"
	cat "$T/mutant_hdr/absent.err"
	rc=1
elif "$T/fb_mutant_absent" >"$T/mutant_hdr/absent.out" 2>&1; then
	echo "FAIL the fb_state test passes on a mutant that calls broken information absent"
	rc=1
else
	echo "ok   the fb_state test fails on a mutant that calls broken information absent"
fi
sed 's/return (UVM_FB_GPFIFO_SYSMEM_NO_VIDEO);/return (UVM_FB_GPFIFO_VIDEO);/' \
    "$REPO/sys/nvidia/gpu/uvm_fb_state.h" >"$T/mutant_hdr/nvidia/gpu/uvm_fb_state.h"
if ! mutant_differs "$REPO/sys/nvidia/gpu/uvm_fb_state.h" "$T/mutant_hdr/nvidia/gpu/uvm_fb_state.h" \
    "the GPFIFO placement mutant"; then
	rc=1
elif ! cc -std=c11 -Wall -Wextra -Werror -I "$T/mutant_hdr" -I "$REPO/sys" \
    -o "$T/fb_mutant_gpfifo" "$REPO/tests/unit/fb_state_test.c" 2>"$T/mutant_hdr/gpfifo.err"; then
	echo "FAIL the GPFIFO placement mutant does not compile"
	cat "$T/mutant_hdr/gpfifo.err"
	rc=1
elif "$T/fb_mutant_gpfifo" >"$T/mutant_hdr/gpfifo.out" 2>&1; then
	echo "FAIL the fb_state test passes on a mutant that puts the GPFIFO in video memory without video memory"
	rc=1
else
	echo "ok   the fb_state test fails on a mutant that puts the GPFIFO in video memory without video memory"
fi

# the pins must fail when the call sites ignore the helper result
mkdir -p "$T/mutant"
sed 's/if (pma_verdict.decision == UVM_FB_PMA_FAIL) {/if (0 \&\& pma_verdict.decision == UVM_FB_PMA_FAIL) {/' \
    "$REPO/sys/nvidia/gpu/uvm_gpu.c" >"$T/mutant/uvm_gpu.c"
if ! mutant_differs "$REPO/sys/nvidia/gpu/uvm_gpu.c" "$T/mutant/uvm_gpu.c" "the PMA call-site mutant"; then
	rc=1
elif check_gpu_fb_wiring "$T/mutant/uvm_gpu.c"; then
	echo "FAIL the PMA pin passes on a mutant that ignores the verdict"
	rc=1
else
	echo "ok   the PMA pin fails on a mutant that ignores the verdict"
fi
sed 's/mgr->gpfifo_sysmem = uvm_fb_gpfifo_is_sysmem(place);/mgr->gpfifo_sysmem = false;/' \
    "$REPO/sys/nvidia/channel/uvm_channel.c" >"$T/mutant/uvm_channel.c"
if ! mutant_differs "$REPO/sys/nvidia/channel/uvm_channel.c" "$T/mutant/uvm_channel.c" \
    "the GPFIFO call-site mutant"; then
	rc=1
elif check_channel_fb_wiring "$T/mutant/uvm_channel.c"; then
	echo "FAIL the GPFIFO pin passes on a mutant that ignores the verdict"
	rc=1
else
	echo "ok   the GPFIFO pin fails on a mutant that ignores the verdict"
fi
sed 's/sysmem_requested = (uvm.sysmem_gpfifo != 0);/sysmem_requested = (uvm.sysmem_gpfifo != 0); if (uvm.sysmem_gpfifo == 0) sysmem_requested = false;/' \
    "$REPO/sys/nvidia/channel/uvm_channel.c" >"$T/mutant/uvm_channel.c"
if ! mutant_differs "$REPO/sys/nvidia/channel/uvm_channel.c" "$T/mutant/uvm_channel.c" \
    "the tunable double-read mutant"; then
	rc=1
elif check_channel_fb_wiring "$T/mutant/uvm_channel.c"; then
	echo "FAIL the GPFIFO pin passes on a mutant that reads the tunable twice"
	rc=1
else
	echo "ok   the GPFIFO pin fails on a mutant that reads the tunable twice"
fi
if sh "$REPO/tests/stress/uvm_stress.sh" -T >"$T/filter.out" 2>&1; then
	echo "ok   uvm_stress.sh -T (the kernel log filter)"
else
	cat "$T/filter.out"
	echo "FAIL uvm_stress.sh -T (the kernel log filter)"
	rc=1
fi
if sh "$REPO/tests/stress/uvm_stress_selftest.sh" >"$T/selftest.out" 2>&1; then
	echo "ok   uvm_stress_selftest.sh (fake-mode runs of the stress script)"
else
	cat "$T/selftest.out"
	echo "FAIL uvm_stress_selftest.sh"
	rc=1
fi
if sh -n "$REPO/tests/stress/uvm_stress.sh"; then
	echo "ok   uvm_stress.sh parses (run it with the modules loaded)"
else
	echo "FAIL uvm_stress.sh does not parse"
	rc=1
fi
for t in dma_tag_size_test giant_yield_log_test client_owner_pins_test client_owner_glue_test testboot_kit_test makefile_contract_test make_install_test bridge_doc_test; do
	if sh "$REPO/tests/$t.sh"; then :; else rc=1; fi
done
exit $rc
