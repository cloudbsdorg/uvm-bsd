/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 SkunkWerks, GmbH
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_base.h - the kernel includes, logging, processor ids and the GPU mask every UVM header builds on
 */

#ifndef _UVM_BASE_H_
#define	_UVM_BASE_H_

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/malloc.h>
#include <sys/lock.h>
#include <sys/mutex.h>
#include <sys/sx.h>
#include <sys/queue.h>
#include <sys/tree.h>
#include <sys/taskqueue.h>
#include <sys/conf.h>
#include <sys/bus.h>
#include <sys/proc.h>
#include <machine/bus.h>
#include <machine/atomic.h>
#include <vm/vm.h>
#include <vm/pmap.h>
#include <vm/vm_map.h>
#include <vm/vm_extern.h>

#include "core/uvm_core_range.h"
#include "uvm_managed_state.h"
#include "core/uvm_core_group.h"
#include "core/uvm_core_device.h"

#include "nvidia/ioctl/nvidia_uvm_ioctl.h"
#include "uvm_compat.h"
#include "nvidia/gpu/nvidia_uvm_rm.h"
#include "nvidia/hal/uvm_hal_methods.h"
#include "nvidia/page_tree/uvm_pte.h"
#include "uvm_mm_state.h"
#include "uvm_unload_state.h"
#include "nvidia/gpu/uvm_fb_state.h"
#include "nvidia/page_tree/uvm_pt_loop.h"

MALLOC_DECLARE(M_NVIDIA_UVM);

#define	UVM_NAME	"nvidia-uvm"

/* diagnostics: every message carries the module name; "once" variants cannot flood */
#define	uvm_log(fmt, ...)	printf(UVM_NAME ": " fmt "\n", ##__VA_ARGS__)
#define	uvm_log_ratelimited(fmt, ...) do {				\
	static struct timeval __lasttv;					\
	static int __curpps;						\
	if (ppsratecheck(&__lasttv, &__curpps, 4))			\
		uvm_log(fmt, ##__VA_ARGS__);				\
} while (0)
/* at most one line per call site every UVM_LOG_SLOW_SECS: for messages a client can provoke in a loop (#2295) */
#define	uvm_log_slow(fmt, ...) do {					\
	static struct timeval __slowtv;					\
	static const struct timeval __slowint = { UVM_LOG_SLOW_SECS, 0 };	\
	struct timeval __slownow;					\
									\
	getmicrouptime(&__slownow);					\
	if (uvm_ratelimit_ok(&__slowtv, &__slowint, &__slownow))	\
		uvm_log(fmt, ##__VA_ARGS__);				\
} while (0)

/* processor ids: 0 is the CPU, GPUs are 1..UVM_MAX_GPUS (03 section 1) */
typedef uint16_t uvm_gpu_id_t;
#define	UVM_ID_CPU		0
#define	UVM_ID_GPU_FIRST	1
#define	UVM_ID_GPU_LAST		UVM_MAX_GPUS

/* a bitmap over GPU ids 1..256: the core's id mask, under the module's names for it */
struct uvm_gpu_mask {
	struct uvm_core_id_mask	ids;
};

static inline void
uvm_gpu_mask_set(struct uvm_gpu_mask *m, uvm_gpu_id_t id)
{
	uvm_core_id_mask_set(&m->ids, id);
}

static inline void
uvm_gpu_mask_clear(struct uvm_gpu_mask *m, uvm_gpu_id_t id)
{
	uvm_core_id_mask_clear(&m->ids, id);
}

static inline bool
uvm_gpu_mask_test(const struct uvm_gpu_mask *m, uvm_gpu_id_t id)
{
	return (uvm_core_id_mask_test(&m->ids, id));
}

static inline bool
uvm_uuid_eq(const NvProcessorUuid *a, const NvProcessorUuid *b)
{
	return (memcmp(a->uuid, b->uuid, sizeof(a->uuid)) == 0);
}

#endif /* _UVM_BASE_H_ */
