# JOURNAL (uvm-2272-uaf)

## 2026-11-20T07:26:40Z
- Picked up #2272; read brief, PROTOCOL. Audited uvm_main.c, uvm_mmap.c, uvm_va_space.c lifetime code and FreeBSD devfs/device_pager sources.
- Next: fix candidates C1 (sema pager ref race), C2 (unload vs pager dtor tail / TOCTOU), tests, stress script, panic doc.

## 2026-11-20T07:35:54Z
- Fixes written: C1 sema pager reference race (ctor owns the object's memory ref; mapper always drops its own), C2 unload under live module code (open_fds + pager_objs counters, unloading mark under uvm.lock, pm_lock barrier + pause, counter dropped last in every destructor; the managed pager dtor used to drop managed_objs before its sx_sunlock(pm_lock) on freed module data: matches x8=uvm+0, x6=deadc0de).
- Tests: tests/unit/unload_state_test.c, tests/unit/pager_ref_test.c (old rule red, new green); sh tests/run_unit_tests.sh all ok; module builds with base lld, plain and with INVARIANTS (sha a6016404, ~/work/gb10/logs/uvm-2272/nvidia-uvm.ko.invariants).
- Stress script tests/stress/uvm_stress.sh (self-tested with fake runner); docs/panic-capture.md.
- Next: commit through the gate, push branch, comment on #2272, hand off. Resume: if commit not done, run git status and commit with ~/work/gb10/tmp/COMMIT-MSG-2272-1.txt.
- 2026-11-20T07:43:22Z committed 9cb8134 and pushed; commented on #2272. Resume: nothing left; wait for test boot results.
- 2026-11-20 fixed 5 -Wcast-qual in uvm_channel.c (log pointers keep volatile: cast to volatile void *); amd64 cross-check, unit tests, base-lld build green.

## 2026-11-20T09:56Z
- Resumed after the 09:30 panic/reboot (tree clean at 63777bf, no gate was running). Working review findings 1a-e, 2, 3, 4, 5, 6 of reviews/uvm-2272-opus-2026-11-20.md. No module loads, no stress runs.
- Next: uvm_pager_ref.h + tests red/green, then sysctl ctx, uvm_unload comment, mmap comment, stress script, README.

## 2026-11-20T10:20Z
- All review findings fixed in the tree (pager_ref.h, sysctl ctx, unload comment/pause, mmap comment, stress script, README, tests with call-site pins). Gates green. Next: commit, push, Track comment. Resume: git status; commit.

## 2026-11-20T10:50Z
- Re-review fixes 1-7 done in the tree (quiesce, filter regex + -T self-test, sysctl loop + pins, bounded worker excuse, no-arg drops_ref, docs, holder FAIL not exit 2). Next: gate, commit, push, Track.

## 2026-11-20T12:15Z (combo worktree)
- Fixes for the hardware stress hang: holder marker (no fstat), stop flag + bounded wait for churn/sysctl loops, UUID lookup WARN vs baseline, fake-mode selftest (red first, logs/uvm-2272/stress_selftest_red.txt). Next: gate, commit, push, Track.

## 2026-11-21T04:13:44Z (#2373 sec)
- Red first: client_owner_test.c against the old-behaviour stub header (log ~/work/gb10/logs/uvm-2373/model_red.txt), then green. Check in uvm_ioctl.c for the five rmCtrlFd requests; pins test with 11 plants; probe tests/ioctl/uvm_owner_probe.c builds. Module built with base lld (Linker: LLD, undefined nvUvmInterfaceClientOwnedByFile). man page SECURITY section, README section.
- Needs the nvidia.ko of nvidia-gb10-freebsd agent/2373-nv-client-owner. Next: gate round 1 both repos, commit, push, Track, Honcho. Resume: git status.

## 2026-11-21T05:37:10Z
- Gate round 1 (receipt 45b1b792): pins strengthened (status returned, first call, moved-after and ignore-status plants), probe hardened (ioctl failure is FAIL, uid checks, closed fd row), cause logging, man/README. Rebuilt LLD. Next: round 2 then commit and push.

## 2026-11-21T07:00:51Z (#2373 fix round 3)
- uvm side in tree: CAP_IOCTL only, MODULE_DEPEND nvidia 2,2,2 (+pin), uvm glue harness (tests/client_owner_glue_test.sh, 23 mutants red), pins on comment-stripped text (+4 plants), PROVENANCE paragraph, C-Q Q-013 filed in uvm-qa, probe rows (/dev/nvidia0, dup, SCM_RIGHTS pass, SMC-only, P2P, setgroups, -j JSON), tests/ioctl/uvm_owner_race.c (4 loops), uvm_stress.sh -O, run_owner_boot.sh. Not yet committed. nv gate round 2 running; nv commit then phase0 merge branch; then uvm gate rounds.

## 2026-11-21T07:07:12Z
- uvm worktree: all suites pass in tree (98 ok, 0 FAIL), module built LLD. Waiting for the p0 nv gate, then uvm gate round 1.

## 2026-11-21T07:13:10Z
- uvm gate round 1 receipt 9e2a08f5 fixed (fget_cap + limited ioctl list refusal, race loops rewritten with assertions and watchdog, probe fixes, boot script, stress baseline, man). Round 2 running (gate-u2-2.log). Module rebuilt with base LLD.

## 2026-11-21T07:42:11Z (#2373 follow-up commits)
- Orchestrator: no round 3 on old commits. New uvm commit: empty ioctl list (fc_nioctls != -1, harness case, old-form mutant, probe row), race loop 4 fd leak, -j FAIL rows, README wording. Then nv commit (tombstone, stranger EPERM, 64-bit gen, rows+mutants), commit staged JOURNAL in wt-nv-2373, re-merge into phase0. Each 2 rounds.

- round 1 receipt 79929d93: restored probe control rows (my splice dropped them), enum, open_failed, README. Round 2 running.

## 2026-11-22 (#2373 B-1, new commit on 00e6902, own 2-round budget)
- B-1: the boot kit read RmClientDataValidation (no such key) and failed only on 0. Now reads RmValidateClientData (nvrm_registry.h:626): off when (v & 0x3) == 0x2, (v & 0x30) == 0x20 or (v & 0xC0) == 0x80; 0 is the default; a source that cannot be read (failed kenv, missing hw.nvidia.registry sysctl, empty capture, key with no value) is RE-RUN, never default. Fixtures for each case plus plants in tests/client_owner_pins_test.sh; red on 00e6902 (the new pins test run against the old script prints 41 failing validation lines), green now. Gate round 1 receipt 71a372f34a0b45d96d842e4eb379b1a920512b59eec657a21874db1dada8d1e2; round 2 answers in .round/tmp/answers.txt.

## 2026-11-22T02:10:00Z (#2373 reader fixes, new commit on 7c6e669, own 2-round budget)
- Orchestrator: fix leading-zero-89 (numbers read base 0 as strtoul: 0x hex, leading 0 octal, invalid is RE-RUN), grep-error-collapse (grep exit status: 1 no match, 2 or more RE-RUN), a FAIL stands when sysctl or kenv failed, remedy names the right tunable, colon/equals-glued key. Gate round 1 running.

## 2026-11-22T02:40:00Z (#2373 one-shot BE kit, new commit on e5d29d7, own 2-round budget)
- Reader fixes committed e5d29d7 (round 1 6e744db5, round 2 7645ca8e). Next commit: tests/ioctl/testboot (make-be.sh, rc one-shot, summarize.sh, vendored testboot-return pinned in VENDOR) and tests/testboot_kit_test.sh; run_owner_boot.sh takes PROBE_UID_A/B. Gate round 1 running; then the dry run on the real host (a BE built, not armed).

## 2026-11-22T03:10:00Z (#2373 kit safety fixes, new commit on 7fbca39, own 2-round budget)
- Orchestrator: a dead-man timer not pending loads nothing (KIT, return straight away); FAIL wins over KIT in summarize.sh; rc script, summarize.sh and testboot-return installed from the git archive; usr/local/etc/rc.conf.d scanned. Gate round 1 running; then destroy the old dry-run BE, build a fresh one, mount check, prove the dead-man timer pending.
- Round 1 receipt 2d6d5617b04b5dba52601f60cfc35b2629f316ed28175fcf86e8cf7b096f2530 (5 voices FINDINGS, answers .round/tmp/answers.txt). Folded in: the rc script falls back to a 0700 /var/db/nvco-testboot (never /tmp) and, when no run directory can be made at all, writes no results and still runs testboot-return; a dead-man timer disabled or not pending loads nothing.

## 2026-11-25 (#2504 PR 6 fixes on top of dch's gb10-no-pma commits, branch agent/dch6-fixes on 414c93d)
- Read the gate1 review (quality and falsification): bZeroFb ("the frame buffer is broken") was treated as
  proof that a GPU has no video memory, the tunable was sampled twice, and the runner only grepped for a
  substring that a mutant could keep.
- sys/uvm_fb_state.h: one boolean became three states (UVM_FB_USABLE, UVM_FB_ABSENT, UVM_FB_BROKEN).
  ABSENT is RM clearing the whole description; BROKEN is an error status, bZeroFb, or an empty
  description next to a PMA object the RM handed out (a PMA exists only where there is video memory).
  Only ABSENT makes a missing PMA normal; BROKEN fails the registration with a message.
- sys/uvm_gpu.c: the PMA path comes from uvm_fb_pma_judge(gpu->fb_state, status); the state is kept in
  gpu->fb_state (sys/uvm.h) and printed in the registration log line.
- sys/uvm_channel.c: hw.nvidia_uvm.sysmem_gpfifo is read once into sysmem_requested; the placement and
  the message come from uvm_fb_gpfifo_place(), so they cannot disagree; the RM buffer location comes from
  uvm_fb_gpfifo_location().
- tests/unit/fb_state_test.c: every row of the three states, of the PMA verdict and of the GPFIFO
  placement, plus the registration and the channel allocation driven through fakes. Red first: the mutant
  that calls broken information absent and the mutant that puts the GPFIFO in video memory without video
  memory both make the test fail (logs/dch6/).
- tests/run_unit_tests.sh: the two old greps are replaced by pins that are shown to be able to fail (the
  PMA verdict ignored, the GPFIFO verdict ignored, the tunable read twice).
- man/nvidia-uvm.4 and README.md: what happens on a GPU with no video memory, and that a GPU with broken
  frame buffer information is not registered at all.
- Module builds with -Werror against /usr/src/sys (aarch64, FreeBSD 16.0-CURRENT). No kldload, no reboot.

## 2026-11-25 (#2504 PR 6 fixes, pass B: the lizard gate)
- The gate refused tests/unit/fb_state_test.c:99 main: 137 lines of code over the limit of 100. The cases
  are tables now: one row per check, the same messages, and the row carries the line it is written on, so
  a failure still names the case that failed. Proven, not asserted: instrumented counters say 56 checks
  before and 56 after, the passing output is byte-identical (cmp), and both header mutants (broken read as
  absent, GPFIFO put in video memory without video memory) print the same messages.
- The same command also refused sys/uvm_channel.c: uvm_channel_manager_create had grown to 103 lines
  (the switch of pass A). The switch moved into uvm_channel_gpfifo_log(); the function is 88 lines now.
  The pinned strings are all still there: the tunable read once, the place from the helper, the is_sysmem
  call, and the UVM_FB_GPFIFO_SYSMEM_NO_VIDEO case. The pin mutants still fail the pins.
- The last line was sys/vnode_if.h: a copy of FreeBSD's generated header that the kernel build leaves in
  sys/, not repository source. The root .gitignore already said so; lizard honours a .gitignore only
  inside the directory it scans, so sys/.gitignore repeats the patterns.
- sh tests/run_unit_tests.sh passes (exit 0). Module builds with -Werror against /usr/src/sys (aarch64,
  FreeBSD 16.0-CURRENT). No kldload, no reboot.

## 2026-12-06 (uvm-domain-layout: split big files, sys/nvidia/ backend, HAL generation registry)
Work order (the F6 brief of the domain-layout audit); every step is behaviour preserving and its own commit.
- Rules in force. domain-layout: framework / domain / platform in that order; the framework holds no vendor, product
  or erratum name; platform data sits in its own directory, one file per domain, one registration point (a linker
  set) and one build line outside it; one concern per file, a file that needs a second section comment is two
  files (budget 500 lines per .c, 400 per .h); every move keeps the case names, user-visible strings and
  `nm --defined-only` symbols, differences listed old -> new.  named-values: an enum for codes, states and
  modes, a named constant for widths, masks, shifts, limits and sizes, tables with designated initializers, no
  erratum or ticket numbers as identifiers.
- Steps. (1) split sys/uvm_va_space.c into sys/va_space/ and sys/uvm_channel.c into sys/uvm_channel*.c.
  (2) move the NVIDIA backend files under sys/nvidia/ (channel, faults, page_tree, ioctl, gpu, hal).
  (3) split uvm_hal_methods.h into hal/*.h; the generation table becomes sys/nvidia/chips/<generation>/generation.c
  registered through a linker set.  (4) named field masks in uvm_pte.h.  (5) a made-up fixture generation
  registered from the tests only, in its own commit.  (6) every header on the README map; the frame buffer
  rules and the arm64 doorbell barrier get platform homes.
- Checks after each step (the gate of this work): build with base LLD (`make SYSDIR=/usr/src/sys LD=/usr/bin/ld.lld`
  in sys/, `readelf -p .comment sys/nvidia-uvm.ko` must say "Linker: LLD"); `nm --defined-only` names equal the
  baseline except listed ones; `UVM_TEST_REQUIRE_MODULES=1 sh tests/run_unit_tests.sh` all ok (709 at baseline);
  `sh tests/amd64_cross_check.sh /usr/src/sys` all ok.  The module is never loaded.
- Local tooling kept outside the repository (not part of the commit): the baseline (nm names, unit output, HAL table
  dump) and the script that cuts a file along line ranges live under ~/work/gb10/tmp/uvm-layout/.
- The audit behind the brief: the F6 section of the domain-layout audit of the NVIDIA work (2026-12-06), held by the
  orchestrator and not part of this repository.
- Done: step 1 (split, commit 453d1ca).  Step 2 (move under sys/nvidia/, includes qualified as
  "nvidia/<dir>/<file>", pin_flat hardened with pin_flat_or_die, the debug counter kept static behind
  uvm_debug_push_done): built and tested.  nm against the baseline: 14 new local symbols (formerly inlined statics),
  1 new function uvm_debug_push_done, no symbol removed; the variable uvm_debug_pushes_logged keeps its name.
- Step 3 (HAL): uvm_hal_methods.h is now an umbrella over sys/nvidia/hal/uvm_hal_{regs,host,ce,entries,generation}.h;
  the generation table is five registrations, sys/nvidia/chips/<generation>/<generation>_generation.c (the file name
  carries the generation because the module build keeps every object in one directory; uvm_<generation>.h names its ids), found through the linker set
  uvm_hal_generations; mmu version, VA limits, cancel width and every class and engine id are named.  A dump of the
  table (name, arch, classes, MMU, VA sizes, cancel width, flags, engine id ranges), sorted by arch, equals the baseline.
- Step 4 (PTE fields): sys/nvidia/page_tree/uvm_pte_fields.h names every field position, mask, shift and table
  dimension of the two page table formats; uvm_pte.h builds entries from them and has no bare mask or shift left;
  uvm_page_tree.c compares the MMU version with UVM_MMU_VERSION_2 and _3.  Entry values are unchanged
  (pte_encode_test checks the bit patterns).
- Step 5 (fixture generation): tests/unit/hal_fixture_test.c registers an invented generation (architecture id 0x7FF0,
  invented classes and engine ids) through UVM_HAL_GENERATION_REGISTER from the test alone, and checks lookup, class
  judgement, the engine id map and that the real rows are untouched; it names no real generation (it takes any other registered
  row) and fails when the registration is missing, so it can fail.  The commit touches no sys/nvidia/chips directory.
- Step 6 (map and platform homes): the README layout table has one row per source and header of sys/ (the core and
  the chip directories are rows of their own) and run_unit_tests.sh checks it against the tree in both directions;
  the GB10 frame buffer fact (all-zero description from RM, chip GB20B) is sys/nvidia/platform/gb10/uvm_gb10_fb.h
  and uvm_fb_state.h names no platform; the arm64 doorbell barrier is sys/nvidia/platform/aarch64/uvm_arch_aarch64.h
  (every other architecture uses uvm_arch_generic.h, a full barrier as before), picked by sys/nvidia/platform/uvm_platform_arch.h (file names stay unique across the tree); run_unit_tests.sh checks that no file
  outside sys/nvidia/platform names a platform or a CPU architecture.  nm is unchanged (the barrier is still inline).
Done: all six steps.  Left for the owner: push the branch and merge after review; the open review items are in the
commit messages (Review-open lines).
Checks after every step: in sys/ run `make SYSDIR=/usr/src/sys LD=/usr/bin/ld.lld` and look for "Linker: LLD" in
`readelf -p .comment nvidia-uvm.ko`; `UVM_TEST_REQUIRE_MODULES=1 sh tests/run_unit_tests.sh`;
`sh tests/amd64_cross_check.sh /usr/src/sys`.  Commit gate: stage, then
`PATH=$HOME/.local/bin:$PATH REVIEW_RUN_TAG=uvm-layout-N review-and-record` and afterwards
`review-and-record --wait uvm-layout-N` (the same tag), two rounds at most per commit.

## 2026-12-06 second pass (review A of 661e890: HOLD, audit not clean)
Order: (A) split the over-budget headers uvm.h, nvidia_uvm_ioctl.h, nvidia_uvm_rm.h into parts with the old names kept as
umbrellas; (B) split uvm_ioctl.c, uvm_page_tree.c, uvm_gpu.c; (C) no chip names in framework code (the "driven" gate
becomes a capability of the chip registration; comments); (D) split the three over-budget tests; then the domain-layout
audit checks 1 to 3 and 6 over the tree.  Same checks as before after each step (see above).
- (A) done: macro set of the umbrella (cc -E -dM, 978 macros) and the sizeof/alignment dump of 74 types equal before
  and after; nm unchanged.
Resume: step (B).
- (B) done for uvm_page_tree.c (712 -> uvm_page_tree.c, _table.c, _vec.c, _priv.h) and uvm_gpu.c (545 -> uvm_gpu.c,
  _support.c, _intr.c, _priv.h).  uvm_ioctl.c (837) is NOT split: its adapters and request table sit inside a
  clone-detector exemption (CPD-OFF .. CPD-ON, an existing marker), and a split needs one more marker per file, which
  this work may not add; split in three, the clone detector reported 25 findings (the repeated handler prototypes
  and table lines).  It needs an owner decision (a data-driven table, or an accepted exemption per file).
  The source pins read a split file as one text (cat of its parts) or name the file that holds the line.
  Linkage: eight static functions now cross files and have a header declaration (uvm_pt_alloc, uvm_pt_child,
  uvm_pt_free_memory, uvm_pt_put, uvm_pt_write, uvm_pt_yield, uvm_pma_evict_pages, uvm_pma_evict_range).  The module
  still exports one symbol (uvm_cdev_is_ours; every other symbol is made local by the export list), so none of them
  is visible outside the module.  nm names against the previous commit: three new local names (uvm_pt_child,
  uvm_pt_free_memory, uvm_pt_yield; the others were already symbols).
Resume: step (C).
- (C) done: no GPU generation, platform or CPU architecture name in framework code or comments (the check covers
  Hopper, Blackwell, Ampere, Volta, Pascal, Turing, the five chip names and the CPU architecture macros outside
  sys/nvidia/chips and sys/nvidia/platform); the gate "only GB20x is driven" is the existing capability of the chip
  registration (`.supported` in the generation description), the refusal log no longer names a chip; the file headers
  of uvm_gpu.c and uvm_page_tree.c, dropped by the previous split, are restored in their priv headers.
Resume: step (D) (the three ioctl tests), then the audit.
- (D) done: the three over-budget ioctl test programs keep their long functions in static part headers
  (uvm_ioctl_test_base.h, uvm_owner_probe_req.h and _rows.h, uvm_owner_race_threads.h and _procs.h; each program is
  still one translation unit, so every build line is unchanged); the tests that read, mutate or copy a program work on
  its inlined text (pin_inline).  Audit (domain-layout skill, 1 to 7) run over the tree: only uvm_ioctl.c is over
  budget (see (B)); no hits for 2, 3a, 3b (the literals found are named ABI and hardware constants), 4 ok, 5 one CHIPS word.
Done: second pass, except uvm_ioctl.c.

## 2026-12-06 uvm_ioctl.c: data-driven request table (owner decision: no exemption markers)
- The request table is uvm_ioctl_rows.def, one row per request (number, parameter structure, node, VA space need, handler
  shape, handler) read three ways: the module's table, the declarations of the handlers, and the static checks of the
  generic adapters (uvm_ioctl.c); and tests/unit/ioctl_table_test.c, whose dump (number, size, rmStatus offset, VA
  space, node, shape, handler) equals tests/data/ioctl_table.expected, written from the previous table with the
  eleven adapters mapped to the operations they called.  Four shapes: FN (a full handler), PARAMS, RANGE (base and
  length) and UUID (leading processor UUID); one generic adapter (uvm_request_run) instead of eleven functions.  The
  old clone-detector exemption of the file is gone.  The VA space operations of the PARAMS shape take the whole
  structure as void *.  Handlers are split by concern: uvm_ioctl_init.c, _client.c (the hold), _gpu.c, _mem.c; the near-identical hold-and-call handlers are kept apart by distinct functions (the clone detector finds a run of two).
- nm against the previous commit: removed uvm_h_alloc_semaphore_pool, uvm_h_create_external_range, uvm_h_free,
  uvm_h_managed_interval, uvm_h_map_dynamic_parallelism, uvm_h_map_external_sparse, uvm_h_unmap_external,
  uvm_h_unregister_channel, uvm_h_unregister_gpu, uvm_h_unregister_gpu_vaspace, uvm_h_validate_va_range (adapters);
  added uvm_request_run.
Done: nothing left over budget.
