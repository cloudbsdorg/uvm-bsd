#!/bin/sh
# Copyright (c) 2026 REVYTECH, Inc.
# SPDX-License-Identifier: BSD-2-Clause
#
# client_owner_pins_test.sh - Track #2373.  The pure rule
# (tests/unit/client_owner_test.c) only protects the module if every request
# that carries an RM client handle calls it before RM sees the handle.  This
# pins the call sites:
#   (1) every struct of nvidia_uvm_ioctl.h with an rmCtrlFd member has an
#       entry in UVM_OWNER_REQUESTS (sys/nvidia/ioctl/uvm_client_owner.h), and the other
#       way round;
#   (2) the handler of each entry (uvm_h_<name>) calls uvm_client_hold with
#       that entry's enumerator before the call into the VA space code that
#       reaches RM, returns its refusal at once, and calls uvm_client_release
#       after the work;
#   (3) the functions that hand hClient to RM (DupAddressSpace, DupMemory,
#       RetainChannel, a UvmGpuClientInfo) are exactly the known ones; a new
#       one fails here until it is added to the known list (this catches the
#       known entry points, not every path to RM);
#   (4) plants: a removed check, a refusal that is not returned, a check moved
#       after the work, a removed release, a new rmCtrlFd request nobody
#       listed, a new hClient consumer and weakened rules each turn this test
#       red.
#
# Run: sh tests/client_owner_pins_test.sh

set -eu
PATH=/sbin:/bin:/usr/sbin:/usr/bin:/usr/local/bin
LC_ALL=C
export PATH LC_ALL
TESTSDIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
REPO=$(CDPATH= cd -- "$TESTSDIR/.." && pwd)
WORK=${GB10_WORK:-$HOME/work/gb10}
mkdir -p "$WORK/tmp"
T=$(mktemp -d "$WORK/tmp/client-owner-pins.XXXXXXXX")
trap 'rm -rf "$T"' EXIT HUP INT QUIT TERM

# the ioctl test programs with their part headers inlined (see pin_inline)
[ -n "$(command -v pin_inline)" ] || { . "$TESTSDIR/pins_lib.sh"; }
INL=$T/inl; mkdir -p "$INL"
for _p in uvm_owner_probe uvm_owner_race uvm_ioctl_test; do pin_inline "$TESTSDIR/ioctl/$_p.c" "$INL/$_p.c" || { echo "FAIL pin_inline: $_p"; exit 1; }; done
. "$TESTSDIR/pins_lib.sh"

# check_tree <sys dir>: prints one line per problem; no output = clean
check_tree() {
	sysd=$1
	hdr="$sysd/nvidia_uvm_params_vas.h $sysd/nvidia_uvm_params_mem.h"
	own=$sysd/uvm_client_owner.h
	# the ioctl code may be several files: the checks read them as one text
	ioc=$T/ioc_all.c
	cat "$sysd"/uvm_ioctl*.[ch] > "$ioc"

	# (1) structs with rmCtrlFd, as UVM_OWNER_<name>
	awk '
	/^typedef struct/ { inside = 1; has = 0; next }
	inside && /rmCtrlFd/ { has = 1 }
	inside && /^} [A-Z0-9_]+;/ {
		n = $2; sub(/;$/, "", n)
		if (has && n ~ /_PARAMS$/) { sub(/_PARAMS$/, "", n); print "UVM_OWNER_" substr(n, 5) }
		inside = 0
	}' $hdr | sort > "$T/from_header"
	sed -n 's/^[[:space:]]*X(\(UVM_OWNER_[A-Z0-9_]*\)).*/\1/p' "$own" | sort > "$T/from_list"
	diff "$T/from_header" "$T/from_list" > "$T/d1" || sed 's/^/rmCtrlFd structs vs UVM_OWNER_REQUESTS: /' "$T/d1"

	# (2) the handler of each entry, on comment-stripped text
	pin_strip "$ioc" > "$T/ioc.stripped"
	while read -r e; do
		fn=uvm_h_$(echo "${e#UVM_OWNER_}" | tr 'A-Z' 'a-z')
		awk -v fn="$fn" -v e="$e" '
		/^[a-z_0-9]+\(/ { cur = $0; sub(/\(.*/, "", cur) }
		{ line[NR] = $0 }
		cur == fn && /return \(uvm_client_run\(td, / && index($0, e ",") && !via { via = NR }
		cur == fn && /status = uvm_client_hold\(td, / && index($0, e ",") && !chk { chk = NR }
		cur == fn && /uvm_vas_[a-z_]+\(vas, params\)/ && !use { use = NR }
		cur == fn && /UVM_NOT_YET/ && !use { use = NR }
		cur == fn && /uvm_client_release\(td, &hold\)/ && !rel { rel = NR }
		END {
			# a handler that goes through uvm_client_run hands the hold, the refusal and the release to it (pinned below)
			if (via) { if (line[via] !~ /uvm_vas_[a-z_]+\)\);$/) print fn ": uvm_client_run is not given a VA space operation"; exit }
			if (!chk) print fn ": no status = uvm_client_hold(td, " e ", ...) call or uvm_client_run(td, " e ", ...)"
			else if (line[chk + 1] !~ /if \(status != NV_OK\)/ || line[chk + 2] !~ /return \(status\);/)
				print fn ": the refusal of uvm_client_hold is not returned (expected if (status != NV_OK) return (status); right after it)"
			else if (use && use < chk) print fn ": the check comes after the call that reaches RM"
			else if (!use) print fn ": no call into the VA space code found (pin out of date)"
			else if (!rel) print fn ": no uvm_client_release: the client stays held (a free of it blocks and the nvidiactl file leaks)"
			else if (rel < use) print fn ": the release comes before the work it guards"
		}' "$T/ioc.stripped"
		pin_dead "$(pin_fn "$ioc" "$fn")" || echo "$fn: a disabled-code form (if (0, 0 &&, || 1) in the handler"
	done < "$T/from_list"
	# (2b) uvm_client_run: the hold, its refusal returned at once, then the operation, then the release
	pin_fn "$ioc" uvm_client_run | awk '
	/status = uvm_client_hold\(td, req, / && !chk { chk = NR }
	{ line[NR] = $0 }
	/status = op\(vas, params\);/ && !use { use = NR }
	/uvm_client_release\(td, &hold\);/ && !rel { rel = NR }
	END {
		if (!chk) print "uvm_client_run: no status = uvm_client_hold(td, req, ...) call"
		else if (line[chk + 1] !~ /if \(status != NV_OK\)/ || line[chk + 2] !~ /return \(status\);/)
			print "uvm_client_run: the refusal of uvm_client_hold is not returned right after it"
		else if (!use || use < chk) print "uvm_client_run: the operation is missing or comes before the check"
		else if (!rel || rel < use) print "uvm_client_run: the release is missing or comes before the work it guards"
	}'
	pin_dead "$(pin_fn "$ioc" uvm_client_run)" || echo "uvm_client_run: a disabled-code form"
	pin_strip "$sysd/uvm_main.c" | grep -qF 'MODULE_DEPEND(nvidia_uvm, nvidia, 2, 2, 2);' || echo "uvm_main.c: no live MODULE_DEPEND(nvidia_uvm, nvidia, 2, 2, 2) (a comment does not count)"
	pin_dead "$(pin_fn "$ioc" uvm_client_hold)" || echo "uvm_client_hold: a disabled-code form"
	pin_dead "$(pin_fn "$ioc" uvm_client_release)" || echo "uvm_client_release: a disabled-code form"

	# (3) the consumers of hClient: functions that call the RM entry points with a user handle
	for f in "$sysd"/*.c; do pin_strip "$f"; done | awk '
	/^[a-z_0-9]+\(/ { cur = $0; sub(/\(.*/, "", cur) }
	/nvUvmInterfaceDupAddressSpace\(|nvUvmInterfaceDupMemory\(|nvUvmInterfaceRetainChannel\(|[.>]hClient = p->hClient|UvmGpuClientInfo [a-z_]+ = \{ p->hClient/ { print cur }' | sort -u > "$T/consumers"
	printf '%s\n' uvm_ext_map_one uvm_register_channel_retain uvm_vas_register_gpu uvm_vas_register_gpu_va_space uvm_vas_register_channel | sort > "$T/known"
	diff "$T/known" "$T/consumers" > "$T/d3" || sed 's/^/hClient consumers (< expected, > found; a new function hands hClient to RM: give its request a uvm_client_hold and add it to the known list): /' "$T/d3"
}

rc=0
FLAT=$T/flat
pin_flat_or_die "$REPO/sys" "$FLAT"
out=$(check_tree "$FLAT")
if [ -z "$out" ]; then echo "ok   call sites of the client ownership check"; else echo "FAIL call sites:"; echo "$out"; rc=1; fi

IOCTL_FILES="uvm_ioctl.c uvm_ioctl_init.c uvm_ioctl_client.c uvm_ioctl_gpu.c uvm_ioctl_mem.c uvm_ioctl_priv.h"
plant() {	# plant <name> <files> <sed>: the expression is applied to each file and must change one
	mkdir -p "$T/p-$1"
	pin_flat_or_die "$REPO/sys" "$T/p-$1/"
	_changed=0
	for _f in $2; do
		sed -e "$3" "$FLAT/$_f" > "$T/p-$1/$_f.new"
		if cmp -s "$FLAT/$_f" "$T/p-$1/$_f.new"; then rm -f "$T/p-$1/$_f.new"; else mv "$T/p-$1/$_f.new" "$T/p-$1/$_f"; _changed=1; fi
	done
	if [ "$_changed" = 0 ]; then echo "FAIL plant $1 did not change $2"; rc=1; return; fi
	if [ -z "$(check_tree "$T/p-$1")" ]; then echo "FAIL plant $1 stays green"; rc=1; else echo "ok   plant $1 is red"; fi
}
plant no-check-register-gpu "$IOCTL_FILES" 's/UVM_OWNER_REGISTER_GPU, p->rmCtrlFd/UVM_OWNER_NONE, p->rmCtrlFd/'
plant no-check-vaspace "$IOCTL_FILES" 's/UVM_OWNER_REGISTER_GPU_VASPACE, p->rmCtrlFd/UVM_OWNER_NONE, p->rmCtrlFd/'
plant no-check-channel "$IOCTL_FILES" 's/UVM_OWNER_REGISTER_CHANNEL, p->rmCtrlFd/UVM_OWNER_NONE, p->rmCtrlFd/'
plant no-check-map "$IOCTL_FILES" 's/UVM_OWNER_MAP_EXTERNAL_ALLOCATION, p->rmCtrlFd/UVM_OWNER_NONE, p->rmCtrlFd/'
plant no-check-p2p "$IOCTL_FILES" 's/UVM_OWNER_ALLOC_DEVICE_P2P, p->rmCtrlFd/UVM_OWNER_NONE, p->rmCtrlFd/'

plant commented-hold "$IOCTL_FILES" 's|^	status = uvm_client_hold(td, req, .*|	status = NV_OK; /* status = uvm_client_hold(td, req, rmCtrlFd, hClient, hSmcPartRef, \&hold); */|'
plant disabled-hold "$IOCTL_FILES" 's|^	if (status != NV_OK)$|	if (0 \&\& status != NV_OK)|'
plant module-depend-commented uvm_main.c 's|^MODULE_DEPEND(nvidia_uvm, nvidia, 2, 2, 2);|/* MODULE_DEPEND(nvidia_uvm, nvidia, 2, 2, 2); */|'
plant ignore-status "$IOCTL_FILES" '/status = uvm_client_hold(td, req,/{n;N;d;}'
plant ignore-status-p2p "$IOCTL_FILES" '/status = uvm_client_hold(td, UVM_OWNER_ALLOC_DEVICE_P2P/{n;N;d;}'
plant no-release-first-handler "$IOCTL_FILES" '/uvm_client_release(td, &hold);/{x;s/^/x/;/^x$/{x;d;};x;}'
# the hold moved after the work in one handler: swap the two statements
mkdir -p "$T/p-moved-after"
pin_flat_or_die "$REPO/sys" "$T/p-moved-after/"
if python3 -I - "$T/p-moved-after/uvm_ioctl_client.c" <<'PY'
import re, sys
p = sys.argv[1]
s = open(p).read()
m = re.search(r"(\tstatus = uvm_client_hold\(td, req,[^\n]*\n\tif \(status != NV_OK\)\n\t\treturn \(status\);\n)(\tstatus = op\(vas, params\);\n)", s)
if m is None:
    sys.exit(3)
s = s[:m.start()] + m.group(2) + m.group(1) + s[m.end():]
open(p, "w").write(s)
PY
then
	if [ -z "$(check_tree "$T/p-moved-after")" ]; then echo "FAIL plant moved-after stays green"; rc=1; else echo "ok   plant moved-after is red"; fi
else
	echo "FAIL plant moved-after: the handler no longer has the shape the plant rewrites (update the plant)"; rc=1
fi
append_plant() {	# append_plant <name> <file> <text>
	mkdir -p "$T/p-$1"
	pin_flat_or_die "$REPO/sys" "$T/p-$1/"
	printf '%s\n' "$3" >> "$T/p-$1/$2"
	if [ -z "$(check_tree "$T/p-$1")" ]; then echo "FAIL plant $1 stays green"; rc=1; else echo "ok   plant $1 is red"; fi
}
append_plant unlisted-request nvidia_uvm_params_vas.h 'typedef struct {
	NvS32 rmCtrlFd;
	NV_STATUS rmStatus;
} UVM_NEW_THING_PARAMS;'
append_plant new-consumer-assign uvm_va_space_range.c 'NV_STATUS
uvm_new_assign(struct uvm_gpu *gpu, UVM_MAP_EXTERNAL_ALLOCATION_PARAMS *p)
{
	UvmGpuClientInfo client;

	client.hClient = p->hClient;
	return (nvUvmInterfaceGetGpuInfo(gpu, &client));
}'
append_plant new-consumer uvm_va_space_range.c 'NV_STATUS
uvm_new_path(struct uvm_gpu *gpu, UVM_MAP_EXTERNAL_ALLOCATION_PARAMS *p)
{
	return (nvUvmInterfaceDupMemory(gpu->rm_device, p->hClient, p->hMemory, 0, 0));
}'

# the probe keeps its control rows: without them a module that refuses everyone would pass
probe_rows() {	# probe_rows <probe source>: prints each missing row
	for row in "own fd, own handle (owner)" "a dup of own fd, own handle (the same file)" "a dup of own fd, the other's handle" \
	    "a dup of own fd with a limited ioctl list, own handle" "a dup of own fd with an EMPTY ioctl list, own handle" \
	    "the other's nvidiactl file passed to us"; do
		grep -qF -- "$row" "$1" || echo "uvm_owner_probe.c lost the row: $row"
	done
}
if [ -z "$(probe_rows "$INL/uvm_owner_probe.c")" ]; then echo "ok   the probe keeps its control rows"; else echo "FAIL probe rows:"; probe_rows "$INL/uvm_owner_probe.c"; rc=1; fi
grep -v 'own fd, own handle (owner)' "$INL/uvm_owner_probe.c" > "$T/probe.mut"
if [ -z "$(probe_rows "$T/probe.mut")" ]; then echo "FAIL plant probe-owner-row-dropped stays green"; rc=1; else echo "ok   plant probe-owner-row-dropped is red"; fi

grep -v 'a dup of own fd with a limited ioctl list, own handle' "$INL/uvm_owner_probe.c" > "$T/probe.mut2"
if cmp -s "$INL/uvm_owner_probe.c" "$T/probe.mut2"; then echo "FAIL plant probe-limited-row-dropped changed nothing"; rc=1
elif [ -z "$(probe_rows "$T/probe.mut2")" ]; then echo "FAIL plant probe-limited-row-dropped stays green"; rc=1; else echo "ok   plant probe-limited-row-dropped is red"; fi

# the race loops prove nothing when they did nothing: the vacuity rule is in one place and sets "bad"
RACE=$INL/uvm_owner_race.c
race_pins() {	# race_pins <source>: prints each problem
	pin_strip "$1" > "$T/race.stripped"
	# the vacuity rule is run, not read: the function is cut out of the source and fed rows
	awk '/^vacuous_loop\(/ { p = 1; print "static int" } p { print } p && /^}/ { exit }' "$T/race.stripped" > "$T/vac.fn"
	{ cat "$T/vac.fn"; cat <<'CEOF'
#include <stdio.h>
#define	ROW(l, a, b, o, want) do { if (vacuous_loop(l, a, b, o) != want) { printf("vacuous_loop(%d, %d, %d, %d) is not %d\n", l, a, b, o, want); bad = 1; } } while (0)
int main(void)
{
	int bad = 0;

	ROW(4, 1, 1, 0, 0); ROW(4, 3, 1, 2, 0); ROW(4, 5, 1, 4, 0); ROW(4, 5, 1, 5, 1); ROW(4, 5, 1, 6, 1);
	ROW(4, 0, 1, 0, 1); ROW(1, 5, 0, 0, 1); ROW(2, 0, 5, 0, 1); ROW(3, 5, 5, 100, 0); ROW(5, 5, 0, 0, 1);
	return (bad);
}
CEOF
	} > "$T/vac.c"
	if ! cc -std=c11 -Wall -Wextra -o "$T/vac" "$T/vac.c" 2>"$T/vac.err"; then echo "the vacuity rule does not compile as cut out: $(head -1 "$T/vac.err")"; elif ! "$T/vac" > "$T/vac.out" 2>&1; then echo "the vacuity rule: $(head -2 "$T/vac.out" | tr '\n' ' ')"; fi
	grep -qF 'int vac = vacuous_loop(loop, a, b, (long)atomic_load(&open_failed));' "$T/race.stripped" || echo "report() does not ask the vacuity rule"
	awk '/^\tif \(vac\) \{/ { getline nxt; if (nxt ~ /atomic_store\(&bad, 1\);/) ok = 1 } END { exit !ok }' "$T/race.stripped" || echo "a vacuous loop does not set bad"
	grep -qF 'case 4: return (loop4());' "$T/race.stripped" && grep -qF 'case 5: return (loop5());' "$T/race.stripped" || echo "loops 4 and 5 are not both run"
	grep -qF 'RETRIES' "$T/race.stripped" && grep -qF 'atomic_fetch_add(&sh->stuck, 1);' "$T/race.stripped" || echo "loop 5 does not count a client that stays refused"
	grep -qF 'alarm((unsigned)(seconds * wanted_loops() + 40));' "$T/race.stripped" || echo "the watchdog does not scale with the loops that run"
	grep -qF 'for (c = 1; c <= NLOOPS; c++) {' "$T/race.stripped" || echo "main does not run NLOOPS loops"
	grep -qF 'kill(*p1, SIGKILL);' "$T/race.stripped" || echo "spawn_two leaves the first child running when the second fork fails"
	grep -qF 'atomic_store(&iters_b, atomic_load(&sh->s_hits));' "$T/race.stripped" || echo "loop 5 does not report the stranger's contacts (a loop with none is vacuous)"
	grep -qF 'r = rm_free_client(c.ctl, h + k);' "$T/race.stripped" && grep -qF 'if (r == FREE_REFUSED)' "$T/race.stripped" || echo "the stranger does not count the frees that met a client"
	grep -qF 'become(UID_STRANGER)' "$T/race.stripped" && grep -qF 'become(UID_VICTIM)' "$T/race.stripped" || echo "loop 5 does not use its dedicated uids"
	grep -qF 'atomic_store(&last_bad, failed' "$T/race.stripped" && grep -qF 'atomic_store(&bad, 0);' "$T/race.stripped" || echo "a loop verdict leaks into the next loop (bad is not reset by report)"
	grep -qF 'atomic_fetch_add(&sh->s_freed, 1);' "$T/race.stripped" && grep -qF 'atomic_load(&sh->s_freed) != 0' "$T/race.stripped" || echo "loop 5 does not fail when the stranger frees a client it does not own"
	grep -qF 'atomic_fetch_add(&sh->v_free_refused, 1);' "$T/race.stripped" || echo "loop 5 does not fail when the victim is refused the free of its own client"
	grep -qF 'int failed = atomic_load(&bad);' "$T/race.stripped" && grep -qF '\"failed\":%s' "$T/race.stripped" || echo "report() does not emit failed before the vacuity rule hides it"
	grep -qF 'RE-RUN: loop %d is vacuous' "$T/race.stripped" || echo "a vacuous loop is reported as FAIL on the diagnostics"
	grep -qF 'atomic_store(&last_bad, failed ? 1 : (vac ? 4 : 0));' "$T/race.stripped" || echo "a vacuous-only loop does not have its own status (4), apart from a failed one (1)"
	grep -qF 'FAIL: loop 5: the victim or the stranger did not exit 0' "$T/race.stripped" && grep -qF 'FAIL: loop 4: the allocator process did not exit 0' "$T/race.stripped" || echo "a child that died leaves no reason on the diagnostics"
	grep -qF 'fprintf(diag(), "FAIL: the stranger freed' "$T/race.stripped" || echo "diagnostics of loop 5 do not go through diag() (they would sit in the JSON lines)"
}
if [ -z "$(race_pins "$RACE")" ]; then echo "ok   race loops: the vacuity rule (run on rows) and loop 5"; else echo "FAIL race loops:"; race_pins "$RACE"; rc=1; fi
race_plant() {	# race_plant <name> <sed>
	sed -e "$2" "$RACE" > "$T/race.mut"
	if cmp -s "$RACE" "$T/race.mut"; then echo "FAIL plant $1 changed nothing"; rc=1; return; fi
	if [ -z "$(race_pins "$T/race.mut")" ]; then echo "FAIL plant $1 stays green"; rc=1; else echo "ok   plant $1 is red"; fi
}
race_plant open-failures-ignored 's/ || (loop == 4 \&\& 2 \* open_fail >= a + open_fail)//'
race_plant open-failures-off-by-one 's/2 \* open_fail >= a + open_fail/2 * open_fail > a + open_fail/'
race_plant zero-b-passes 's/a == 0 || b == 0 ||/a == 0 ||/'
race_plant vacuous-not-bad '/^	if (vac) {/{n;s/.*/\t\t(void)vac;/;}'
race_plant stuck-not-counted 's/atomic_fetch_add(&sh->stuck, 1);/(void)sh;/'
race_plant loop5-not-run 's/case 5: return (loop5());/case 5: return (loop4());/'
race_plant watchdog-four-loops 's/seconds \* wanted_loops() + 40/seconds * 4 + 40/'
race_plant orphan-left-running 's/kill(\*p1, SIGKILL);/(void)p1;/'
race_plant contacts-not-reported 's/atomic_load(&sh->s_hits)/atomic_load(\&sh->s_frees)/'
race_plant shared-uids 's/become(UID_STRANGER)/become(UID_VICTIM)/'
race_plant vacuous-as-failed-status 's/failed ? 1 : (vac ? 4 : 0)/(failed || vac) ? 1 : 0/'
race_plant dead-child-silent 's/FAIL: loop 5: the victim or the stranger did not exit 0/loop 5/'
race_plant bad-not-reset 's/^	atomic_store(&bad, 0);$/	(void)0;/'
race_plant stranger-free-uncounted 's/atomic_fetch_add(&sh->s_freed, 1);/(void)sh;/'
race_plant victim-free-unchecked 's/atomic_fetch_add(&sh->v_free_refused, 1);/(void)sh;/'
race_plant failed-hidden 's/int failed = atomic_load(&bad);/int failed = 0;/'
race_plant vacuous-as-fail 's/RE-RUN: loop %d is vacuous/FAIL: loop %d is vacuous/'

# the boot script reads the probe and the loops the agreed way
BOOT=$REPO/tests/ioctl/run_owner_boot.sh
boot_pins() {	# boot_pins <script> <probe source>
	grep -qF '"refusal":true' "$1" || echo "the boot script does not read the probe's refusal field"
	grep -qF 'say "RE-RUN"' "$1" || echo "the boot script cannot end RE-RUN"
	grep -qF 'turns RM client validation off' "$1" || echo "the boot script does not refuse a host with RM client validation switched off"
	{ grep -qF 'RmValidateClientData' "$1" && ! grep -v '^[[:space:]]*#' "$1" | grep -qF 'RmClientDataValidation'; } || echo "the boot script does not read the RM registry key RmValidateClientData (and only that name)"
	grep -qF 'another process holds /dev/nvidiactl' "$1" && grep -qF 'fstat.race' "$1" || echo "the boot script does not look for another holder of /dev/nvidiactl just before the race loops"
	grep -qF '\"refusal\"' "$2" || echo "the probe does not print the refusal field"
	# the row reading is run on fixtures: failed beats vacuous, vacuous alone is RE-RUN, a clean row says nothing
	sed -n '/^# BEGIN read_race_rows/,/^# END read_race_rows/p' "$1" > "$T/rrr.sh"
	[ -s "$T/rrr.sh" ] || { echo "the boot script has no read_race_rows function"; return; }
	for fx in 'failed-and-vacuous|{"schema":"uvm-owner-race/1","loop":5,"what":"w","iterations_a":3,"iterations_b":0,"open_failed":0,"failed":true,"vacuous":true,"ok":false}|FAIL loop 5|0' \
	    'vacuous-only|{"schema":"uvm-owner-race/1","loop":4,"what":"w","iterations_a":2,"iterations_b":9,"open_failed":7,"failed":false,"vacuous":true,"ok":false}|RE-RUN loop 4|1' \
	    'failed-only|{"schema":"uvm-owner-race/1","loop":3,"what":"w","iterations_a":9,"iterations_b":9,"open_failed":0,"failed":true,"vacuous":false,"ok":false}|FAIL loop 3|0' \
	    'vacuous-b-zero|{"schema":"uvm-owner-race/1","loop":4,"what":"w","iterations_a":9,"iterations_b":0,"open_failed":0,"failed":false,"vacuous":true,"ok":false}|second side did no work|1' \
	    'vacuous-loop5|{"schema":"uvm-owner-race/1","loop":5,"what":"w","iterations_a":9,"iterations_b":0,"open_failed":0,"failed":false,"vacuous":true,"ok":false}|could not be exercised|1' \
	    'clean|{"schema":"uvm-owner-race/1","loop":1,"what":"w","iterations_a":9,"iterations_b":9,"open_failed":0,"failed":false,"vacuous":false,"ok":true}|NOTHING|0'; do
		name=${fx%%|*}; rest=${fx#*|}; row=${rest%%|*}; rest=${rest#*|}; want=${rest%%|*}; wantrerun=${rest#*|}
		printf '%s\n' "$row" > "$T/rrr.jsonl"
		( rerun=0; out=; say() { out="$out$*;"; }; fail() { out="${out}FAIL $*;"; }
		  . "$T/rrr.sh"; read_race_rows "$T/rrr.jsonl"
		  case $want in NOTHING) [ -z "$out" ] || echo "fixture $name: said '$out'" ;; *) case $out in *"$want"*) ;; *) echo "fixture $name: said '$out', wanted $want" ;; esac ;; esac
		  [ "$rerun" = "$wantrerun" ] || echo "fixture $name: rerun $rerun, wanted $wantrerun"
		  case $name in failed-and-vacuous) case $out in *RE-RUN*) echo "fixture $name: a failed loop was read as RE-RUN" ;; esac ;; esac )
	done
	# the validation setting (RmValidateClientData) is read as a number, in the kenv and the sysctl form; a source that
	# cannot be read is RE-RUN, never "default".  Fixture: name|capture (printf format)|FAIL, NOFAIL or RERUN
	sed -n '/^# BEGIN validation_override/,/^# END validation_override/p' "$1" > "$T/vo.sh"
	[ -s "$T/vo.sh" ] || { echo "the boot script has no validation_override function"; return; }
	for fx in "all-2|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0x2\"\\nsysctl exit 0\\n|FAIL:ALL" \
	    "handle-0x20|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0x20\"\\nsysctl exit 0\\n|FAIL:HANDLE" \
	    "strict-0x80|kenv exit 0\\nsysctl exit 0\\nhw.nvidia.registry.dwords: RmValidateClientData=0x80\\n|FAIL:STRICT_CLIENT" \
	    "decimal-128|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"rmvalidateclientdata=128;RmFoo=0\"\\nsysctl exit 0\\n|FAIL:STRICT_CLIENT" \
	    "perkey-kenv|kenv exit 0\\nhw.nvidia.registry.RmValidateClientData=\"0x2\"\\nsysctl exit 0\\n|FAIL:ALL" \
	    "perkey-sysctl|kenv exit 0\\nsysctl exit 0\\nhw.nvidia.registry.RmValidateClientData: 2\\n|FAIL:ALL" \
	    "octal-0200|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0200\"\\nsysctl exit 0\\n|FAIL:STRICT_CLIENT" \
	    "octal-010-is-8-on|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=010\"\\nsysctl exit 0\\n|NOFAIL" \
	    "zero-default|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0x0\"\\nsysctl exit 0\\n|NOFAIL" \
	    "0x11-on|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0x11\"\\nsysctl exit 0\\n|NOFAIL" \
	    "1-on|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=1\"\\nsysctl exit 0\\n|NOFAIL" \
	    "handle-0x30-on|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0x30\"\\nsysctl exit 0\\n|NOFAIL" \
	    "strict-0xC0-on|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0xC0\"\\nsysctl exit 0\\n|NOFAIL" \
	    "all-3-on|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=3\"\\nsysctl exit 0\\n|NOFAIL" \
	    "octal-0001-on|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0001\"\\nsysctl exit 0\\n|NOFAIL" \
	    "absent|kenv exit 0\\nsysctl exit 0\\n|NOFAIL" \
	    "old-name-is-not-the-key|kenv exit 0\\nhw.nvidia.registry.RmClientDataValidation=\"0\"\\nsysctl exit 0\\n|NOFAIL" \
	    "longer-name-not-the-key|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"XRmValidateClientData=0x2\"\\nsysctl exit 0\\n|NOFAIL" \
	    "name-with-suffix-not-the-key|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientDataFoo=0x2\"\\nsysctl exit 0\\n|NOFAIL" \
	    "sysctl-node-missing|kenv exit 0\\nsysctl: unknown oid 'hw.nvidia.registry'\\nsysctl exit 1\\n|RERUN:sysctl hw.nvidia.registry failed" \
	    "kenv-failed|kenv exit 1\\nsysctl exit 0\\n|RERUN:kenv failed" \
	    "empty-capture||RERUN:vo.txt" \
	    "key-without-value|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=\"\\nsysctl exit 0\\n|RERUN" \
	    "hex-no-digits|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0x\"\\nsysctl exit 0\\n|RERUN" \
	    "hex-garbage|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0xZZ\"\\nsysctl exit 0\\n|RERUN" \
	    "trailing-garbage|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=2abc\"\\nsysctl exit 0\\n|RERUN" \
	    "wide-hex|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0x10000000000000002\"\\nsysctl exit 0\\n|RERUN" \
	    "wide-decimal|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=99999999999999999999\"\\nsysctl exit 0\\n|RERUN" \
	    "over-32-bits|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=4294967296\"\\nsysctl exit 0\\n|RERUN" \
	    "octal-028-not-a-number|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=028\"\\nsysctl exit 0\\n|RERUN:correct it" \
	    "octal-099-not-a-number|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=099\"\\nsysctl exit 0\\n|RERUN" \
	    "hex-upper-X-0X80|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0X80\"\\nsysctl exit 0\\n|FAIL:STRICT_CLIENT" \
	    "sysctl-missing-kenv-off|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0x2\"\\nsysctl: unknown oid 'hw.nvidia.registry'\\nsysctl exit 1\\n|FAIL:ALL" \
	    "kenv-failed-sysctl-off|kenv exit 1\\nsysctl exit 0\\nhw.nvidia.registry.dwords: RmValidateClientData=0x2\\n|FAIL:ALL" \
	    "colon-glued|kenv exit 0\\nsysctl exit 0\\nhw.nvidia.registry.dwords:RmValidateClientData=0x2\\n|FAIL:ALL" \
	    "equals-glued|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=RmValidateClientData=0x80\\nsysctl exit 0\\n|FAIL:STRICT_CLIENT" \
	    "per-key-remedy|kenv exit 0\\nhw.nvidia.registry.RmValidateClientData=\"0x2\"\\nsysctl exit 0\\n|FAIL:ALL:remove hw.nvidia.registry.RmValidateClientData from the loader tunables" \
	    "dwords-remedy|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0x2\"\\nsysctl exit 0\\n|FAIL:ALL:from RegistryDwords" \
	    "grep-error|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0x2\"\\nsysctl exit 0\\n|RERUN:run again" \
	    "zero-plain|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0\"\\nsysctl exit 0\\n|NOFAIL" \
	    "octal-020000000002-is-2-pow-31-plus-2|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=020000000002\"\\nsysctl exit 0\\n|FAIL:ALL" \
	    "octal-020000000000-pow-31-on|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=020000000000\"\\nsysctl exit 0\\n|NOFAIL" \
	    "octal-040000000000-over-32-bits|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=040000000000\"\\nsysctl exit 0\\n|RERUN" \
	    "hex-padded-0x000000002|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0x000000002\"\\nsysctl exit 0\\n|FAIL:ALL" \
	    "sysctl-dwords-remedy|kenv exit 0\\nsysctl exit 0\\nhw.nvidia.registry.dwords: RmValidateClientData=0x2\\n|FAIL:ALL:from RegistryDwords" \
	    "nul-in-capture|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0x2\"\\n\\000\\nsysctl exit 0\\n|FAIL:ALL" \
	    "inner-grep-error|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0x2\"\\nsysctl exit 0\\n|RERUN" \
	    "unread-reason-with-unnumbered|kenv exit 1\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=\"\\nsysctl exit 0\\n|RERUN:kenv failed" \
	    "unread-reason-noted-on-fail|kenv exit 1\\nsysctl exit 0\\nhw.nvidia.registry.dwords: RmValidateClientData=0x2\\n|FAIL:ALL:note: kenv failed" \
	    "kenv-failed-bad-number|kenv exit 1\\nsysctl exit 0\\nhw.nvidia.registry.dwords: RmValidateClientData=028\\n|RERUN:kenv failed" \
	    "octal-037777777776-is-0xFFFFFFFE|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=037777777776\"\\nsysctl exit 0\\n|FAIL:ALL" \
	    "fail-beats-ok|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=0x1\"\\nsysctl exit 0\\nhw.nvidia.registry.dwords: RmValidateClientData=0x80\\n|FAIL:STRICT_CLIENT" \
	    "fail-beats-unreadable|kenv exit 0\\nhw.nvidia.registry.RegistryDwords=\"RmValidateClientData=\"\\nsysctl exit 0\\nhw.nvidia.registry.dwords: RmValidateClientData=0x2\\n|FAIL:ALL"; do
		name=${fx%%|*}; rest=${fx#*|}; cap=${rest%|*}; want=${rest##*|}
		printf "$cap" > "$T/vo.txt"
		( out=; rerun=0; say() { out="$out$*;"; }; fail() { out="${out}FAIL $*;"; }
		  . "$T/vo.sh"
		  if [ "$name" = grep-error ]; then grep() { case "$*" in *-aEi\ *) return 2 ;; esac; command grep "$@"; }; fi
		  if [ "$name" = inner-grep-error ]; then grep() { case "$*" in *-aEio*) return 2 ;; esac; command grep "$@"; }; fi
		  validation_override "$T/vo.txt"
		  msg=; fld=; kind=${want%%:*}
		  case $want in *:*) fld=${want#*:}; case $fld in *:*) msg=${fld#*:}; fld=${fld%%:*} ;; *) [ "$kind" = RERUN ] && { msg=$fld; fld=; } ;; esac ;; esac
		  case $kind in
		  FAIL) case $out in *"field $fld)"*) ;; *) echo "validation fixture $name: said '$out', wanted FAIL in field $fld" ;; esac
		      case $out in FAIL*|*";FAIL"*) ;; *) echo "validation fixture $name: no FAIL: '$out'" ;; esac
		      case $out in *"ok   "*|*"RE-RUN"*) echo "validation fixture $name: a FAIL fixture also said ok or RE-RUN: '$out'" ;; esac
		      [ "$rerun" = 0 ] || echo "validation fixture $name: a FAIL also set RE-RUN: '$out'" ;;
		  RERUN) [ "$rerun" = 1 ] || echo "validation fixture $name: not RE-RUN: '$out'"
		      case $out in *FAIL*|*"ok   "*) echo "validation fixture $name: RE-RUN fixture also said '$out'" ;; esac ;;
		  *) case $out in *FAIL*) echo "validation fixture $name: failed wrongly: '$out'" ;; esac
		      [ "$rerun" = 0 ] || echo "validation fixture $name: wanted no RE-RUN: '$out'" ;;
		  esac
		  if [ -n "$msg" ]; then case $out in *"$msg"*) ;; *) echo "validation fixture $name: said '$out', wanted '$msg'" ;; esac; fi )
	done
}
if [ -z "$(boot_pins "$BOOT" "$INL/uvm_owner_probe.c")" ]; then echo "ok   the boot script: refusal field, row reading on fixtures, RE-RUN, validation, busy device"; else echo "FAIL boot script:"; boot_pins "$BOOT" "$INL/uvm_owner_probe.c"; rc=1; fi
boot_plant() {	# boot_plant <name> <sed>
	sed -e "$2" "$BOOT" > "$T/boot.mut"
	if cmp -s "$BOOT" "$T/boot.mut"; then echo "FAIL plant $1 changed nothing"; rc=1; return; fi
	if [ -z "$(boot_pins "$T/boot.mut" "$INL/uvm_owner_probe.c")" ]; then echo "FAIL plant $1 stays green"; rc=1; else echo "ok   plant $1 is red"; fi
}
boot_plant no-rerun-verdict 's/say "RE-RUN"/say "FAIL"/'
boot_plant no-busy-guard 's/another process holds \/dev\/nvidiactl/something/'
boot_plant validation-ignored 's/turns RM client validation off/note/'
boot_plant validation-never-off 's/then echo [A-Z_]*$/then :/'
boot_plant validation-all-missing 's/; then echo ALL$/; then :/'
boot_plant validation-handle-missing 's/; then echo HANDLE$/; then :/'
boot_plant validation-strict-missing 's/; then echo STRICT_CLIENT$/; then :/'
boot_plant validation-handle-mask-wrong 's/(\$1 \& 0x30) == 0x20/(\$1 \& 0x20) == 0x20/'
boot_plant validation-strict-mask-wrong 's/(\$1 \& 0xC0) == 0x80/(\$1 \& 0x80) == 0x80/'
boot_plant validation-zero-is-off 's/(\$1 \& 0x3) == 0x2 ))/(\$1 \& 0x3) == 0x2 || \$1 == 0 ))/'
boot_plant old-key-name 's/RmValidateClientData\[\[:space:\]\]\*/RmClientDataValidation[[:space:]]*/'
boot_plant unread-is-default '/^# BEGIN validation_override/,/^# END validation_override/s/rerun=1$/rerun=0/'
boot_plant exits-not-read 's/if \[ "\$vsrc" != 0 \]; then/if false; then/'
boot_plant kenv-exit-not-read 's/elif \[ "\$vkrc" != 0 \]; then/elif false; then/'
boot_plant range-unchecked 's/if \[ -n "\$vn" \] \&\& \[ "\$vn" -ge 0 \] \&\& \[ "\$vn" -le 4294967295 \]; then echo "\$vn"; fi/echo "$vn"/'
boot_plant octal-rejected 's/\^0\[0-7\]{0,40}\$/^0[0-7]{0,40}$_NEVER/'
boot_plant octal-read-as-decimal '/0\[0-7\]{0,40}/s/vn=\$((\$1))/vn=${1#0}/'
boot_plant grep-status-ignored 's/if \[ "\$vgrc" -gt 1 \]; then/if false; then/'
boot_plant fail-hidden-by-unread 's/\[ "\$vbad" = 0 \] || return 0/[ -z "$vunread" ] || return 0/'
boot_plant per-key-remedy-lost 's/\*registrydwords\*|\*registry.dwords\*) vwhere=/*XX) vwhere=/'
boot_plant glued-boundary-kept 's/s\/\^\[\^A-Za-z\]\/\/; //'
boot_plant name-boundary-dropped 's/(\^|\[\^A-Za-z0-9_\])RmValidateClientData/RmValidateClientData/'
boot_plant rerun-set-on-fail 's/^				vbad=1$/				vbad=1; rerun=1/'
boot_plant unread-invariant-dropped 's/if \[ "\$vgrc" = 0 \] \&\& \[ "\$vfound" = 0 \]; then/if false; then/'
boot_plant binary-capture-skipped 's/grep -aEi "\$vtok"/grep -Ei "$vtok"/'
boot_plant remedy-case-sensitive 's/vlow=\$(printf .%s. "\$vwhole" | tr .A-Z. .a-z.)/vlow=$vwhole/'
boot_plant unread-note-dropped 's/say "     note: \$vunread"/:/'
boot_plant loop5-cause-generic 's/could not be exercised/did no work/'
boot_plant failed-arm-dead 's/"failed":true/"failed":nope/'
boot_plant stale-busy-check 's/fstat.race/fstat.before/g'
boot_plant vacuous-says-fail 's/say "RE-RUN loop/fail "loop/'
sed -e 's/\\"refusal\\"/\\"refused_x\\"/' "$INL/uvm_owner_probe.c" > "$T/probe.mut3"
if [ -z "$(boot_pins "$BOOT" "$T/probe.mut3")" ]; then echo "FAIL plant probe-no-refusal-field stays green"; rc=1; else echo "ok   plant probe-no-refusal-field is red"; fi

# the version pins the man page promises: a live MODULE_DEPEND on exactly version 2 (uvm_main.c; nvidia.ko's MODULE_VERSION is pinned in nvidia-gb10-freebsd tests/client_owner_test.sh)
mkdir -p "$T/p-depend-1"; pin_flat_or_die "$REPO/sys" "$T/p-depend-1/"
sed -e 's/MODULE_DEPEND(nvidia_uvm, nvidia, 2, 2, 2);/MODULE_DEPEND(nvidia_uvm, nvidia, 1, 1, 1);/' "$FLAT/uvm_main.c" > "$T/p-depend-1/uvm_main.c"
if cmp -s "$FLAT/uvm_main.c" "$T/p-depend-1/uvm_main.c"; then echo "FAIL plant module-depend-version-1 changed nothing"; rc=1
elif [ -z "$(check_tree "$T/p-depend-1")" ]; then echo "FAIL plant module-depend-version-1 stays green"; rc=1; else echo "ok   plant module-depend-version-1 is red"; fi

# the man page says what a load failure looks like against an older nvidia.ko
if grep -qF 'mismatched dependency' "$REPO/man/nvidia-uvm.4" && grep -qF 'symbol nvUvmInterfaceClientHold undefined' "$REPO/man/nvidia-uvm.4"; then echo "ok   the man page names both load failures"; else echo "FAIL the man page lacks the mismatched dependency or the undefined symbol"; rc=1; fi
# the nvidia side of the version pin, when that repository is at hand (NVIDIA_GB10_REPO, or the default work tree)
NVREPO=${NVIDIA_GB10_REPO:-$WORK/nvidia-gb10-freebsd}
if [ -f "$NVREPO/patches/patch-zz-nvidia_client_owner_version_pci.c" ]; then
	if grep -qF '+MODULE_VERSION(nvidia, 2);' "$NVREPO/patches/patch-zz-nvidia_client_owner_version_pci.c"; then echo "ok   nvidia.ko is module version 2 ($NVREPO)"; else echo "FAIL $NVREPO does not make nvidia.ko module version 2"; rc=1; fi
else
	echo "note nvidia-gb10-freebsd not found at $NVREPO (set NVIDIA_GB10_REPO): the nvidia.ko version pin is checked by that repository's tests/client_owner_test.sh"
fi

# the rule itself: the pure test must go red on a weakened rule
model_plant() {	# model_plant <name> <sed>
	mkdir -p "$T/m-$1/nvidia/ioctl"
	sed -e "$2" "$FLAT/uvm_client_owner.h" > "$T/m-$1/nvidia/ioctl/uvm_client_owner.h"
	if cmp -s "$FLAT/uvm_client_owner.h" "$T/m-$1/nvidia/ioctl/uvm_client_owner.h"; then echo "FAIL plant $1 did not change the header"; rc=1; return; fi
	if ! cc -std=c11 -Wall -Wextra -I "$T/m-$1" -I "$REPO/sys" -o "$T/m-$1/t" "$REPO/tests/unit/client_owner_test.c" 2>"$T/m-$1/err"; then
		echo "FAIL plant $1 does not compile: $(head -3 "$T/m-$1/err")"; rc=1; return
	fi
	if "$T/m-$1/t" >/dev/null 2>&1; then echo "FAIL plant $1 stays green"; rc=1; else echo "ok   plant $1 is red"; fi
}
model_plant verdict-ignores-owner 's/return (owner_status == NV_OK ? NV_OK : NV_ERR_INSUFFICIENT_PERMISSIONS);/return (NV_OK);/'
model_plant verdict-ignores-fget 's/if (fget_error != 0)/if (0)/'
model_plant never-needed 's/return (hClient != 0 || hSmcPartRef != 0);/return (false);/'
model_plant others-unchecked 's/^\treturn (true);/\treturn (false);/'
# the options of the probe and the race loops (Track #2363): -g (the group of the RM nodes) and -t are one rule, a whole
# decimal number inside a range (tests/ioctl/uvm_owner_args.h); gid 0 (the root group) is refused like uid 0; the groups,
# then the gid, then the uid are dropped, in that order.  Every refusal must come from the option parser, before anything
# else runs and before any device is touched: the race gets a loop number that does not exist, the probe uid 0.
gid_prog() {	# gid_prog <dir>: builds the probe and the race loops from the copies in <dir>
	cc -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -I "$1" -I "$REPO/sys" -o "$1/probe" "$1/uvm_owner_probe.c" 2> "$1/err" &&
	    cc -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -I "$1" -I "$REPO/sys" -o "$1/race" "$1/uvm_owner_race.c" -lpthread 2>> "$1/err"
}
# the group the dropped users take: the one given with -g, or their own uid.  The rule is cut out of the header
# and run on rows, so a mutation that made the fallback the root group (0, wheel: the group that owns /dev/mem)
# is caught by the rule itself and not by the text around it.
gid_rule() {	# gid_rule <header>: prints one line per problem
	pin_strip "$1" > "$T/args.stripped"
	awk '/^uvm_owner_take_gid\(/ { print "static gid_t"; p = 1 } p { print } p && /^}/ { exit }' "$T/args.stripped" > "$T/gid.fn"
	[ -s "$T/gid.fn" ] || { echo "the header has no uvm_owner_take_gid: the group of the users is not decided in one place"; return; }
	{ cat <<'CEOF'
#include <sys/types.h>
#include <stdio.h>
CEOF
	  cat "$T/gid.fn"
	  cat <<'CEOF'
#define	ROW(g, u, want) do { gid_t got = uvm_owner_take_gid(g, u); if (got != (gid_t)want) { printf("the group of uid %u is %u, wanted %u\n", u, (unsigned)got, (unsigned)want); bad = 1; } } while (0)
int main(void)
{
	int bad = 0;

	ROW(-1, 65534, 65534); ROW(-1, 65533, 65533); ROW(-1, 60001, 60001); ROW(44, 65534, 44); ROW(1, 65533, 1);
	return (bad);
}
CEOF
	} > "$T/gid.c"
	if ! cc -std=c11 -Wall -Wextra -Werror -o "$T/gid" "$T/gid.c" 2> "$T/gid.err"; then
		echo "the group rule does not compile as cut out: $(head -1 "$T/gid.err")"
		return
	fi
	if ! "$T/gid" > "$T/gid.out" 2>&1; then echo "the group rule: $(head -2 "$T/gid.out" | tr '\n' ' ')"; fi
}
gid_checks() {	# gid_checks <dir>: prints one line per check that fails; nothing when all pass
	_d=$1
	for _v in '' -1 0 abc 12abc 4294967296 99999999999999999999 ' 5' +5 0x10; do
		_rc=0; "$_d/probe" -n -g "$_v" -a 1 -b 2 > "$_d/o" 2> "$_d/e" || _rc=$?
		[ "$_rc" = 2 ] && grep -q "not a usable gid: '$_v'" "$_d/e" && [ ! -s "$_d/o" ] || echo "the probe does not refuse -g '$_v' on its own (exit $_rc)"
		_rc=0; "$_d/race" -g "$_v" 99 > "$_d/o" 2> "$_d/e" || _rc=$?
		[ "$_rc" = 2 ] && grep -q "not a usable gid: '$_v'" "$_d/e" && [ ! -s "$_d/o" ] && ! grep -q 'unknown loop' "$_d/e" || echo "the race loops do not refuse -g '$_v' before anything else (exit $_rc)"
	done
	for _v in '' -1 0 10abc 0x10 ' 5' 86401 99999999999999999999; do
		_rc=0; "$_d/race" -t "$_v" 99 > "$_d/o" 2> "$_d/e" || _rc=$?
		[ "$_rc" = 2 ] && grep -q "not a usable -t: '$_v'" "$_d/e" && [ ! -s "$_d/o" ] && ! grep -q 'unknown loop' "$_d/e" || echo "the race loops do not refuse -t '$_v' (exit $_rc)"
	done
	_rc=0; "$_d/race" -g 1 -t 5 99 > "$_d/o" 2> "$_d/e" || _rc=$?
	{ [ "$_rc" = 2 ] && grep -q 'unknown loop' "$_d/e" && ! grep -q 'not a usable' "$_d/e"; } || echo "the race loops refuse a valid -g 1 -t 5 (exit $_rc)"
	# -a and -b are the same rule: from 1 to 4294967294.  0 is root, and 4294967295 is (uid_t)-1, which setuid takes for
	# "no change" and which, as the fallback group, would read as the gid of -1.  The parser refuses them before the
	# probe asks to be root, so this runs for any user.
	for _v in '' 0 abc 4294967295 4294967296 -1 ' 5' 0x10; do
		for _o in -a -b; do
			_rc=0; "$_d/probe" -n "$_o" "$_v" > "$_d/o" 2> "$_d/e" || _rc=$?
			[ "$_rc" = 2 ] && grep -q "not a usable uid: '$_v'" "$_d/e" && [ ! -s "$_d/o" ] || echo "the probe does not refuse $_o '$_v' on its own (exit $_rc)"
		done
	done
	# the largest usable uid, twice: the parser takes both, and the probe then stops at "must differ", before it asks to
	# be root, so no probe work runs here even as root (a valid pair would go on to open the RM node)
	_rc=0; "$_d/probe" -n -j -a 4294967294 -b 4294967294 > "$_d/o" 2> "$_d/e" || _rc=$?
	{ [ "$_rc" = 2 ] && grep -q 'must differ' "$_d/e" && ! grep -q 'not a usable uid' "$_d/e"; } || echo "the probe refuses the largest usable uid, 4294967294 (exit $_rc)"
	# the two users are compared as numbers: 5 and 05 are one user, and so are an option and the default of the other
	for _pair in "-a 5 -b 5" "-a 5 -b 05" "-a 005 -b 5" "-a 65533" "-b 65534"; do
		_rc=0; "$_d/probe" -n -j $_pair > "$_d/o" 2> "$_d/e" || _rc=$?
		{ [ "$_rc" = 2 ] && grep -q 'must differ' "$_d/e" && grep -q 'defaults are -a 65534 and -b 65533' "$_d/e" && [ ! -s "$_d/o" ]; } || echo "the probe does not refuse the one user twice, and say what the defaults are: $_pair (exit $_rc)"
	done
	# -n checks the options and stops before anything is opened, so it is safe for any user, root included: a valid
	# set of options is accepted with no output and exit 0
	_rc=0; "$_d/probe" -n -g 1 -a 1 -b 2 > "$_d/o" 2> "$_d/e" || _rc=$?
	{ [ "$_rc" = 0 ] && [ ! -s "$_d/o" ] && [ ! -s "$_d/e" ]; } || echo "the probe does not accept the valid options -g 1 -a 1 -b 2 with -n (exit $_rc)"
	# the largest gid is inside the range: the race must not refuse it (the message of this check used to be
	# the other way round, so a refusal there was read as a pass)
	_rc=0; "$_d/race" -g 4294967294 99 > "$_d/o" 2> "$_d/e" || _rc=$?
	! grep -q 'not a usable gid' "$_d/e" || echo "the race loops refuse the largest gid, 4294967294, which is inside the range"
	# the group the dropped users take is decided in one place, and that place never names the root group
	gid_rule "$_d/uvm_owner_args.h"
	grep -qF 'uvm_owner_take_gid(access_gid, (unsigned)u)' "$_d/uvm_owner_probe.c" || echo "the probe does not take the group with the shared rule"
	grep -qF 'uvm_owner_take_gid(access_gid, uid)' "$_d/uvm_owner_race.c" || echo "the race loops do not take the group with the shared rule"
	grep -q 'if (setgroups(0, NULL) != 0 || setgid([^;]*) != 0 || setuid(u) != 0) {' "$_d/uvm_owner_probe.c" || echo "the probe does not drop the groups, then the gid, then the uid, in that order"
	grep -q 'if (setgroups(0, NULL) != 0 || setgid(gid) != 0 || setuid(uid) != 0) {' "$_d/uvm_owner_race.c" || echo "the race loops do not drop the groups, then the gid, then the uid, in that order"
	return 0
}
GD=$T/gid-ok
mkdir "$GD" && cp "$REPO/tests/ioctl/uvm_owner_args.h" "$INL/uvm_owner_probe.c" "$INL/uvm_owner_race.c" "$REPO/tests/ioctl/uvm_rm_client.h" "$GD/"
if ! gid_prog "$GD"; then echo "FAIL the probe or the race loops do not build with -Wall -Wextra -Werror: $(head -3 "$GD/err")"; rc=1
elif [ -z "$(gid_checks "$GD")" ]; then echo "ok   -g and -t: empty, negative, junk, gid 0 and out-of-range values are refused by the parser; a valid one is not; the drop order is pinned"
else echo "FAIL the -g and -t options:"; gid_checks "$GD"; rc=1; fi
gid_plant() {	# gid_plant <name> <file> <sed> [<text the report must hold>]
	_p=$T/gid-$1
	mkdir "$_p" && cp "$REPO/tests/ioctl/uvm_owner_args.h" "$INL/uvm_owner_probe.c" "$INL/uvm_owner_race.c" "$REPO/tests/ioctl/uvm_rm_client.h" "$_p/"
	if [ -f "$INL/$2" ]; then _src=$INL/$2; else _src=$REPO/tests/ioctl/$2; fi
	sed -e "$3" "$_src" > "$_p/$2"
	if cmp -s "$_src" "$_p/$2"; then echo "FAIL plant $1 changed nothing"; rc=1; return; fi
	if ! gid_prog "$_p"; then echo "FAIL plant $1 does not build: $(head -3 "$_p/err")"; rc=1; return; fi
	_r=$(gid_checks "$_p")
	if [ -z "$_r" ]; then echo "FAIL plant $1 stays green"; rc=1
	elif [ -n "${4:-}" ] && ! printf '%s\n' "$_r" | grep -qF -- "$4"; then echo "FAIL plant $1 is red, but not on the row it is for ($4)"; rc=1
	else echo "ok   plant $1 is red"; fi
}
gid_plant args-accept-non-digit uvm_owner_args.h 's/!isdigit((unsigned char)\*arg)/0/'
# the empty string on its own: with the digits-only guard and the lower bound both gone, "" parses as 0 and
# is accepted; the plant must be red on the -g '' row itself, not on the -1 or 0 rows it also opens
gid_plant args-accept-empty uvm_owner_args.h 's/!isdigit((unsigned char)\*arg)/0/; s/ || v < lo/ || (v < lo \&\& 0)/' "-g ''"
gid_plant args-accept-zero uvm_owner_args.h 's/ || v < lo/ || (v < lo \&\& 0)/'
gid_plant args-no-upper-bound uvm_owner_args.h 's/ || v > hi/ || (v > hi \&\& 0)/'
gid_plant args-uid-max-unbounded uvm_owner_args.h 's/define	UVM_OWNER_UID_MAX	0xFFFFFFFELL/define	UVM_OWNER_UID_MAX	0xFFFFFFFFLL/' "-a '4294967295'"
gid_plant probe-uid-literal-bound uvm_owner_probe.c 's/UVM_OWNER_UID_MAX, &v/4294967295LL, \&v/' "-a '4294967295'"
gid_plant probe-uid-zero-ok uvm_owner_args.h 's/define	UVM_OWNER_UID_MIN	1LL/define	UVM_OWNER_UID_MIN	0LL/' "-a '0'"
gid_plant probe-uid-parsed-late uvm_owner_probe.c 's/if (parse_uid(optarg, c == .a. ? &ua : &ub) != 0)/if (parse_uid("1", \&ua) != 0 \&\& 0)/' "-a '0'"
gid_plant probe-compares-words uvm_owner_probe.c 's/if (ua == ub) {/if (0) {/' "-a 5 -b 05"
gid_plant probe-no-default-compare uvm_owner_probe.c 's/if (ua == ub) {/if (ua == ub \&\& optind > 99) {/' "-a 65533"
gid_plant args-gid-zero-ok uvm_owner_args.h 's/define	UVM_OWNER_GID_MIN	1LL/define	UVM_OWNER_GID_MIN	0LL/'
gid_plant probe-continues-after-bad-gid uvm_owner_probe.c '/parse_gid(optarg) != 0/{n;s/return (2);/(void)0;/;}'
gid_plant race-continues-after-bad-gid uvm_owner_race.c '/not a usable gid/{n;s/return (-1);/(void)0;/;}'
gid_plant race-continues-after-bad-t uvm_owner_race.c '/not a usable -t/{n;s/return (-1);/(void)0;/;}'
gid_plant probe-setuid-before-setgid uvm_owner_probe.c 's/setgid(\(.*\)) != 0 || setuid(u) != 0/setuid(u) != 0 || setgid(\1) != 0/'
gid_plant race-setuid-before-setgid uvm_owner_race.c 's/setgid(gid) != 0 || setuid(uid) != 0/setuid(uid) != 0 || setgid(gid) != 0/'
gid_plant probe-keeps-groups uvm_owner_probe.c 's/setgroups(0, NULL) != 0 || //'
# the users must never land in the root group (0, wheel: the group that owns /dev/mem and /dev/kmem).  The
# fallback of the group rule is the uid of the user, never 0: a mutation that made it 0 puts both test users
# in wheel, and the group rule, run on rows, says so.
gid_plant args-fallback-root-group uvm_owner_args.h 's/return ((gid_t)uid);/return ((gid_t)(uid \&\& 0));/'
gid_plant probe-always-root-group uvm_owner_probe.c 's/uvm_owner_take_gid(access_gid, (unsigned)u)/uvm_owner_take_gid(0, (unsigned)u)/'
gid_plant race-always-root-group uvm_owner_race.c 's/uvm_owner_take_gid(access_gid, uid)/uvm_owner_take_gid(0, uid)/'

# the group of the RM nodes (Track #2363): the callers of the probe and the race loops must read the group of the
# live node and pass it with -g.  A caller that stops passing it leaves the dropped test users outside the group
# of /dev/nvidiactl, and they cannot attach: the 2026-12-03 boot failure comes back without a word.
#   - the boot script (the root-at-boot path): the probe and the race loops
#   - the stress script (the lifetime path): the race loops
#   - the kit: it runs the boot script, which is the path that passes the group
# and the rule the callers share (tests/ioctl/rm_group.sh) refuses the root group (0, wheel), so the test users
# never land in the group that owns /dev/mem and /dev/kmem.
BOOT=$REPO/tests/ioctl/run_owner_boot.sh
STRESS=$REPO/tests/stress/uvm_stress.sh
KITRC=$REPO/tests/ioctl/testboot/nvidia_client_owner_testboot
GUARD=$REPO/tests/ioctl/rm_group.sh

cmd_line() {	# cmd_line <script> <text>: the line of the script that holds the text
	grep -m1 -F -- "$2" "$1" 2>/dev/null || true
}

group_checks() {	# group_checks <rule file> [<header>]: prints one line per problem
	# the range of the rule is the range of the probe: read from the header, and tried one below, on, and one above
	_lo=$(sed -n 's/^#define[[:space:]]*UVM_OWNER_GID_MIN[[:space:]]*\([0-9]*\)LL.*/\1/p' "${2:-$REPO/tests/ioctl/uvm_owner_args.h}")
	_hx=$(sed -n 's/^#define[[:space:]]*UVM_OWNER_GID_MAX[[:space:]]*\(0x[0-9A-Fa-f]*\)LL.*/\1/p' "${2:-$REPO/tests/ioctl/uvm_owner_args.h}")
	_hi=$(printf '%d' "$_hx" 2>/dev/null)
	case "$_lo$_hi" in ''|*[!0-9]*) echo "the header gives no usable gid range (min '$_lo', max '$_hx')"; return ;; esac
	( . "$1"
	  rm_group_ok $((_lo - 1)) && echo "the rule accepts $((_lo - 1)), one below the range of the probe"
	  rm_group_ok "$_lo" || echo "the rule refuses $_lo, the smallest gid of the probe"
	  rm_group_ok "$_hi" || echo "the rule refuses $_hi, the largest gid of the probe"
	  rm_group_ok $((_hi + 1)) && echo "the rule accepts $((_hi + 1)), one above the range of the probe"
	  rm_group_ok 0 && echo "the rule lets the test users take the root group (0)"
	  rm_group_ok 00 && echo "the rule lets the test users take the root group written 00"
	  rm_group_ok 000 && echo "the rule lets the test users take the root group written 000"
	  rm_group_ok 44 || echo "the rule refuses a group the test users may take"
	  rm_group_ok 4294967294 || echo "the rule refuses the largest gid"
	  rm_group_ok 4294967295 && echo "the rule accepts 4294967295, which the probe refuses (the gid of -1)"
	  rm_group_ok '' && echo "the rule accepts an empty group"
	  rm_group_ok abc && echo "the rule accepts a group that is not a number"
	  # rm_node_group is what the callers run: it reads the node with stat(1), and must ask the same rule
	  for _g in 0 00 abc '' 4294967295; do
		stat() { printf '%s\n' "$_g"; }
		_o=$(rm_node_group /dev/nvidiactl 2>"$T/rg.err") && echo "rm_node_group accepts the node group '$_g'"
		[ -z "$_o" ] || echo "rm_node_group prints '$_o' for the node group '$_g'"
		grep -qF 'devfs' "$T/rg.err" || echo "rm_node_group does not say what to do about the node group '$_g'"
	  done
	  stat() { printf '44\n'; }
	  [ "$(rm_node_group /dev/nvidiactl 2>/dev/null)" = 44 ] || echo "rm_node_group does not print a node group the test users may take"
	  stat() { return 1; }
	  _o=$(rm_node_group /dev/nvidiactl 2>"$T/rg.err") && echo "rm_node_group accepts a node it cannot read"
	  grep -qF 'nvidia.ko' "$T/rg.err" || echo "rm_node_group does not point an unreadable node at nvidia.ko"
	  grep -qF '/dev/nvidiactl' "$T/rg.err" || echo "rm_node_group does not name the node it cannot read"
	  ! grep -qiF 'devfs' "$T/rg.err" || echo "rm_node_group gives the devfs advice for a node it cannot read" )
}
if [ -z "$(group_checks "$GUARD")" ]; then
	echo "ok   the rule of the RM node group: the root group (0) is refused, a group the test users may take is not"
else
	echo "FAIL the rule of the RM node group:"; group_checks "$GUARD"; rc=1
fi

boot_group_pins() {	# boot_group_pins <script>: prints one line per problem
	grep -qF 'rm_group.sh' "$1" || echo "the boot script does not use the rule of the RM node group"
	grep -qF 'rm_node_group /dev/nvidiactl' "$1" || echo "the boot script does not read the group of the live RM node"
	_pl=$(cmd_line "$1" '"$T/probe" -j')
	case "$_pl" in
	*'-g "$NODE_GID"'*) ;;
	*) echo "the boot script does not pass the group of the node to the probe (-g)" ;;
	esac
	_pl=$(cmd_line "$1" '"$T/race" -j')
	case "$_pl" in
	*'-g "$NODE_GID"'*) ;;
	*) echo "the boot script does not pass the group of the node to the race loops (-g)" ;;
	esac
}
stress_group_pins() {	# stress_group_pins <script>: prints one line per problem
	grep -qF 'rm_group.sh' "$1" || echo "the stress script does not use the rule of the RM node group"
	grep -qF 'rm_node_group /dev/nvidiactl' "$1" || echo "the stress script does not read the group of the live RM node"
	_pl=$(cmd_line "$1" 'uvm_owner_race" -j')
	case "$_pl" in
	*'-g "$NODE_GID"'*) ;;
	*) echo "the stress script does not pass the group of the node to the race loops (-g)" ;;
	esac
}
kit_group_pins() {	# kit_group_pins <script>: prints one line per problem
	grep -qF '/tests/ioctl/run_owner_boot.sh"' "$1" || echo "the kit does not run the boot script, which is the path that passes the group"
}
if [ -z "$(boot_group_pins "$BOOT")" ]; then echo "ok   the boot script: the group of the live node reaches the probe and the race loops"; else echo "FAIL the boot script and the group:"; boot_group_pins "$BOOT"; rc=1; fi
if [ -z "$(stress_group_pins "$STRESS")" ]; then echo "ok   the stress script: the group of the live node reaches the race loops"; else echo "FAIL the stress script and the group:"; stress_group_pins "$STRESS"; rc=1; fi
if [ -z "$(kit_group_pins "$KITRC")" ]; then echo "ok   the kit: it runs the boot script, the path that passes the group"; else echo "FAIL the kit and the group:"; kit_group_pins "$KITRC"; rc=1; fi

caller_plant() {	# caller_plant <name> <pin function> <script> <sed>
	sed -e "$4" "$3" > "$T/caller.mut"
	if cmp -s "$3" "$T/caller.mut"; then echo "FAIL plant $1 changed nothing"; rc=1; return; fi
	if [ -z "$("$2" "$T/caller.mut")" ]; then echo "FAIL plant $1 stays green"; rc=1; else echo "ok   plant $1 is red"; fi
}
caller_plant boot-probe-no-g boot_group_pins "$BOOT" '/"\$T\/probe" -j/ s/ \${NODE_GID:+-g "\$NODE_GID"}//'
caller_plant boot-race-no-g boot_group_pins "$BOOT" '/"\$T\/race" -j/ s/ \${NODE_GID:+-g "\$NODE_GID"}//'
caller_plant boot-no-live-group boot_group_pins "$BOOT" 's|NODE_GID=.*rm_node_group.*|NODE_GID=44|'
caller_plant stress-no-g stress_group_pins "$STRESS" '/uvm_owner_race" -j/ s/ \${NODE_GID:+-g "\$NODE_GID"}//'
caller_plant stress-no-live-group stress_group_pins "$STRESS" 's|NODE_GID=.*rm_node_group.*|NODE_GID=44|'
caller_plant kit-no-boot-script kit_group_pins "$KITRC" 's|/tests/ioctl/run_owner_boot.sh"|/tests/ioctl/run_owner_boot.sh.disabled"|'
group_plant() {	# group_plant <name> <sed>
	sed -e "$2" "$GUARD" > "$T/group.mut"
	if cmp -s "$GUARD" "$T/group.mut"; then echo "FAIL plant $1 changed nothing"; rc=1; return; fi
	if [ -z "$(group_checks "$T/group.mut")" ]; then echo "FAIL plant $1 stays green"; rc=1; else echo "ok   plant $1 is red"; fi
}
# the range lives in the header too: a header that moves its bound must turn the rule red
sed -e 's/UVM_OWNER_GID_MAX\([[:space:]]*\)0xFFFFFFFELL/UVM_OWNER_GID_MAX\10xFFFFFFFDLL/' "$REPO/tests/ioctl/uvm_owner_args.h" > "$T/args.mut"
if cmp -s "$REPO/tests/ioctl/uvm_owner_args.h" "$T/args.mut"; then echo "FAIL plant header-moves-the-max changed nothing"; rc=1
elif [ -z "$(group_checks "$GUARD" "$T/args.mut")" ]; then echo "FAIL plant header-moves-the-max stays green"; rc=1; else echo "ok   plant header-moves-the-max is red"; fi
group_plant group-accepts-root-group 's/-ge 1 \]/-ge 0 ]/'
group_plant group-root-group-by-text 's/if \[ "\$1" -ge 1 \] 2>\/dev\/null \&\&/if [ "$1" != 0 ] \&\&/'
group_plant group-accepts-non-number 's/return 1 ;;/return 0 ;;/'
group_plant group-no-upper-bound 's/ \&\& \[ "\$1" -le 4294967294 \] 2>\/dev\/null//'
group_plant node-group-skips-the-rule 's/if ! rm_group_ok "\$_rg_gid"; then/if false; then/'
group_plant node-group-unreadable-gives-devfs 's/loaded?" >&2/loaded? give the RM nodes their own group, for example with devfs rules" >\&2/'
group_plant node-group-unusable-gives-no-advice 's/for example with devfs rules/for example with a rule/'
group_plant node-group-unreadable-no-module 's/is the RM module (nvidia.ko) loaded?/is it there?/'

# the ioctl suite must ask the shared rules (tests/ioctl/uvm_rm_node.h): a suite that decides for itself
# would blame the module again, and the row that needs the RM node would fail for a caller that is simply
# not in the node's group.  The row that needs no node stays unconditional.
IOCTLSUITE=$INL/uvm_ioctl_test.c
suite_pins() {	# suite_pins <source>: prints one line per problem
	grep -qF '#include "uvm_rm_node.h"' "$1" || echo "the ioctl suite does not include the rules of the RM node"
	grep -qF 'uvm_rm_node_verdict(err)' "$1" || echo "the ioctl suite does not ask the rule for the verdict"
	grep -qF 'uvm_rm_node_reason(reason, sizeof(reason), verdict, err, &node, getuid())' "$1" || echo "the ioctl suite does not ask the rule for the diagnosis"
	grep -qF 'uvm_rm_alloc_client(ctl, UVM_RM_CLASS_ROOT, &client, &status)' "$1" || echo "the ioctl suite does not use the shared RM client allocation"
	grep -qF 'uvm_rm_node_count(verdict, &fails, &skips)' "$1" || echo "the ioctl suite does not count the row it cannot run with the shared rule"
	grep -qF 'p2p.rmCtrlFd = -1;' "$1" || echo "the ioctl suite does not keep the row that needs no node unconditional"
}
if [ -z "$(suite_pins "$IOCTLSUITE")" ]; then echo "ok   the ioctl suite: the row that needs the RM node asks the shared rules, and the row that needs no node always runs"; else echo "FAIL the ioctl suite:"; suite_pins "$IOCTLSUITE"; rc=1; fi
suite_plant() {	# suite_plant <name> <sed>
	sed -e "$2" "$IOCTLSUITE" > "$T/suite.mut"
	if cmp -s "$IOCTLSUITE" "$T/suite.mut"; then echo "FAIL plant $1 changed nothing"; rc=1; return; fi
	if [ -z "$(suite_pins "$T/suite.mut")" ]; then echo "FAIL plant $1 stays green"; rc=1; else echo "ok   plant $1 is red"; fi
}
suite_plant suite-own-verdict 's/uvm_rm_node_verdict(err)/UVM_RM_NODE_RUN/'
suite_plant suite-own-diagnosis 's/uvm_rm_node_reason(reason, sizeof(reason), verdict, err, &node, getuid())/snprintf(reason, sizeof(reason), "no")/'
suite_plant suite-own-count 's/uvm_rm_node_count(verdict, &fails, &skips)/"SKIP"/'
# what the shared rules do is run, not read: the verdict and the count, on fixtures (tests/unit/rm_node_test.c)
node_plant() {	# node_plant <name> <sed>
	mkdir -p "$T/n-$1"
	sed -e "$2" "$REPO/tests/ioctl/uvm_rm_node.h" > "$T/n-$1/uvm_rm_node.h"
	if cmp -s "$REPO/tests/ioctl/uvm_rm_node.h" "$T/n-$1/uvm_rm_node.h"; then echo "FAIL plant $1 changed nothing"; rc=1; return; fi
	if ! cc -std=c11 -Wall -Wextra -I "$T/n-$1" -o "$T/n-$1/t" "$REPO/tests/unit/rm_node_test.c" 2>"$T/n-$1/err"; then
		echo "FAIL plant $1 does not build: $(head -3 "$T/n-$1/err")"; rc=1; return
	fi
	if "$T/n-$1/t" >/dev/null 2>&1; then echo "FAIL plant $1 stays green"; rc=1; else echo "ok   plant $1 is red"; fi
}
node_plant node-missing-skips 's/err == EACCES || err == EPERM/err == EACCES || err == EPERM || err == ENOENT/'
node_plant node-other-error-skips 's/^\treturn (UVM_RM_NODE_FAIL);/\treturn (UVM_RM_NODE_SKIP);/'
node_plant node-fail-counts-as-skip 's/(\*fails)++;/(*skips)++;/'
node_plant node-skip-counts-as-fail 's/^\t(\*skips)++;/\t(*fails)++;/'
node_plant node-skip-says-info 's/return ("SKIP");/return ("info");/'
node_plant node-no-group-hint 's/getent group %u; //'
exit $rc
