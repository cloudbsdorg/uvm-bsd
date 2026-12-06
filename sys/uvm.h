/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 SkunkWerks, GmbH
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm.h - internal types of nvidia-uvm.ko: module state, VA spaces and
 * ranges, GPU objects, channels and pushes, page trees and fault state.
 * The functional contract for every structure here is uvm-spec r1; the
 * section that governs each one is named beside it.
 *
 * Lock order (08-locking.md, outermost first): uvm.pm_lock (readers try
 * only) > uvm.lock (global) > GPU service locks > the bound process map >
 * va_space->serialize > va_space->lock > external range tree mutex >
 * RM calls > page tree lock > channel pool mutex > leaf mutexes (GPU table,
 * interrupt state, instance pointer table, pushbuffer, tracking semaphore).
 * A VA space held for write never calls RM.
 */

#ifndef _UVM_H_
#define	_UVM_H_

#include "uvm_base.h"
#include "nvidia/channel/uvm_channel_types.h"
#include "nvidia/page_tree/uvm_page_tree_types.h"
#include "nvidia/gpu/uvm_gpu_types.h"
#include "va_space/uvm_va_types.h"

/* ---- the module (uvm_main.c) ---- */

struct uvm_global {
	struct sx		pm_lock;	/* 08 order 1 */
	struct sx		lock;		/* 08 order 2 */
	struct sx		managed_lock;	/* managed range <-> pager object links; above every VA space lock */
	u_int			pager_objs;	/* live pager objects (pool and managed mappings): the module cannot unload under them */
	u_int			open_fds;	/* open files whose private data is not yet destroyed */
	bool			unloading;	/* set under `lock` once the unload is decided: no new open (uvm_unload_state.h) */
	struct mtx		gpu_table_lock;	/* irq-safe lookup for the top half */
	uvmGpuSessionHandle	rm_session;
	UvmPlatformInfo		platform;
	uint32_t		fatal_error;	/* 01 section 2.4; 0 is NV_OK; atomics only */
	struct uvm_gpu		*gpus[UVM_MAX_GPUS + 1];
	TAILQ_HEAD(, uvm_va_space) va_spaces;
	struct cdev		*cdev_main;
	struct cdev		*cdev_tools;
	bool			callbacks_registered;
	bool			suspended;
	/* tunables (01 section 1) */
	int			builtin_tests;
	int			enable_va_space_mm;
	int			gpfifo_entries;
	int			fault_batch_count;
	int			wait_timeout_ms;
	int			sysmem_gpfifo;
	/* Xid 71 diagnostics (default off, no behaviour change unless set) */
	int			debug_push;	/* log the first N pushes, GPFIFO entries, PUT and doorbell */
	int			init_probe;	/* staged channel initialisation probe (see uvm_channel.c) */
	int			init_probe_work; /* bit mask of first-work probe stages on channel 0 (see uvm_channel.c) */
	int			ce_bind_subch4;	/* also SET_OBJECT the copy class on subchannel 4 (Q-008) */
};

extern struct uvm_global uvm;

/*
 * A pager object or an open file is counted from its birth to the very end
 * of its destructor: done() is the last access to module state, so that the
 * unload, which waits for both counts to reach zero, never frees the module
 * under a destructor that is still returning (Track #2272).
 */
static inline void
uvm_pager_obj_new(void)
{
	atomic_add_int(&uvm.pager_objs, 1);
}

static inline void
uvm_pager_obj_done(void)
{
	KASSERT(atomic_load_int(&uvm.pager_objs) > 0, ("uvm pager object count underflow"));
	atomic_subtract_int(&uvm.pager_objs, 1);
}

static inline NV_STATUS
uvm_global_status(void)
{
	return (atomic_load_acq_32(&uvm.fatal_error));
}

void	uvm_global_set_fatal(NV_STATUS status, const char *why);

/* fd state machine (01 section 3.2) */
struct uvm_fd {
	volatile uintptr_t	state;		/* 0, UVM_FD_INITIALIZING, or a tagged VA space pointer */
	struct cdev		*cdev;
};

#define	UVM_FD_INITIALIZING	((uintptr_t)1)
#define	UVM_FD_TAG_MM		((uintptr_t)2)
#define	UVM_FD_TAG_MASK		((uintptr_t)7)

static inline struct uvm_va_space *
uvm_fd_va_space(const struct uvm_fd *fd)
{
	uintptr_t s = atomic_load_acq_ptr(&fd->state);

	if (s <= UVM_FD_INITIALIZING || (s & UVM_FD_TAG_MM) != 0)
		return (NULL);
	return ((struct uvm_va_space *)(s & ~UVM_FD_TAG_MASK));
}

static inline struct uvm_va_space *
uvm_fd_mm_va_space(const struct uvm_fd *fd)
{
	uintptr_t s = atomic_load_acq_ptr(&fd->state);

	if (s <= UVM_FD_INITIALIZING || (s & UVM_FD_TAG_MM) == 0)
		return (NULL);
	return ((struct uvm_va_space *)(s & ~UVM_FD_TAG_MASK));
}

int	uvm_ioctl_dispatch(struct uvm_fd *fd, bool tools_node, uint32_t request, void *user_ptr,
    struct thread *td);
int	uvm_mmap_single(struct cdev *cdev, vm_ooffset_t *offset, vm_size_t size, vm_object_t *object, int nprot);
int	uvm_tools_ioctl(struct uvm_fd *fd, uint32_t request, void *user_ptr);

/* uvm_faults.c */
void	uvm_gpu_fault_buffers_init(struct uvm_gpu *gpu);
NV_STATUS uvm_gpu_fault_buffers_start(struct uvm_gpu *gpu);
void	uvm_gpu_fault_buffers_stop(struct uvm_gpu *gpu);
void	uvm_gpu_replayable_intr_enable(struct uvm_gpu *gpu);
void	uvm_gpu_replayable_intr_disable(struct uvm_gpu *gpu);

#endif /* _UVM_H_ */
