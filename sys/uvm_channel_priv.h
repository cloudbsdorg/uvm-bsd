/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 SkunkWerks, GmbH
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_channel_priv.h - what the channel files share (they were file-local before uvm_channel.c was split by concern)
 */

#ifndef UVM_CHANNEL_PRIV_H
#define UVM_CHANNEL_PRIV_H

/*
 * Phase-1 shape.  One channel pool on one copy engine (the first usable one: supported, not synchronous with
 * graphics, able to reach system memory), two channels, serving every channel type; the preference table of
 * 04 section 2 is a performance refinement for a later phase.  The pushbuffer is 16 MB of RM system memory,
 * divided into 128 slots of the maximum push size (128 KB): a push takes one slot and the slot returns when
 * the push's tracking value completes.  That is simpler than the chunk rings the spec describes and keeps
 * every property the rest of the module relies on (pushes never wrap, at most one push per slot, space
 * returned by completion).
 *
 * GPFIFO and PUT live in system memory by default (tunable): the CPU then writes them with ordinary stores,
 * reads the dummy BAR1 word so posted writes to the GPU have landed, and rings the doorbell after a full
 * barrier.  The helpers below were file-local before uvm_channel.c was split by concern.
 */

#include "uvm.h"
#include "uvm_debug.h"

#define	UVM_CHANNEL_INIT_WORDS	16

/* the number of pushes the hw.nvidia_uvm.debug_push diagnostics have logged so far */
extern unsigned uvm_debug_pushes_logged;

/*
 * order the CPU's writes to the pushbuffer, GPFIFO and GP_PUT before the doorbell write: a dsb sy on arm64,
 * since the doorbell is Device memory, a full barrier elsewhere
 */
static inline void
uvm_doorbell_barrier(void)
{
#if defined(__aarch64__)
	__asm __volatile("dsb sy" ::: "memory");
#else
	mb();
#endif
}

NV_STATUS uvm_channel_wait_value(struct uvm_channel *ch, uint64_t value);
void uvm_debug_log_gpfifo(const struct uvm_channel *ch, uint32_t index, uint64_t entry);
void uvm_debug_log_stream(const struct uvm_channel *ch, const struct uvm_push *push, uint32_t words);
bool uvm_debug_push_enabled(void);
int uvm_pushbuffer_alloc_slot(struct uvm_pushbuffer *pb);
NV_STATUS uvm_push_begin_on(struct uvm_channel *ch, struct uvm_push *push, const struct uvm_tracker *acquire);
NV_STATUS uvm_channel_init_probe(struct uvm_channel *ch);
void uvm_debug_log_channel(const struct uvm_channel *ch);

#endif /* UVM_CHANNEL_PRIV_H */
