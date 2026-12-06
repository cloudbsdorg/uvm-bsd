/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 SkunkWerks, GmbH
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_channel_types.h - trackers, the pushbuffer, channels and pushes (04 sections 1 and 2)
 */

#ifndef _UVM_CHANNEL_TYPES_H_
#define	_UVM_CHANNEL_TYPES_H_

#include "uvm_base.h"

/* ---- trackers (04 section 2.4) ---- */

struct uvm_channel;

struct uvm_tracker_entry {
	struct uvm_channel	*channel;
	uint64_t		value;
};

struct uvm_tracker {
	struct uvm_tracker_entry *entries;
	unsigned		count;
	unsigned		capacity;
	struct uvm_tracker_entry inline_entry;
};

void	uvm_tracker_init(struct uvm_tracker *t);
void	uvm_tracker_deinit(struct uvm_tracker *t);
int	uvm_tracker_add(struct uvm_tracker *t, struct uvm_channel *ch, uint64_t value);
int	uvm_tracker_add_tracker(struct uvm_tracker *dst, const struct uvm_tracker *src);
void	uvm_tracker_remove_completed(struct uvm_tracker *t);
NV_STATUS uvm_tracker_wait(struct uvm_tracker *t);

/* ---- pushbuffer, channels, pushes (04 sections 1 and 2) ---- */

#define	UVM_PUSHBUFFER_SIZE		(16u << 20)
#define	UVM_PUSH_MAX_SIZE		(128u << 10)
#define	UVM_PUSH_MAX_WORDS		(UVM_PUSH_MAX_SIZE / 4)
#define	UVM_PUSHBUFFER_SLOTS		(UVM_PUSHBUFFER_SIZE / UVM_PUSH_MAX_SIZE)
#define	UVM_PUSH_INLINE_MAX_WORDS	UVM_METHOD_MAX_COUNT
#define	UVM_CHANNELS_PER_POOL		2

struct uvm_gpu;
struct uvm_channel_manager;
struct uvm_core_device;
struct uvm_core_backend;

struct uvm_gpfifo_entry_state {
	uint64_t	tracking_value;
	int		pb_slot;	/* -1 when none */
};

struct uvm_channel {
	struct uvm_channel_manager *mgr;
	uvmGpuChannelHandle	rm_channel;
	UvmGpuChannelInfo	info;
	struct mtx		lock;		/* channel pool lock: GPFIFO bookkeeping, semaphore state */
	unsigned		index;
	uint32_t		num_gpfifo;
	uint32_t		cpu_put;
	uint32_t		gpu_get;	/* software view: oldest pending entry */
	uint32_t		pending;	/* entries written, not yet known complete */
	uint32_t		reserved;	/* entries reserved by pushes in progress */
	struct uvm_gpfifo_entry_state *entries;
	volatile uint32_t	*sema_cpu;	/* tracking semaphore word */
	uint64_t		sema_gpu_va;
	uint64_t		queued_value;	/* last value a finished push releases */
	uint64_t		completed_value;/* 64-bit mirror of the last payload seen */
	bool			initialised;
};

struct uvm_pushbuffer {
	UvmGpuPointer		gpu_va;
	uint8_t			*cpu;
	struct mtx		lock;
	uint64_t		slot_busy[(UVM_PUSHBUFFER_SLOTS + 63) / 64];
};

struct uvm_channel_manager {
	struct uvm_gpu		*gpu;
	struct uvm_pushbuffer	pb;
	uvmGpuTsgHandle		rm_tsg;
	uint32_t		ce_index;
	struct uvm_channel	channels[UVM_CHANNELS_PER_POOL];
	unsigned		nchannels;
	unsigned		next_channel;
	/* the page of tracking semaphores: RM system memory mapped on the GPU and the CPU */
	UvmGpuPointer		sema_gpu_va;
	volatile uint32_t	*sema_cpu;
	uint32_t		gpfifo_entries;
	bool			gpfifo_sysmem;	/* GPFIFO ring and PUT word in system memory */
};

struct uvm_push {
	struct uvm_channel	*channel;
	uint32_t		*begin;
	uint32_t		*next;
	uint32_t		*end;
	int			slot;
	uint64_t		gpu_va;		/* GPU VA of begin */
	uvm_membar_t		membar;		/* the membar the end-of-push flush uses */
	uint64_t		value;		/* tracking value once ended */
};

static inline uint32_t *
uvm_push_space(struct uvm_push *p, size_t words)
{
	uint32_t *w = p->next;

	KASSERT(p->next + words <= p->end, ("push overflow"));
	p->next += words;
	return (w);
}

#define	UVM_PUSH(p, fn, ...) do {					\
	uint32_t *__w = uvm_push_space((p), UVM_MEM_OP_MAX_WORDS + 8);	\
	size_t __n = fn(__w, ##__VA_ARGS__);				\
	(p)->next = __w + __n;						\
} while (0)

/* the GPU VA of the current write position of a push (for inline data) */
static inline uint64_t
uvm_push_current_gpu_va(const struct uvm_push *p)
{
	return (p->gpu_va + (uint64_t)((const uint8_t *)p->next - (const uint8_t *)p->begin));
}

int	uvm_channel_manager_create(struct uvm_gpu *gpu);
void	uvm_channel_manager_destroy(struct uvm_gpu *gpu);
NV_STATUS uvm_push_begin(struct uvm_gpu *gpu, struct uvm_push *push, const struct uvm_tracker *acquire);
void	uvm_push_end(struct uvm_push *push);
void	uvm_push_end_host_sem(struct uvm_push *push);
NV_STATUS uvm_push_wait(struct uvm_push *push);
NV_STATUS uvm_push_end_and_wait(struct uvm_push *push);
void	uvm_push_inline_data(struct uvm_push *push, const void *data, size_t bytes, uint64_t *gpu_va_out);
void	uvm_channel_update_progress(struct uvm_channel *ch);
bool	uvm_channel_value_complete(struct uvm_channel *ch, uint64_t value);
NV_STATUS uvm_channel_check_errors(struct uvm_gpu *gpu);

#endif /* _UVM_CHANNEL_TYPES_H_ */
