/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 SkunkWerks, GmbH
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_channel_progress.c - tracking semaphores, completion progress and the pushbuffer slots (04 sections 2.1 and 2.3)
 */

#include "nvidia/channel/uvm_channel_priv.h"

/*
 * uvm_channel_observe - fold the 32-bit payload the GPU released into the
 * 64-bit completed value: a payload below the mirror's low word means a
 * wrap; a jump above twice the largest GPFIFO count is corruption.
 * Caller holds ch->lock.
 */
static void
uvm_channel_observe(struct uvm_channel *ch)
{
	uint32_t payload = atomic_load_acq_32(ch->sema_cpu);
	uint64_t completed = ch->completed_value;
	uint32_t low = (uint32_t)completed;
	uint64_t next;

	if (payload == low)
		return;
	next = (completed & ~0xFFFFFFFFULL) | payload;
	if (payload < low)
		next += 1ULL << 32;
	if (next - completed > 2ULL * (1ULL << 20)) {
		uvm_global_set_fatal(NV_ERR_INVALID_STATE, "tracking semaphore jumped: GPU wrote a corrupt value");
		return;
	}
	ch->completed_value = next;
}

static void
uvm_pushbuffer_free_slot(struct uvm_pushbuffer *pb, int slot)
{
	mtx_lock(&pb->lock);
	pb->slot_busy[slot / 64] &= ~(1ULL << (slot % 64));
	mtx_unlock(&pb->lock);
}

/*
 * uvm_channel_update_progress - retire GPFIFO entries whose tracking value
 * the semaphore has passed, returning their pushbuffer slots; at most 8
 * per call so the pool lock is held briefly.
 */
void
uvm_channel_update_progress(struct uvm_channel *ch)
{
	int freed[8], nfreed = 0, i;

	mtx_lock(&ch->lock);
	uvm_channel_observe(ch);
	while (ch->pending > 0 && nfreed < 8) {
		struct uvm_gpfifo_entry_state *e = &ch->entries[ch->gpu_get];

		if (e->tracking_value > ch->completed_value)
			break;
		if (e->pb_slot >= 0)
			freed[nfreed++] = e->pb_slot;
		e->pb_slot = -1;
		ch->gpu_get = (ch->gpu_get + 1) % ch->num_gpfifo;
		ch->pending--;
	}
	mtx_unlock(&ch->lock);
	for (i = 0; i < nfreed; i++)
		uvm_pushbuffer_free_slot(&ch->mgr->pb, freed[i]);
}

bool
uvm_channel_value_complete(struct uvm_channel *ch, uint64_t value)
{
	bool done;

	mtx_lock(&ch->lock);
	uvm_channel_observe(ch);
	done = ch->completed_value >= value;
	mtx_unlock(&ch->lock);
	return (done);
}

/* an RM error notifier whose status half-word is non-zero: robust-channel recovery hit us */
static bool
uvm_channel_has_error(const struct uvm_channel *ch)
{
	return (ch->info.errorNotifier != NULL && ch->info.errorNotifier->status != 0);
}

NV_STATUS
uvm_channel_check_errors(struct uvm_gpu *gpu)
{
	unsigned i;

	if (gpu->chmgr == NULL)
		return (uvm_global_status());
	for (i = 0; i < gpu->chmgr->nchannels; i++) {
		if (uvm_channel_has_error(&gpu->chmgr->channels[i])) {
			uvm_global_set_fatal(NV_ERR_RC_ERROR, "RM reported a channel error on a UVM channel");
			break;
		}
	}
	return (uvm_global_status());
}

/*
 * uvm_channel_wait_value - spin and yield until the channel completed
 * `value`, a channel or global error is recorded, or the tunable timeout
 * passes (then a fatal error: a stuck UVM channel never recovers).
 */
NV_STATUS
uvm_channel_wait_value(struct uvm_channel *ch, uint64_t value)
{
	sbintime_t deadline = sbinuptime() + SBT_1MS * (sbintime_t)uvm.wait_timeout_ms;
	unsigned spins = 0;

	for (;;) {
		if (uvm_channel_value_complete(ch, value)) {
			uvm_channel_update_progress(ch);
			return (NV_OK);
		}
		if (uvm_channel_has_error(ch))
			uvm_global_set_fatal(NV_ERR_RC_ERROR, "RM reported a channel error on a UVM channel");
		if (uvm_global_status() != NV_OK)
			return (uvm_global_status());
		if (sbinuptime() > deadline) {
			uvm_global_set_fatal(NV_ERR_TIMEOUT, "a UVM channel did not complete its work in time");
			return (NV_ERR_TIMEOUT);
		}
		if (++spins < 1000)
			cpu_spinwait();
		else
			pause_sbt("uvmwait", SBT_1US * 50, 0, C_HARDCLOCK);
	}
}

int
uvm_pushbuffer_alloc_slot(struct uvm_pushbuffer *pb)
{
	unsigned i, b;

	mtx_lock(&pb->lock);
	for (i = 0; i < UVM_PUSHBUFFER_SLOTS; i++) {
		b = i / 64;
		if ((pb->slot_busy[b] & (1ULL << (i % 64))) == 0) {
			pb->slot_busy[b] |= 1ULL << (i % 64);
			mtx_unlock(&pb->lock);
			return ((int)i);
		}
	}
	mtx_unlock(&pb->lock);
	return (-1);
}
