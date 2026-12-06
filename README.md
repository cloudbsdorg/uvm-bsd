# nvidia-uvm for FreeBSD

A clean-room, BSD-2-Clause kernel module providing `/dev/nvidia-uvm` and
`/dev/nvidia-uvm-tools`, the unified virtual memory interface NVIDIA's
CUDA user-mode driver (libcuda, driver generation 580.178.04) needs beside
`nvidia.ko`. Targets FreeBSD 16.0-CURRENT on arm64 and amd64.

It is written from a functional specification only (`uvm-spec`, revision
r1, see `.clean-room`), never from NVIDIA's Linux driver; `PROVENANCE.md`
records every source consulted. Track #2101.

## Status (2026-11-20, commit 256297e)

- **Running:** this version is loaded and running on an Ampere Altra (FreeBSD 16.0-CURRENT
  arm64) with a GeForce RTX 5060 Ti, beside `nvidia.ko` 580.178.04 from
  [nvidia-gb10-freebsd](https://github.com/cloudbsdorg/nvidia-gb10-freebsd).
- **Linux CUDA works through the Linuxulator** (with the optional `nvidia-uvm-linux.ko` loaded; `nvidia-uvm.ko` itself needs no Linux layer):
  - `cuInit` returns in about 1 s;
  - context creation, memory copies and managed memory work;
  - a kernel launch (vectorAdd over 1,048,576 floats) gives 0 mismatches;
  - llama.cpp b12531 runs on the CUDA backend: with Llama-3.2-3B-Instruct Q4_K_M, prompt
    processing over 512 tokens reaches 8728 tokens per second, and generation over 128 tokens
    166.2.
- **Stress test:** 30 minutes, 5992 CUDA processes, 220 of them killed with `kill -9`, no
  failure. All 90 attempts to unload the module while the device was open were refused. No Xid
  error, no lock-order reversal, no panic.
- **Fixes in this version:**
  - unloading while the device is open is refused (it used to free memory still in use,
    Track #2272);
  - page tables come from one-page DMA allocations, and Giant is dropped around ioctls (CUDA
    used to take 12-15 minutes to start, Track #2295);
  - copy-engine memsets use a pitch source layout (block-linear caused an Xid 71, 5350a13).
- **Packaging:** the CloudBSD ports overlay has a port for this module,
  `graphics/nvidia-uvm-kmod`. Its record is amd64-only for now, because aarch64 packages also
  need the 580 `nvidia-kmod` built on an aarch64 builder. The module itself is tested only on
  arm64, by hand (above). No package is published yet. This repository is private, so an
  operator stages the source on the builder.
- **Not done yet:** peer access, device P2P, access counters and tools trackers (later phases);
  a test on amd64 hardware; a test on the DGX Spark (GB10).

## What this phase does

Phases 0 and 1 of the specification's plan:

| Area | State |
|---|---|
| `nvidia.ko` glue (phase 0) | in the `nvidia-gb10-freebsd` repository, branch `agent/uvm-phase0`: `nvidia.ko` exports the 60 `nvUvmInterface*` entry points, runs UVM's interrupt top half before RM's own service, and hands UVM the fault-buffer stacks |
| Device nodes, ioctl dispatch, fd state machine | done: raw Linux request numbers through the Linuxulator, a native encoding for FreeBSD callers, every structure copied in and out whole, `rmStatus` carries the result |
| `UVM_INITIALIZE`, `UVM_MM_INITIALIZE`, teardown | done; the secondary fd holds a users reference on the bound map and its release runs the mm shutdown (01 section 3.4, 03 section 2.1); answers `NV_OK` |
| GPU registration through RM | done: device, address space, fault buffers, interrupt ownership, PMA object, copy-engine channels; GB20x has the HAL, other generations are refused at registration |
| GPU VA space registration (page directory hand-over) | done, page tables in system memory written by the copy engine |
| Channel registration with resource mapping | done |
| External ranges, `cudaMalloc` mappings, sparse mappings, unmap, free, validate | done |
| Semaphore pools with mmap | done |
| Dynamic-parallelism regions | done |
| Replayable faults | fetched, attributed and cancelled (no managed memory yet); non-replayable faults reported to RM |
| Managed memory | step 1: an mmap of a free address creates a managed range, CPU resident in zeroed system memory and mapped on every GPU (no fault servicing, no migration); it ends with the last unmap or the VA space, whichever is first |
| Policies, migration, range groups | bookkeeping on managed ranges; on other addresses `NV_ERR_INVALID_ADDRESS` as the spec says |
| Peer access, device P2P, access counters, tools trackers | later phases: `NV_ERR_NOT_SUPPORTED`, logged once; device P2P answers `NV_ERR_INSUFFICIENT_PERMISSIONS` first to a caller that does not own the client it names (the ownership check runs before the not-supported answer, for every user including root) |

Locking, memory and logging (Track #2295):

- The Linuxulator calls a registered ioctl handler with Giant held. `uvm_linux_ioctl` (in `sys/linux/uvm_linux.c`) drops Giant around `kern_ioctl` (`DROP_GIANT`/`PICKUP_GIANT`); nothing in the module relies on Giant (our `sx` and `mtx` locks, task queues not bound to Giant).
- The optional bridge declares the Linuxulator interface of the architecture it is built for: `linux64elf` on arm64, `linux64` on amd64 (the 64-bit Linuxulator; `linux` is the 32-bit one) and `linux_common`. The loader resolves a dependency against the `MODULE_VERSION` of the module it names, so the name is the interface, not the name of the module file; `tests/ko_native_test.sh` and the amd64 cross-check both check it. The bridge refuses every other architecture with an `#error` instead of falling back to the 32-bit interface: this branch builds for arm64 and amd64.
- The bridge checks the descriptor with `fget()` and then lets the kernel resolve it again by number for the ioctl itself, so a descriptor that another thread of the same process closes and reuses in between can receive the translated request. The request is therefore not bound to the file that was checked: it reaches the device the reused descriptor belongs to, with that device's per-file state, so the state that receives it may belong to another device. The window is the length of that path. The device that receives the request gets the translated native request, not a number its caller chose for it: a device that does not know it answers `ENOTTY`, one that does is acted on. It is a known limitation carried over unchanged from the handler this module replaces, closed only by keeping the file across the call. `nvidia-uvm-linux(4)` and the source say so at the check.
- Page tables and probe pages come from a one-page DMA tag (`UVM_GPU_DMA_MAXSIZE`), because `bus_dmamem_alloc` allocates the tag's whole `maxsize`. `tests/dma_tag_size_test.sh` fails if a tag is larger than its allocations.
- The long page-table loops call `maybe_yield()`; the map loop also stops with `NV_ERR_SIGNAL_PENDING` on a pending signal and unwinds its page-table references. Unmap yields but does not stop early.
- "GPU lookup by UUID failed", the "not available yet" messages and the failing-request `rmStatus` line are limited to one per call site per ten seconds (`uvm_log_slow`).

"First test boot" below is the plan the first boots followed. Their results, and the current state, are under "Status" above.

## Layout

| Path | What |
|---|---|
| `sys/uvm.h` | the lock order, the module state and the umbrella of the internal type headers |
| `sys/uvm_base.h` | the kernel includes, logging, processor ids and the GPU mask every UVM header builds on |
| `sys/uvm_main.c` | module, device nodes, RM session and callbacks, tunables |
| `sys/uvm_mmap.c` | mmap (semaphore pools, managed ranges) |
| `sys/uvm_compat.h` | the interface the native module exports to a compatibility provider (the Linux bridge) |
| `sys/uvm_managed_state.h` | the decisions behind a managed range's mmap and lifetime, pure functions |
| `sys/uvm_mm_state.h` | the UVM_MM_INITIALIZE decision table and the bound memory map states, pure functions |
| `sys/uvm_pager_ref.h` | who owns the memory reference of a semaphore pool's pager object, pure functions |
| `sys/uvm_unload_state.h` | when the module may unload and a new open may start, pure functions |
| `sys/core/` | the vendor-neutral core: ranges (`uvm_core_range.[ch]`), range groups (`uvm_core_group.[ch]`), devices (`uvm_core_device.[ch]`), the ops table (`uvm_core_ops.h`), OS glue and shared types (`uvm_core_os.h`, `uvm_core_types.h`) |
| `sys/linux/uvm_linux.c` | `nvidia-uvm-linux.ko`, the optional Linux ioctl bridge (Linuxulator side) |
| `sys/va_space/uvm_va_space.c` | VA space lifetime: create, reference counting, destroy |
| `sys/va_space/uvm_va_space_range.c` | ranges: creation, the checks every request makes (interval, attributes, GPU lookup by UUID), destroy, free, validate |
| `sys/va_space/uvm_va_space_group.c` | range groups |
| `sys/va_space/uvm_va_space_gpu.c` | GPU registration and the processor UUID table |
| `sys/va_space/uvm_va_space_gpu_va_space.c` | GPU VA spaces |
| `sys/va_space/uvm_va_space_mm.c` | the bound memory map and the mm shutdown |
| `sys/va_space/uvm_va_space_channel.c` | user channels and channel resource ranges |
| `sys/va_space/uvm_va_space_sema.c` | semaphore pool ranges |
| `sys/va_space/uvm_va_space_managed.c` | managed ranges and their pager objects |
| `sys/va_space/uvm_va_space_ext_mapping.c` | the external mapping machinery |
| `sys/va_space/uvm_va_space_ext_requests.c` | external ranges and the map, sparse-map and unmap requests |
| `sys/va_space/uvm_va_space_sked.c` | dynamic-parallelism ranges |
| `sys/va_space/uvm_va_space_priv.h` | what the VA space files share |
| `sys/va_space/uvm_va_types.h` | VA spaces, ranges, external mappings, semaphore pools and user channels |
| `sys/nvidia/ioctl/uvm_ioctl.c` | dispatcher, fd state machine, the request table and the generic adapters of its shapes |
| `sys/nvidia/ioctl/uvm_ioctl_table.h` | the types of the request table: row, node, VA space need, handler shape |
| `sys/nvidia/ioctl/uvm_ioctl_priv.h` | the handlers declared from the table, and the not-yet log line |
| `sys/nvidia/ioctl/uvm_ioctl_init.c` | handlers: UVM_INITIALIZE and UVM_MM_INITIALIZE |
| `sys/nvidia/ioctl/uvm_ioctl_gpu.c` | handlers: GPU, GPU VA space and channel registration, the pageable queries |
| `sys/nvidia/ioctl/uvm_ioctl_client.c` | the client ownership hold and release |
| `sys/nvidia/ioctl/uvm_ioctl_mem.c` | handlers: external mapping, policy, migration, range groups, atomics, peer access, device P2P, tools |
| `sys/nvidia/ioctl/nvidia_uvm_ioctl.h` | the user ABI in one include (the four headers below), usable from userland |
| `sys/nvidia/ioctl/nvidia_uvm_types.h` | primitive types, enumerations, flags and the processor UUID of the user ABI |
| `sys/nvidia/ioctl/nvidia_uvm_requests.h` | request numbers and the native FreeBSD request word |
| `sys/nvidia/ioctl/nvidia_uvm_params_vas.h` | parameter structures: initialisation, GPU, VA space, channel, peer, range group, external range, semaphore pool |
| `sys/nvidia/ioctl/nvidia_uvm_params_mem.h` | parameter structures: managed memory, migration, atomics, teardown, tools, access counters |
| `sys/nvidia/ioctl/nvidia_uvm_status.h` | the `NV_STATUS` table and the status-to-errno translation |
| `sys/nvidia/ioctl/uvm_client_owner.h` | who may name an RM client handle, pure functions |
| `sys/nvidia/gpu/uvm_gpu.c` | the module-wide GPU object and its RM sequence |
| `sys/nvidia/gpu/uvm_gpu_support.c` | DMA memory the GPU reads, the instance pointer table, PMA callbacks, GPU lookup |
| `sys/nvidia/gpu/uvm_gpu_intr.c` | the interrupt top half entry and system sleep |
| `sys/nvidia/gpu/uvm_gpu_priv.h` | what the GPU files share |
| `sys/nvidia/gpu/uvm_gpu_types.h` | the GPU object, fault buffers and the backend hookup |
| `sys/nvidia/gpu/uvm_backend_nvidia.c` | the backend registration with the core and the device ops |
| `sys/nvidia/gpu/nvidia_uvm_rm.h` | the kernel interface to `nvidia.ko` in one include (the four headers below) |
| `sys/nvidia/gpu/nvidia_uvm_rm_types.h` | RM handles and the GPU, address space, allocation and frame buffer structures |
| `sys/nvidia/gpu/nvidia_uvm_rm_channel.h` | RM channel, memory and external mapping structures |
| `sys/nvidia/gpu/nvidia_uvm_rm_fault.h` | RM fault, PMA, peer and access counter structures and the callback table |
| `sys/nvidia/gpu/nvidia_uvm_rm_entry.h` | the nvUvmInterface* entry points nvidia.ko exports |
| `sys/nvidia/gpu/uvm_fb_state.h` | the rules for a GPU without video memory, pure functions (no platform is named here) |
| `sys/nvidia/channel/uvm_channel.c` | the channel manager: channel creation, copy engine choice, manager lifetime |
| `sys/nvidia/channel/uvm_channel_push.c` | pushes: begin, inline data, end, wait |
| `sys/nvidia/channel/uvm_channel_tracker.c` | trackers |
| `sys/nvidia/channel/uvm_channel_progress.c` | tracking semaphores, completion progress, pushbuffer slots |
| `sys/nvidia/channel/uvm_channel_probe.c` | the staged initialisation probes |
| `sys/nvidia/channel/uvm_channel_debug.c` | the `debug_push` diagnostics |
| `sys/nvidia/channel/uvm_channel_priv.h` | what the channel files share |
| `sys/nvidia/channel/uvm_channel_types.h` | trackers, the pushbuffer, channels and pushes |
| `sys/nvidia/faults/uvm_faults.c` | fault buffers, interrupt control, top and bottom halves |
| `sys/nvidia/page_tree/uvm_page_tree.c` | page trees written by the copy engine: PTE kinds, create, destroy, put of PTE ranges |
| `sys/nvidia/page_tree/uvm_page_tree_table.c` | page tables: zero, free, write a PDE, drop a reference |
| `sys/nvidia/page_tree/uvm_page_tree_vec.c` | range vectors: the map, write and clear loops |
| `sys/nvidia/page_tree/uvm_page_tree_priv.h` | what the page tree files share |
| `sys/nvidia/page_tree/uvm_page_tree_types.h` | page tables, page trees and PTE ranges |
| `sys/nvidia/page_tree/uvm_pte.h` | pure page table entry encoders (MMU versions 2 and 3) and geometry |
| `sys/nvidia/page_tree/uvm_pte_fields.h` | the named bit fields, masks, shifts and table geometry the encoders use |
| `sys/nvidia/page_tree/uvm_ext_pte.h` | sizing and reading the PTE buffer RM fills for an external allocation, pure functions |
| `sys/nvidia/page_tree/uvm_ext_split.h` | the arithmetic that splits an external mapping around an unmapped interval, pure functions |
| `sys/nvidia/page_tree/uvm_pt_loop.h` | the map loop with yield and signal stop, the log limiter and the DMA size rule, pure functions |
| `sys/nvidia/page_tree/uvm_pt_refs.h` | the reference rule of the page-table tree, pure functions |
| `sys/nvidia/hal/uvm_hal_methods.h` | the HAL headers in one include |
| `sys/nvidia/hal/uvm_hal_regs.h` | method stream constants and the types the encoders share |
| `sys/nvidia/hal/uvm_hal_host.h` | host method encoders |
| `sys/nvidia/hal/uvm_hal_ce.h` | copy engine method encoders |
| `sys/nvidia/hal/uvm_hal_entries.h` | GPFIFO entries and fault buffer entries |
| `sys/nvidia/hal/uvm_hal_generation.h` | the generation description and its registry (a linker set) |
| `sys/nvidia/hal/uvm_debug.h` | decoding of method streams and GPFIFO entries for the debug_push log, pure functions |
| `sys/nvidia/chips/<generation>/` | one directory per GPU generation (`ga10x`, `ad10x`, `gh100`, `gb100`, `gb20x`): `<generation>_generation.c` registers its description in the generation linker set and `uvm_<generation>.h` names its architecture id, classes and engine ids; a new generation is a new directory and one word on the `CHIPS` line of `sys/Makefile` |
| `sys/nvidia/platform/gb10/uvm_gb10_fb.h` | the GB10 SoC (chip GB20B) has no frame buffer: the description RM gives for it |
| `sys/nvidia/platform/uvm_platform_arch.h` | picks the CPU-architecture hooks of the channel code: the architecture's own header, else the generic one |
| `sys/nvidia/platform/aarch64/uvm_arch_aarch64.h` | the arm64 hooks (the doorbell barrier) |
| `sys/nvidia/platform/generic/uvm_arch_generic.h` | the hooks for every other CPU architecture (amd64 included) |
| `tests/unit/` | userland unit tests of the pure parts, each written red first; `ioctl_table_test.c` dumps the request table (`sys/nvidia/ioctl/uvm_ioctl_rows.def`) against `tests/data/ioctl_table.expected`; `hal_fixture_test.c` registers an invented generation |
| `tests/ioctl/uvm_ioctl_test.c` | the ioctl harness of the test plan (section 1), native and Linux builds |
| `tests/ioctl/uvm_ioctl_test_base.h` | the includes, the CHECK macro, the ioctl helpers and the node and fd state tests of the ioctl harness (static, included by it) |
| `tests/ioctl/uvm_owner_probe.c` | the ownership probe: the two users, the request, the rows and the attack (the parts are the two headers below) |
| `tests/ioctl/uvm_owner_probe_req.h` | the output helpers, the two sides, the ioctl and the request of the probe |
| `tests/ioctl/uvm_owner_probe_rows.h` | the GPU node choice, the result rows and the attack of the probe |
| `tests/ioctl/uvm_owner_race.c` | the ownership race loops: the loop table, the strangers and the watchdog |
| `tests/ioctl/uvm_owner_race_threads.h` | the RM calls, thread bodies and the thread runner of the race loops |
| `tests/ioctl/uvm_owner_race_procs.h` | the two-process helpers and loops 3 and 4 of the race loops |
| `tests/ko_native_test.sh` | `nvidia-uvm.ko` declares and imports nothing from the Linux layer or LinuxKPI; the bridge is the negative control |
| `tests/amd64_cross_check.sh` | compiles every module source for amd64 with the kernel's flags |
| `man/nvidia-uvm.4` | the manual page |

## Build

```sh
make SYSDIR=/path/to/kernel/sys        # sys/nvidia-uvm.ko and sys/linux/nvidia-uvm-linux.ko, -Werror
make build-native SYSDIR=/path/to/kernel/sys   # sys/nvidia-uvm.ko only, without the Linux bridge
make test SYSDIR=/path/to/kernel/sys   # build the modules, then the unit tests and the amd64 cross-compile check
make lint                              # mandoc -T lint on both manual pages
```

`SYSDIR` must be the source the running kernel was built from. The module
`nvidia-uvm.ko` depends on `nvidia` (with the UVM glue) and nothing else: no
`linux64elf`, `linux` or `linux_common`, and no LinuxKPI (`tests/ko_native_test.sh`
checks the declared dependencies and the undefined symbols, as the native-tools
test boot does). Linux binaries (libcuda) need the optional
`nvidia-uvm-linux.ko`, which depends on `nvidia_uvm` and the Linuxulator and
registers the Linux ioctl handler; load it only for them
(`nvidia_uvm_linux_load="YES"` or `kldload nvidia-uvm-linux`, see
`nvidia-uvm-linux(4)`). `make install` installs the native module and its
manual page; `make install WITH_LINUX=1` also installs `nvidia-uvm-linux.ko` and
`nvidia-uvm-linux(4)` (opt-in, and `make deinstall` removes them).

`make build` builds both modules, so it needs the Linuxulator headers of the
kernel source (`compat/linux/linux_ioctl.h` and `machine/../linux/linux.h`).
`make build-native` builds the native module alone, which needs no Linuxulator
header at all: the native driver is the deliverable, and the bridge is optional.

`make test` builds the modules first and then runs the checks on them, so a
module that was never built cannot pass the suite by being skipped. The userland
tests alone run with `sh tests/run_unit_tests.sh`: there the module checks
(`tests/ko_native_test.sh`) are an explicit skip when the modules are missing,
and the rest of the suite does not need them. That script on its own still fails
on an unbuilt tree, so a gate that has built the modules is never silently
weakened.

The module is linked with the base toolchain (`/usr/bin/ld`, LLD) whatever
`PATH` says, and the build refuses a `.ko` that LLD did not link.  binutils'
GNU ld (in `/usr/local/bin`, first in the default `PATH`) links a module the
kernel cannot load ("symbol nvUvmInterfaceChannelDestroy undefined").
`sh tests/toolchain_test.sh` proves both with a hostile `PATH`.

## Install

```sh
make install            # install the checkout owner's build as root
make deinstall          # remove exactly what install wrote
```

Run `make build SYSDIR=/path/to/kernel/sys` as the owner of the checkout before
running `make install` as root.
An effective-uid-0 install never builds in the source tree and refuses a
missing or stale module. A normal-user staging install still runs the
incremental build with `/usr/bin/make`.

The same rule holds for the optional bridge: `make install WITH_LINUX=1` as
root never builds `nvidia-uvm-linux.ko`, so the owner must run `make build`
first (that builds both modules). Without it the install stops with an error
that names the bridge, the owner's build and the remedy, and it writes
nothing. The root install also refuses a bridge that is older than its own
sources in `sys/linux`, older than the shared headers it includes
(`sys/nvidia/ioctl/nvidia_uvm_ioctl.h` and the like) or older than `nvidia-uvm.ko` itself:
the bridge is loaded beside the native module and imports `uvm_cdev_is_ours`
from it, so a bridge built against another native ABI must not be installed
next to it. The native module is checked against `sys/` (the core lives in
`sys/core`) without `sys/linux`, so a bridge built after the native module does
not make the native module look stale. Every refusal names the same remedy:
`make build SYSDIR=/path/to/kernel/sys`.

Both commands ask first. For scripts and other non-interactive runs, add
`YES=1`, for example `make install YES=1`.

Install writes `/boot/modules/nvidia-uvm.ko` (mode 555) and
`/usr/local/share/man/man4/nvidia-uvm.4` (mode 444; `PREFIX` changes the
prefix). It records files and created directories in
`/var/db/uvm-bsd/installed.manifest`. A normal user can instead stage into an
existing directory with `make install YES=1 DESTDIR=/path/to/stage`, without
root. `nvidia-uvm.ko` needs `nvidia.ko` from
[nvidia-gb10-freebsd](https://github.com/cloudbsdorg/nvidia-gb10-freebsd)
installed first.

## Security: RM client ownership

RM resolves a client handle with kernel privilege and never checks the caller, and handles are
predictable (the first client of a boot is `0xC1D00000`). So the module accepts a client handle
only from the process that holds the `/dev/nvidiactl` file the client was allocated on.

- **Which requests:** `UVM_REGISTER_GPU` (with a client handle or an SMC reference),
  `UVM_REGISTER_GPU_VASPACE`, `UVM_REGISTER_CHANNEL`, `UVM_MAP_EXTERNAL_ALLOCATION` and
  `UVM_ALLOC_DEVICE_P2P` carry an `rmCtrlFd` and a handle. Before any RM call the module resolves
  `rmCtrlFd` (`CAP_IOCTL` is the only right required, and the descriptor must carry no `cap_ioctls_limit` list, not even an empty one) and asks `nvidia.ko` (`nvUvmInterfaceClientHold`, released
  with `nvUvmInterfaceClientRelease` when the request ends) whether that file owns the handle.
- **What a caller sees:** `rmStatus = NV_ERR_INSUFFICIENT_PERMISSIONS` (0x1B) for a closed fd, an
  fd without the right or with a limited ioctl list, a file that is not nvidiactl, or a handle that file does not own. The
  console logs which of these it was (rate limited).
- **Dependency:** the `nvidia.ko` of nvidia-gb10-freebsd branch `agent/2373-nv-client-owner`
  (module version 2; this module depends on exactly that version, so a later `MODULE_VERSION` needs this module's `MODULE_DEPEND` updated and rebuilt). With an older one,
  `kldload nvidia-uvm` fails with a version mismatch or `symbol nvUvmInterfaceClientHold
  undefined`, and an older `nvidia-uvm.ko` (version 1 dependency) refuses the new `nvidia.ko`.
- **Files and tests:** the rule is `sys/nvidia/ioctl/uvm_client_owner.h`; `tests/unit/client_owner_test.c`
  is its model test, `tests/client_owner_pins_test.sh` pins the call sites (and runs deliberately
  broken copies it must reject), `tests/client_owner_glue_test.sh` compiles the real glue of
  `sys/nvidia/ioctl/uvm_ioctl.c` against fakes and runs it (with mutants that must fail), and the test-boot
  kit is `tests/ioctl/run_owner_boot.sh` (self-recording: the two-user probe
  `tests/ioctl/uvm_owner_probe.c` with `-j` JSON rows, the race loops
  `tests/ioctl/uvm_owner_race.c`, leftover checks, the CUDA vecadd run (Linux-only, a last resort, reported as info and never a verdict: it needs CUDA_PROG, the program the wrapper runs); run as root with
  both modules loaded). The probe and the race loops drop to two unprivileged users that both take
  the group of the RM nodes (`-g GID`; the boot script and the stress run read it from the live
  `/dev/nvidiactl`, mode 0660; gid 0 is refused, as uid 0 is; `-t` takes whole seconds; a refusal
  goes to stderr, stdout holds only JSON lines). `tests/stress/uvm_stress.sh -O SECONDS` adds the
  race loops to the stress run. Track #2373, #2363.
- **One-shot test boot:** `tests/ioctl/testboot/make-be.sh` builds a boot environment named
  `nvidia-client-owner-test-<date>-<n>` from the staged modules (`-m DIR`, hash list
  `SHA256-v6.txt`, the kit generation: nvidia.ko is the v6 build with the #2417 fix, the other three modules are the unchanged v5 builds; each module is checked against its full 64-digit hash, as staged and again as
  copied into the root-owned `/boot/modules.nvco-test` of the clone). It is a dry run by default
  (everything except `bectl activate`; it prints the arm command); `--activate` arms the one-shot.
  The `loader.conf` of the clone gets `kern.panic_reboot_wait_time=5` and `debug.debugger_on_panic=0`.
  The list holds five entries: nvidia, nvidia-modeset, nvidia-drm, nvidia-uvm and the GSP firmware module
  `nvidia_gsp_ga10x_fw-v5.ko`, installed as `nvidia_gsp_ga10x_fw.ko`. The rc one-shot
  `nvidia_client_owner_testboot` loads `linux64` (only for its Linux CUDA step; nvidia-uvm no longer needs it, and the kit does not stage `nvidia-uvm-linux.ko`, so that info-only step cannot reach the driver until the bridge is added to the kit), then the GSP
  firmware module as root, and only when `kldstat -q -n nvidia_gsp_ga10x_fw` says it is loaded
  (the `firmware-loaded` precondition row; if not, the run is KIT and nothing else loads), then
  `nvidia.ko`, `nvidia-modeset.ko` and `nvidia-uvm.ko` (never `nvidia-drm.ko`). The firmware comes
  first because firmware(9) refuses it to a non-root caller: the v5 boot loaded nvidia.ko without it,
  the setuid probe made the first GPU open, and the adapter's failure path panicked the host (vmcore.3).
  The GPU is found by what the machine reports, never by an index: `tests/ioctl/testboot/gpu-detect.sh`
  enumerates `/dev/nvidia[0-9]*` (not nvidiactl, nvidia-modeset or nvidia-uvm), matches each node to its
  PCI device through the driver (`sysctl dev.nvidia.N.%parent`, `pciconf -l`), keeps vendor 0x10de, lists the
  other display devices (the ASPEED BMC, vendor 0x1a03) as excluded, and with several cards picks by a stated
  rule (compute controllers before display controllers, then the lowest PCI address); `-d NODE` overrides it and
  is never the default. On amp001 pciconf lists vgapci0 (AMD), vgapci1 (the NVIDIA card) and vgapci2 (the ASPEED BMC), so the GPU is `/dev/nvidia1`. The enumeration, the choice
  and the excluded devices go into the results as `gpu-detect.json`. Root then opens the chosen node once,
  before the probe (row `gpu-node`: KIT when there is no usable NVIDIA node; row `root-open`: NO-GO when the open
  fails), and row `gpu-verify` (with `gpu-verify.json`) checks that the node that answered is the card that was
  chosen, by bus address, vendor and device (NO-GO when not); the probe gets the node as `-d NODE`. The open shows
  the adapter initialises as root with the firmware loaded, it does not keep the adapter up. The probe never
  starts after a failure.
  `tests/ioctl/testboot/check-be.sh BE` mounts a built boot environment
  and checks it (run it by hand before arming; make-be.sh does not): the firmware and the modules against the
  hash list, `loader.conf`, the recorded commit, the installed scripts against that commit, and a
  static dead-man proof. The one-shot then runs
  `run_owner_boot.sh` as root with dedicated test uids (60001 to 60004), writes the run under
  `/var/db/nvidia-client-owner-test/<stamp>/` (copied to the home directory), reads it with
  `summarize.sh` (GO, NO-GO or NEITHER: PASS is GO evidence, FAIL is NO-GO, RE-RUN is neither; loop 5
  counts only with `iterations_b` above 0, that is when the stranger's frees met a client; this boot cannot
  show close-path, the case where the owner of a converted record closes it: the model row and the glue
  scenario of nvidia-gb10-freebsd are its evidence) and always ends with
  `testboot-return NORMAL_BE`, a vendored copy (see `tests/ioctl/testboot/VENDOR`) of the skill
  script that reboots the host back into the normal boot environment. `tests/testboot_kit_test.sh`
  tests it on a fake `bectl` and fake commands, and runs mutated copies of the kit that each of its
  checks must catch.

## Tunables

`hw.nvidia_uvm.builtin_tests` (0), `enable_va_space_mm` (1),
`gpfifo_entries` (1024), `fault_batch_count` (256), `wait_timeout_ms`
(30000), `sysmem_gpfifo` (1); diagnostics, default 0: `debug_push`, `init_probe`, `init_probe_work`, `ce_bind_subch4`. Read-only: `hw.nvidia_uvm.fatal_error`,
`hw.nvidia_uvm.gpus`. See `nvidia-uvm(4)`.

On a GPU with no video memory at all (the integrated GB10 GPU) the registration succeeds
without a PMA object, all of its memory is system memory, and the GPFIFO ring and the PUT
word always go to system memory: `sysmem_gpfifo` is ignored there, because there is no video
memory to place them in. A GPU whose frame buffer information is broken or missing is not
registered at all: the registration fails with a message.

## First test boot

From a one-shot boot environment, as root:

1. `kenv hw.nvidia.registry.EnableGpuFirmware=1`
2. `kldload nvidia_gsp_ga10x_fw.ko`, then the `nvidia.ko` built from
   `nvidia-gb10-freebsd` branch `agent/uvm-phase0` (it needs no Linux layer); check `kldstat` and that `nvidia.ko` exports
   `nvUvmInterfaceSessionCreate` (`nm -D`).
3. `kldload sys/nvidia-uvm.ko`; `dmesg` shows "RM session created" and
   "loaded: /dev/nvidia-uvm and /dev/nvidia-uvm-tools"; `ls -l /dev/nvidia-uvm*`
   shows mode 0666.
4. As a user: `cc -I sys -o uvm_ioctl_test tests/ioctl/uvm_ioctl_test.c &&
   ./uvm_ioctl_test -v` (test plan section 1; needs no GPU).  One row of the suite needs
   `/dev/nvidiactl`, which is mode 0660 and owned by one group: a caller outside that group (an
   ordinary user who is not a member of it) sees that row skipped (a `SKIP` line with the reason),
   and the rest of the suite runs as the invoking user.  As root, or as a member of the group, the
   row runs.  If `/dev/nvidiactl` is missing (nvidia.ko is not loaded) the row fails and the suite
   exits non-zero.
5. `sysctl hw.nvidia_uvm.gpus` is empty until a process registers a GPU.
   Then, with the Linux libcuda under the Linuxulator (load `linux64` and
   `sys/linux/nvidia-uvm-linux.ko` first): `deviceQuery`
   under `ktrace`, expecting the request sequence of the spec's 01 section
   6 and `pageableMemoryAccess = 0`; then `vectorAdd` (cudaMalloc +
   cudaMemcpy + a kernel). `sysctl hw.nvidia_uvm.gpus` then shows the
   GPU, its classes and zero fatal faults.
6. `kldunload nvidia-uvm` once every CUDA process has exited; it answers
   EBUSY while any node is open or any mapping of a pool or managed range is
   alive (`nvidia-uvm(4)`, UNLOADING).
7. Lifetime stress (Track #2272): `sh tests/stress/uvm_stress.sh -n 30 -j 4 -U`
   runs parallel CUDA workers with random `kill -9` and open/close/mmap churn,
   and with `-U` alternates two unload probes: with a holder keeping
   `/dev/nvidia-uvm` open (must answer "Device busy") and with none (may
   succeed; the module is then reloaded and checked).  It fails on: a new Xid,
   FATAL or panic line; a non-zero `hw.nvidia_uvm.fatal_error`; a worker that
   fails other than by `kill -9` (excused only across a successful unload); a
   worker hung 120 s after the load stops; an unload that succeeds under the
   holder; a `kldunload` failure other than "Device busy"; a failed reload;
   a churn loop failure (`churnN.fail`; the churn loops are quiesced around a
   free probe); a line with `nvidia-uvm: ... failed|error|could not` in the
   kernel log (for instance "hw.nvidia_uvm.gpus could not be registered");
   `hw.nvidia_uvm.gpus` missing after a reload (a loop reads it all through
   the run, to race the unload); no worker finishing OK; and a final idle
   unload that does not happen; a churn or sysctl loop still running 30 s
   after the load stops.  New "GPU lookup by UUID failed" lines are a WARN
   (counted against the start), not a FAIL.  `-T` self-tests the kernel log
   filter; `tests/stress/uvm_stress_selftest.sh` runs the script in fake mode
   (blind fstat, early failure, WARN lines).  `-H hold|free` picks one
   probe kind; `-h` lists every option.  The panic capture settings for a test
   BE are in `docs/panic-capture.md`.

## Licence

BSD-2-Clause, Copyright (c) 2026 REVYTECH, Inc. (`LICENSE`).
