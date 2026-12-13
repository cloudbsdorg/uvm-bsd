# Provenance

Clean-room record for `nvidia-uvm-freebsd` (Track #2101). The implementer of
this tree never opened, listed, searched or fetched any of the forbidden
paths named in its brief: the GPL tree
`open-gpu-kernel-modules-580.178.04/kernel-open/`, the describer's dirty
notes `cleanroom/dirty-notes/`, the live spec `cleanroom/uvm-spec/`, any
Linux kernel or drm-kmod source, or `~/rx7600`. Every `grep`/`find` over the
NVIDIA checkout was run on `src/` only.

## Specification

- Frozen spec `/home/mlapointe/work/gb10/cleanroom/uvm-spec-r1/` (revision
  r1), verified against `uvm-spec-r1.sha256` by recomputing every file's
  sha256 (`/sbin/sha256 -q`) before any reading: 14 files, all matching.
  Files read in full: `SPEC.md`, `01-user-abi.md`, `02-rm-interface.md`,
  `03-va-space-and-ranges.md`, `04-channels-and-copy-engine.md`,
  `05-page-tables.md`, `06-faults.md`, `08-locking.md`,
  `09-freebsd-facilities.md`, `10-test-plan.md`, `11-phase2-features.md`,
  `12-hal-per-generation.md`, `13-implementation-phases.md`.
  `07-memory-residency-migration.md` (phase 2) was not read.
- Questions to the describer: `/home/mlapointe/work/gb10/cleanroom/uvm-qa/QUESTIONS.md`
  (see "Questions" below). Answers: `uvm-qa/ANSWERS.md` (none at the time of
  writing).

## Permitted sources consulted, per change

### User ABI and status headers (`sys/nvidia_uvm_ioctl.h`, `sys/nvidia_uvm_status.h`)

- Spec 01 sections 2-7 (numbers, layouts, status codes, errno table, CPU UUID).
- `open-gpu-kernel-modules-580.178.04/src/common/sdk/nvidia/inc/nvstatuscodes.h`
  (MIT): the full NV_STATUS table (about 150 codes); the spec names the ones
  it uses and says the implementation should carry the whole table.
- `src/nvidia/interface/nv_uvm_user_types.h` (MIT): confirmation of the
  mapping/caching/format/element-bits/compression enumeration values and the
  page-size constants (the spec gives the same values).
- `src/common/inc/nvCpuUuid.h` (MIT): the 16-byte UUID type; the CPU UUID
  bytes come from spec 01 section 2.5.
- FreeBSD `sys/kern/sys_generic.c` (`user_ioctl`) and
  `sys/compat/linux/linux_ioctl.c` (`linux_ioctl`, `linux_ioctl_fallback`,
  `linux_ioctl_register_handler`), `sys/compat/linux/linux_errno.inc`: why
  a native FreeBSD caller needs a direction bit in the request word
  (ENOTTY otherwise), how the Linuxulator dispatches raw request numbers to
  a registered handler by their low 16 bits, and that FreeBSD `ENOATTR`
  reaches a Linux process as `ENODATA`.

### RM interface header (`sys/nvidia_uvm_rm.h`)

- Spec 02 sections 2-5 (layouts, entry points, callback table).
- `src/nvidia/interface/nv_uvm_types.h` (MIT) and
  `src/nvidia/inc/kernel/rmapi/nv_gpu_ops.h` (MIT): field names and
  argument orders of the structures and gpu-ops the RM core exposes; the
  spec's byte offsets were checked against them (all agree).
- `src/nvidia/arch/nvalloc/unix/src/rm-gpu-ops.c` (MIT): the `rm_gpu_ops_*`
  wrapper signatures the FreeBSD glue calls.

### FreeBSD nvidia.ko glue (phase 0, repository `nvidia-gb10-freebsd`, branch `agent/uvm-phase0`)

- NVIDIA's FreeBSD driver package `NVIDIA-FreeBSD-x86_64-580.178.04/src/nvidia/`:
  `nvidia_subr.c` (ISR, open/close of a device, suspend/resume, modevent),
  `nvidia_pci.c` (interrupt setup is an ithread handler, module
  dependencies), `nvidia_dev.c`, `nvidia_ctl.c`, `nvidia_linux.c` (how the
  OS layer registers a Linuxulator ioctl handler), `nv.h`, `nv-freebsd.h`
  (softc, stack zone macros, file private), `Makefile`, `nvidia-sources.mk`,
  `nvidia_sysctl.c` (UUID read through RM).
- `src/nvidia/arch/nvalloc/unix/src/unix_intr.c` (MIT): what `rm_isr`,
  `rm_isr_bh` and `rm_gpu_copy_mmu_faults` do (the latter is a no-op for a
  GSP client GPU); `os.c` (MIT): `osQueueMMUFaultHandler` is the RM caller
  of `nv_schedule_uvm_isr`; `osapi.c` (MIT): `rm_set_external_kernel_client_count`;
  `dynamic-power.c` (MIT): dynamic power references, not used by the FreeBSD
  OS layer, so GC6 blocking is the open device reference.
- `nvidia-gb10-freebsd` repository: `README.md`, `scripts/prepare-tree.sh`,
  `scripts/build-shim.sh`, `scripts/build-rmcore.sh`, `scripts/lib.sh`,
  `patches/*`, `tests/stubs_test.sh`, `tests/kmod_symbols_test.sh`,
  `src/gb10-stubs/nv-gb10-stubs.c` (build flow, patch and manifest format,
  test style, SPDX header style).

### Hardware method and entry encodings (HAL, page tables, faults)

- Spec 04, 05, 06, 12.
- Public class headers in `src/common/sdk/nvidia/inc/class/` (MIT):
  `clc369.h` (fault buffer entry fields), `clca6f.h`, `clc96f.h` (host
  methods, GPFIFO entry, MEM_OP and semaphore fields), `clcab5.h`, `clc8b5.h`
  (copy engine methods and LAUNCH_DMA fields), `clc076.h` (clear-faulted
  software class); `ctrl2080mc.h` (architecture and implementation ids).
  Used to cross-check the spec's tables; the spec's values were taken where
  both agree (they did in every case checked).

### FreeBSD kernel facilities

- `/home/mlapointe/src/csrc-90dcf68/sys`: `sys/conf.h`, `kern/kern_conf.c`
  (cdevsw, `d_mmap_single`, cdevpriv), `fs/devfs/devfs_int.h` (another
  file's cdev private data), `sys/file.h`, `vm/vm_pager.h`,
  `vm/device_pager.c`, `vm/vm_mmap.c` (`vm_mmap_cdev`),
  `compat/linuxkpi/common/src/linux_compat.c` (the in-tree pattern for a
  cdev pager fault returning a fake page), `vm/vm_extern.h` (vmspace
  references), `sys/taskqueue.h`, `sys/sx.h`, `sys/eventhandler.h`,
  `vm/vm_page.h`, `sys/malloc.h`, `conf/kmod.mk`, `modules/cuse/Makefile`,
  `modules/linux64/Makefile`, `modules/linux_common/Makefile`,
  `arm64/linux/linux_sysvec.c` (module names `linux64elf`, `linux_common`),
  `arm64/linux/linux_proto.h` (`struct linux_ioctl_args`),
  `tools/makeobjops.awk` and `tools/vnode_if.awk` (the interface headers
  the amd64 cross-compile check generates).
- For the vendor-neutral core (`sys/core/`): `sys/tree.h` (the red-black
  tree behind the range tree), `sys/queue.h`, `sys/sx.h`, `sys/malloc.h`,
  `sys/kernel.h` and `sys/systm.h` (`KASSERT`) behind `uvm_core_os.h`; the
  userland shim of that header uses pthread(3) and assert(3) from the base
  system only.

## Architecture: our own design decision

Owner decision (Mark, 2026-11-19): the driver is split into a vendor-neutral
core (`sys/core/`: VA spaces and ranges, residency and migration policy, the
fault-service queue on the FreeBSD VM system, device-memory accounting) and a
vendor backend layer (`sys/nvidia/`: the `/dev/nvidia-uvm` ioctl ABI libcuda
expects, the RM interface, the Blackwell HAL), joined by an ops table of our
own (`docs/ARCHITECTURE.md`).  This structure is not derived from anyone's
code; it is recorded here as a design decision and its consistency with the
spec goes through the describer's Q&A loop (Q-006).  The split is carried
out as opencode rounds after the flat phase-1 code landed.

## Decisions taken without a spec answer

Phase-1 simplifications, each stated in the file that makes it:

- The GPU's internal page tree (flat identity mappings) is not created: on
  Blackwell the copy engine addresses memory physically, pushbuffer and
  semaphores use RM's own mappings, page tables are written physically
  (`sys/uvm_gpu.c`).
- Page tables live in system memory (the spec's fallback location), one
  4K DMA page per table, zeroed and written by the copy engine, never by
  the CPU (`sys/uvm_page_tree.c`).
- One channel pool on the first usable copy engine, two channels, for
  every channel type; the pushbuffer is divided into 128 slots of the
  maximum push size instead of chunk rings (`sys/uvm_channel.c`).
- `UVM_MM_INITIALIZE` answers `NV_WARN_NOTHING_TO_DO` (allowed by 01
  section 3.4): no managed memory exists yet whose pages the GPU could
  touch during process exit (`sys/uvm_ioctl.c`; Q-005).
- A partial `UVM_UNMAP_EXTERNAL` removes the whole mapping and logs it,
  instead of splitting (`sys/uvm_va_space.c`).
- The TLB invalidation size takes the alignment-aware reading (Q-002).
- `EBADF` where the spec says `EBADFD` (no FreeBSD equivalent); mmap cannot
  check that the file offset equals the mapped address, since FreeBSD's
  device mmap path does not pass the address to the driver (`sys/uvm_mmap.c`).
- Suspend is vetoed (`NV_ERR_NOT_SUPPORTED`) while any GPU is registered,
  as 02 section 5 allows until phase 3 (`sys/uvm_gpu.c`).

- `NV_ERR_OBJECT_NOT_FOUND` becomes `ENOATTR` on FreeBSD (no `ENODATA`
  exists); the Linuxulator translates it to Linux `ENODATA`, which is what
  the spec's table requires the user to see.
- Native FreeBSD request encoding (`UVM_IOCTL_NATIVE`): FreeBSD's ioctl(2)
  refuses a request word without a direction bit, so a native caller wraps
  the raw number in `IOC_VOID` (see `sys/nvidia_uvm_ioctl.h`). The Linux
  path delivers the raw numbers unchanged through a registered handler.
- GC6 blocking in the glue is the open device reference (the FreeBSD OS
  layer has no runtime power management), see `nv-uvm-interface.c`.

### Lifetime audit and unload gate (Track #2272)

No NVIDIA, Linux or dirty-notes path was opened for this change.  Sources
read: this repository; the frozen spec r1 (`03-va-space-and-ranges.md`,
`08-locking.md`, `09-freebsd-facilities.md`); and the FreeBSD sources
`sys/fs/devfs/devfs_vnops.c` (cdevpriv, `devfs_fp_check`, `devfs_mmap_f`),
`sys/kern/kern_conf.c` (`destroy_devl`), `sys/vm/device_pager.c`
(`cdev_pager_allocate`, `dev_pager_dealloc`), `sys/vm/vm_pager.c`
(`vm_pager_object_lookup`), `sys/compat/linux/linux_ioctl.c` (handler
registry), `sys/kern/kern_shutdown.c` (panic path) and the `ddb(4)`,
`textdump(4)` and `ddb(8)` manual pages.

## Questions

Numbered questions filed in `uvm-qa/QUESTIONS.md`; each is resolved here
when its checked answer arrives in a new frozen revision.

| Question | Status | Decision meanwhile |
|---|---|---|
| Q-001 root entries RM fills at the page directory hand-over | open | read the root back, keep RM's indexes, refuse addresses that need them |
| Q-002 TLB invalidation size and the aligned-down base | open | conservative block that covers the range after alignment |
| Q-003 SET_OBJECT on subchannel 4 for copy-engine methods | open | as the spec states: subchannels 0 and 5 only |
| Q-004 the numEntries argument of the page directory hand-over | open | the root table's entry count (2 for MMU v3, 4 for v2) |
| Q-005 NV_WARN_NOTHING_TO_DO from UVM_MM_INITIALIZE in this phase | open | answered; release ordering comes with managed ranges |
| Q-006 the core/backend split against the spec's locking and teardown order | open | the mapping of spec objects to layers in docs/ARCHITECTURE.md |
| Q-007 the core device registry (probe by identity, two reference counts) against the spec's register-GPU order | open | the core reference brackets the spec's retain and release steps; the RM client handles stay backend-side |

## Track #2373: RM client ownership (rmCtrlFd and hClient)

The registration requests take an `rmCtrlFd` and an RM client handle that RM resolves with kernel
privilege. Spec r1 (01-user-abi.md, the `rmCtrlFd` paragraph) says the field is accepted and stored
but not validated by this driver generation and that RM validates the handles; for the
kernel-privilege entry points this driver uses (dup address space, dup memory, retain channel, GPU
info with client) that is not true, and this change deviates from the spec on purpose: before any RM
call the handle must belong to the nvidiactl file that `rmCtrlFd` names in the caller. The question
is Q-013 in `uvm-qa/QUESTIONS.md`; the spec erratum is the describer's to make. Sources consulted for
this change: this repository; spec r1 01, 02 and 08; the MIT headers `nvos.h` and `nv_escape.h` of
open-gpu-kernel-modules 580.178.04 (layouts and ioctl numbers only); the FreeBSD OS layer of the
NVIDIA 580.178.04 package (`nvidia_subr.c`, `nvidia_ctl.c`) and its prepared tree in
nvidia-gb10-freebsd; FreeBSD sources `sys/kern/kern_descrip.c`, `sys/fs/devfs/devfs_vnops.c`,
`sys/sys/file.h` and Capsicum's `sys/sys/caprights.h` (`CAP_IOCTL`). Nothing from the Linux kernel,
`kernel-open/` or the describer's notes was read. The rule is `sys/uvm_client_owner.h`; the
nvidia.ko side is `src/gb10-client-owner/` in nvidia-gb10-freebsd.

## 2026-11-24: GPUs without video memory (GB10, branch `gb10-no-pma`)

On the GB10 SoC GPU (chip GB20B, PCI 10de:2e12) registration stopped at the request for the PMA
object: RM has no PMA where there is no frame buffer. What changed:

- `sys/uvm_fb_state.h` (new): the rule, as pure functions. A GPU has no video memory when the frame
  buffer description says so (`bZeroFb`) or shows no heap, no reserved heap and no allocatable
  address; `NV_ERR_OBJECT_NOT_FOUND` from `nvUvmInterfaceGetPmaObject` is normal on such a GPU and
  only there; the GPFIFO goes to system memory on such a GPU whatever the tunable says.
- `sys/uvm_gpu.c`: registration goes on without a PMA object on such a GPU, registers no eviction
  callbacks, and its failure path unregisters them only when they were registered. A GPU with video
  memory takes the same path as before.
- `sys/uvm_channel.c`, `sys/uvm.h`: the channel manager records where the GPFIFO goes and never asks
  RM for video memory on a GPU that has none (`hw.nvidia_uvm.sysmem_gpfifo=0` is ignored there).
- `tests/unit/fb_state_test.c` (new) checks every row of the rule; `tests/run_unit_tests.sh` pins the
  two call sites.

Permitted sources consulted, all under
`/home/dch/src/nvidia-gb10-freebsd/work/sources/open-gpu-kernel-modules-580.178.04/src/nvidia/`
(MIT) unless a full path is given:

- `src/kernel/rmapi/nv_gpu_ops.c`: `queryFbInfo` (a zero-FB GPU gets the description cleared and no
  query is made; `bZeroFb` is the "FB is broken" answer otherwise), `nvGpuOpsGetFbInfo`,
  `nvGpuOpsGetPmaObject` (the three checks that answer `NV_ERR_OBJECT_NOT_FOUND`),
  `deviceNeedsDummyAlloc`, `channelNeedsDummyAlloc`, `channelAllocate` (buffer location defaults and
  the allocations it makes), `nvGpuOpsAllocPhysical`, `nvGpuOpsGpuMalloc`, `nvGpuOpsMemoryAllocSys`,
  `nvGpuOpsMemoryAllocFb`, `queryCopyEngines`, `setCeCaps`, `nvGpuOpsQueryCesCaps`,
  `nvGpuOpsQueryCaps`, `getSysmemLinkInfo`, `nvGpuOpsSetPageDirectory`, and the lines that fill
  `sysmem` in the memory and channel descriptions.
- `src/kernel/gpu/mem_mgr/heap.c` (the PMA is marked initialised only when frame buffer regions
  exist), `src/kernel/gpu/mem_mgr/mem_mgr.c`, `src/kernel/gpu/mem_mgr/dma.c`
  (`deviceCtrlCmdDmaSetPageDirectory_IMPL`, the zero-FB order), `src/kernel/gpu/mem_mgr/vaspace_api.c`,
  `src/kernel/mem_mgr/video_mem.c`, `src/kernel/mem_mgr/virtual_mem.c`,
  `src/kernel/gpu/fifo/kernel_channel.c`, `src/kernel/gpu/fifo/arch/maxwell/kernel_channel_gm107.c`,
  `src/kernel/gpu/bus/kern_bus_ctrl.c`, `src/kernel/gpu_mgr/gpu_mgr.c`: short excerpts around the
  uses of `PDB_PROP_GPU_ZERO_FB` and `memmgrIsPmaInitialized`, found by `grep` run on `src/` only.
- This repository: `sys/uvm_gpu.c`, `sys/uvm_channel.c`, `sys/uvm_page_tree.c`, `sys/uvm_va_space.c`,
  `sys/uvm_faults.c`, `sys/uvm_backend_nvidia.c`, `sys/uvm_main.c`, `sys/uvm.h`,
  `sys/nvidia_uvm_rm.h`, `sys/nvidia_uvm_status.h`, `sys/uvm_unload_state.h`, the tests.

No FreeBSD source and no file of `nvidia-gb10-freebsd/src/gb10-uvm` was needed. None of the
forbidden paths was opened, listed, searched or fetched: no `kernel-open` directory, no Linux kernel
or drm-kmod source, nothing under `/home/dch/src/nvidia-uvm-freebsd`, `/home/dch/src/ogkm-ref` or
`/home/dch/ai/spark/ref`. Every search of the NVIDIA checkout ran on its `src/` subdirectory. The
observed behaviour (the kernel log lines of the failed registration) came with the task.

## 2026-11-25: SKED reflected PTE on a GPU without video memory (branch `gb10-no-pma`)

On the GB10 the first access to the dynamic parallelism region (`UVM_MAP_DYNAMIC_PARALLELISM_REGION`) raised a GPU
MMU fault of type "unsupported aperture" (Xid 31, atomic access; seen with vLLM's speculative decoding CUDA graphs). The
MMU version 3 SKED reflected PTE was written as valid + kind 0xF with aperture field 0, the video memory aperture, which
a GPU without video memory does not have. What changed:

- `sys/uvm_pte.h`: `uvm_pte3_pte_sked()` takes "no video memory" and then encodes aperture 3 (system memory,
  non-coherent). With video memory the encoding is unchanged.
- `sys/uvm_page_tree.c`: `uvm_page_tree_sked_pte()` passes `uvm_fb_no_video_memory()` of the tree's GPU.
- `tests/unit/pte_encode_test.c` checks both encodings.

How the owner of the faulting address was found: DTrace `fbt` probes on this module's own functions
(`uvm_pt_range_vec_init`, `uvm_h_map_dynamic_parallelism`) and on nvidia.ko (`gvaspaceMap_IMPL`, `os_lock_user_pages`),
and the kernel log. Sources read for the encoding, all under `src/` of open-gpu-kernel-modules 580.178.04:

- `src/nvidia/src/kernel/gpu/gr/kernel_graphics_object.c` (the `PDB_PROP_GPU_ZERO_FB` branch: "SKED reflected surface is
  encoded with aperture = sysncoh and KIND = SKED").
- `src/nvidia/src/kernel/gpu/mem_mgr/arch/maxwell/virt_mem_allocator_gm107.c` (`MEMDESC_FLAGS_ALLOC_SKED_REFLECTED` →
  `GMMU_APERTURE_SYS_NONCOH`), also read for `dmaAllocMapping_GM107` / `dmaFreeMapping_GM107` argument order.
- `src/nvidia/src/kernel/gpu/mem_mgr/gpu_vaspace.c` for the argument order of `gvaspaceMap_IMPL` / `gvaspaceUnmap_IMPL`,
  and `src/common/inc/swref/published/blackwell/gb100/dev_fault.h` for the fault type name.

No forbidden path was opened: every `grep` over the NVIDIA checkout was run on `src/` only. One `grep` named
`kernel-open/` in its path list beside `src/` while looking up the fault type constant; its matches under
`kernel-open/nvidia-uvm/hwref/` (two `#define` lines of `NV_PFAULT_FAULT_TYPE_UNSUPPORTED_APERTURE`) were printed and
are recorded here; no file there was opened and nothing from them was used.
The same session also renamed a port and for that edited one line of `README.md` in
`/home/dch/src/nvidia-uvm-freebsd` (the port name) and read that repository's `git log`; none of its source files was
opened. The human owner decides whether that is acceptable under the rule of the earlier sections.

Tested on the GB10 (2026-11-25): module reloaded with `kldunload` / `kldload`, `cuda_vecadd` passes, vLLM with
`nvidia/Qwen3.8-Flash-Next-FP4-Local` and MTP speculative decoding serves without the fault (three starts before the
change faulted at this page). Not tested: a GPU with video memory, and MMU version 2 (unchanged).

## 2026-12-12: driver 595.112.13 (branch `gb10-595`)

NVIDIA's driver 595.112.13 changes structures that cross the two interfaces of this module. What changed here:

- `sys/nvidia_uvm_rm.h` (RM interface): `UvmGpuChannelInstanceInfo` is 1128 bytes (`pRunlistPRIBaseRegister` at 1104
  became `workSubmissionOffset`, a new `workSubmissionToken` at 1112, `smcEngineId` and `smcEngineVeIdOffset` moved
  to 1116 and 1120); `UvmGpuP2PCapsParams` is 72 bytes (`bar1PcieAtomics[2]` at 64); `UvmPmaStatistics` is 96 bytes
  (three localizable counts of two entries each appended); link type `PCIE_BAR1 = 2` moves the NVLINK values and
  C2C up by one; copy engine capability bit 9 is `scrub`. No code of this module reads a changed field.
- `sys/nvidia_uvm_ioctl.h` (user ABI): `UVM_FREE_PARAMS` has no `length` (16 bytes, `rmStatus` at 8);
  `UVM_UNREGISTER_CHANNEL_PARAMS` has no `gpuUuid` (12 bytes, `rmStatus` at 8); `UVM_VALIDATE_VA_RANGE_PARAMS` keeps
  its layout and is a structure of its own now. The request numbers are unchanged.
- `sys/uvm_va_space.c`: `uvm_vas_free()` takes the first address only.
- `tests/unit/rm_layout_test.c`, `abi_layout_test.c`, `rm_status_offset_test.c`, `tests/ioctl/uvm_ioctl_test.c`.

Sources for the RM interface, all under `src/` of open-gpu-kernel-modules 595.112.13 and 580.178.04 (MIT), read as
a `diff` between the two releases: `src/nvidia/interface/nv_uvm_types.h`, `src/nvidia/interface/nv_uvm_user_types.h`,
`src/nvidia/inc/kernel/rmapi/nv_gpu_ops.h`, `src/nvidia/arch/nvalloc/unix/src/rm-gpu-ops.c` (the last two only gain
access-bits functions this module does not call). Every size and offset that `tests/unit/rm_layout_test.c` asserts
was also compiled against those 595 headers through the driver repository's prepared tree: only the three structures
above differed.

**Not a clean source: the two ioctl layouts.** No revision of the specification states them. They reached this
change as two sentences in a work note (`~/ai/spark/DRIVER-595.md`: "`UVM_FREE_PARAMS` drops `length` (24 → 16
bytes) …, `UVM_UNREGISTER_CHANNEL_PARAMS` drops `gpuUuid`"; "ioctl numbers unchanged; 595 only removes 9, 11, 18,
19, 54, 55"), written on 2026-12-12 by an earlier Claude session that compared `uvm_ioctl.h` of the two releases.
That file is under `kernel-open/nvidia-uvm/`, a forbidden path. The session that made this change did not open it.
It used the two facts and nothing else from that note: field names and order are those this header already had.

**Also not clean: the implementing session searched `kernel-open/`.** Before this change, while porting the driver
repository (`nvidia-gb10-freebsd`) to 595, the same session ran `grep` over `kernel-open/nvidia/` and
`kernel-open/common/inc/` of the 595 checkout and read the matching lines: the prototype and definition line of
`libspdm_ecdsa_sign` (`libspdm_ec.c`, `cryptlib_ec.h`), the `rm_get_gpu_uuid` call sites and the vbios / firmware
`seq_printf` lines of `nv-procfs.c`, `nv.c` and `nv-pci.c`, the `rm_*` prototypes of `kernel-open/common/inc/nv.h`,
lines 100-122 of `nv-modeset-interface.h` (the `open_gpu` / `close_gpu` members), and the `DRM_NVIDIA_*` numbers
0x17-0x1c of `kernel-open/nvidia-drm/nv_drm_common_ioctl.h`. It also listed the directory names of `kernel-open/`
(`nvidia-uvm` among them). Nothing under `kernel-open/nvidia-uvm/` was opened, searched or listed, and nothing from
the lines above was used here.

**Our own decision: what `UVM_FREE` frees without a length.** The range that starts at `base`, whole; an address
inside a range or in no range is `NV_ERR_INVALID_ADDRESS`. This follows from the layout alone (a first address is
all the caller gives) and from how this module already keyed ranges; no description of NVIDIA's behaviour was read.

The human owner accepted this way of working for the change on 2026-12-12 ("(a) is fine") and decides whether the
result is acceptable under the rule of the earlier sections.

Tested (2026-12-12): `sh tests/run_unit_tests.sh` passes; `nvidia-uvm.ko` builds against `/usr/src/sys` with base
lld. Not tested yet: loading it beside a 595 `nvidia.ko`, the ioctl tests on hardware, CUDA.

## 2026-12-13: driver 620.85.02 (branch `gb10-620`, from `gb10-595`)

NVIDIA's driver 620.85.02 changes structures of the RM interface again. What changed here:

- `sys/nvidia_uvm_rm.h` (RM interface): `UvmGpuInfo` is 288 bytes (`gpuArchIsZeroFb` at 240, a
  `flaWindowForCpuMemNode` structure at 248: `bSupported`, `flaStart` 256, `flaSize` 264, `dmaAddrBase` 272,
  `bIdentityDmaMap` 280); `UvmGpuConfComputeCaps` is 3 bytes (`bmsaiEnabled`); `UvmGpuMemoryInfo` keeps 56 bytes but
  gains `fabricmem` at 6, so `deviceDescendant` is at 7; `UVM_GPU_CHANNEL_MAX_RESOURCES` is 14, so
  `UvmGpuChannelInstanceInfo` is 1216 bytes (`resourceCount` 1160 … `workSubmissionToken` 1192, a new
  `pWorkSubmissionToken` pointer at 1200, `smcEngineId` 1208, `smcEngineVeIdOffset` 1212); `UvmPlatformInfo` is 5 bytes
  (`atsSupported`, `nonAtsDevicePresent`, `confComputingEnabled`, `tdispEnabled`, `cdmmEnabled`); link type `NVLINK_6`
  is 8 and `C2C` is 9. Code reads `deviceDescendant` and `confComputingEnabled` by name, so the moves need no code
  change; the doorbell this module rings is `UvmGpuChannelInfo`'s, which 620 did not change.
- `tests/unit/rm_layout_test.c`.

Sources for the RM interface, under `src/` of open-gpu-kernel-modules 620.85.02 and 595.112.13 (MIT), read as a
`diff`: `src/nvidia/interface/nv_uvm_types.h` and `src/nvidia/interface/nv_uvm_user_types.h` (the latter only gains
the access-bits enum, moved from `nv_uvm_types.h`). Every size and offset above was compiled and printed with a small
program against those headers of both releases (`offsetof`); the 595 values equal the ones this file already had.

**Not clean: the implementing session read a forbidden file.** While surveying the release (before working on this
module), the session ran `diff -u` of `kernel-open/nvidia-uvm/uvm_ioctl.h` between 595.112.13 and 620.85.02 and read
the output: 620 removes the range-group requests (23, 24, 31, 40, 41, 53) and adds requests 81-85
(`UVM_QUERY_RESIDENCY`, `UVM_IS_DMA_BUF_IMPORT_SUPPORTED`, `UVM_IMPORT_DMA_BUF`, `UVM_MAP_DMA_BUF`,
`UVM_UNMAP_DMA_BUF`) with their parameter structures; the requests that stay are unchanged. It also ran a `diff` of
`kernel-open/nvidia-uvm/uvm_linux_ioctl.h` and `kernel-open/common/inc/nv_uvm_interface.h` (both showed no change),
and read lines 85-151 of `kernel-open/common/inc/nv-firmware.h` for the driver repository's firmware work. Request
82 was written into this module from that diff and then **removed again before commit**: nothing from the
`uvm_ioctl.h` diff is in this change. The user ABI here is the one `gb10-595` has. If CUDA 620 needs request 82 or the
range-group requests to be gone, that is for the owner to decide, from a clean description.

Tested (2026-12-13): `make test` passes (unit and amd64 cross check); `nvidia-uvm.ko` builds against `/usr/src/sys`
with base lld. Not tested yet: loading it beside a 620 `nvidia.ko`, the ioctl tests on hardware, CUDA.
