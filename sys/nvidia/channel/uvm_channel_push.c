/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 SkunkWerks, GmbH
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_channel_push.c - pushes: begin, inline data, end and wait (04 section 2.2)
 */

#include "nvidia/channel/uvm_channel_priv.h"

/*
 * uvm_channel_reserve - take one GPFIFO entry on a channel if one is
 * free: available = N - 1 (the sentinel) - pending - reserved.
 */
static bool
uvm_channel_reserve(struct uvm_channel *ch)
{
	bool ok;

	mtx_lock(&ch->lock);
	ok = ch->initialised && ch->pending + ch->reserved + 1 < ch->num_gpfifo;
	if (ok)
		ch->reserved++;
	mtx_unlock(&ch->lock);
	return (ok);
}

NV_STATUS
uvm_push_begin_on(struct uvm_channel *ch, struct uvm_push *push, const struct uvm_tracker *acquire)
{
	struct uvm_channel_manager *mgr = ch->mgr;
	sbintime_t deadline = sbinuptime() + SBT_1MS * (sbintime_t)uvm.wait_timeout_ms;
	int slot;
	unsigned i;

	/* a GPFIFO entry, waiting for completions when the ring is full */
	while (!uvm_channel_reserve(ch)) {
		uvm_channel_update_progress(ch);
		if (uvm_channel_check_errors(mgr->gpu) != NV_OK)
			return (uvm_global_status());
		if (sbinuptime() > deadline)
			return (NV_ERR_TIMEOUT);
		pause_sbt("uvmgpf", SBT_1US * 50, 0, C_HARDCLOCK);
	}
	/* a pushbuffer slot */
	while ((slot = uvm_pushbuffer_alloc_slot(&mgr->pb)) < 0) {
		for (i = 0; i < mgr->nchannels; i++)
			uvm_channel_update_progress(&mgr->channels[i]);
		if (uvm_channel_check_errors(mgr->gpu) != NV_OK || sbinuptime() > deadline) {
			mtx_lock(&ch->lock);
			ch->reserved--;
			mtx_unlock(&ch->lock);
			return (uvm_global_status() != NV_OK ? uvm_global_status() : NV_ERR_TIMEOUT);
		}
		pause_sbt("uvmpbs", SBT_1US * 50, 0, C_HARDCLOCK);
	}
	push->channel = ch;
	push->slot = slot;
	push->begin = (uint32_t *)(mgr->pb.cpu + (size_t)slot * UVM_PUSH_MAX_SIZE);
	push->next = push->begin;
	/* room for the end-of-push semaphore release */
	push->end = push->begin + UVM_PUSH_MAX_WORDS - UVM_CE_SEM_MAX_WORDS - 2;
	push->gpu_va = mgr->pb.gpu_va + (uint64_t)slot * UVM_PUSH_MAX_SIZE;
	push->membar = UVM_MEMBAR_SYS;
	push->value = 0;

	/* acquire the tracker: wait on other channels' values still pending (same channel is in order) */
	if (acquire != NULL) {
		for (i = 0; i < acquire->count; i++) {
			struct uvm_channel *other = acquire->entries[i].channel;
			uint64_t v = acquire->entries[i].value;

			if (other == ch || uvm_channel_value_complete(other, v))
				continue;
			UVM_PUSH(push, uvm_host_semaphore_acquire, other->sema_gpu_va, (uint32_t)v);
		}
	}
	return (NV_OK);
}

NV_STATUS
uvm_push_begin(struct uvm_gpu *gpu, struct uvm_push *push, const struct uvm_tracker *acquire)
{
	struct uvm_channel_manager *mgr = gpu->chmgr;
	struct uvm_channel *ch;

	if (mgr == NULL || mgr->nchannels == 0)
		return (NV_ERR_INVALID_STATE);
	if (uvm_global_status() != NV_OK)
		return (uvm_global_status());
	ch = &mgr->channels[mgr->next_channel % mgr->nchannels];
	mgr->next_channel++;
	return (uvm_push_begin_on(ch, push, acquire));
}

/*
 * uvm_push_inline_data - place data inside the push behind a NOP header
 * (the GPU skips it) and return its GPU VA, for a copy from the pushbuffer.
 * Data is padded to 4 bytes; at most UVM_PUSH_INLINE_MAX_WORDS words.
 */
void
uvm_push_inline_data(struct uvm_push *push, const void *data, size_t bytes, uint64_t *gpu_va_out)
{
	size_t words = (bytes + 3) / 4;
	uint32_t *w;

	KASSERT(words <= UVM_PUSH_INLINE_MAX_WORDS, ("inline data too large"));
	w = uvm_push_space(push, 1 + words);
	uvm_host_nop_header(w, (uint32_t)words);
	memcpy(w + 1, data, bytes);
	if (bytes & 3)
		memset((uint8_t *)(w + 1) + bytes, 0, 4 - (bytes & 3));
	*gpu_va_out = push->gpu_va + (uint64_t)((uint8_t *)(w + 1) - (uint8_t *)push->begin);
}

/*
 * uvm_push_end_common - append the tracking semaphore release, write the
 * GPFIFO entry, PUT and the doorbell (04 section 1.2 and 2.2).  The release
 * is a copy-engine release (the spec's end-of-push); the probe variant uses
 * a host-class release so a channel can be exercised without any copy-engine
 * method (hw.nvidia_uvm.init_probe).
 */
static void
uvm_push_end_common(struct uvm_push *push, bool host_sem)
{
	struct uvm_channel *ch = push->channel;
	struct uvm_gpfifo_entry_state *e;
	uint64_t value, entry;
	uint32_t *w, words;
	size_t n;
	bool dbg = uvm_debug_push_enabled();

	mtx_lock(&ch->lock);
	value = ++ch->queued_value;
	push->end = push->begin + UVM_PUSH_MAX_WORDS;
	w = uvm_push_space(push, UVM_CE_SEM_MAX_WORDS);
	if (host_sem)
		n = uvm_host_semaphore_release(w, ch->sema_gpu_va, (uint32_t)value);
	else
		n = uvm_ce_semaphore_release(w, ch->sema_gpu_va, (uint32_t)value, UVM_MEMBAR_SYS);
	push->next = w + n;
	words = (uint32_t)(push->next - push->begin);

	e = &ch->entries[ch->cpu_put];
	e->tracking_value = value;
	e->pb_slot = push->slot;
	entry = uvm_gpfifo_entry(push->gpu_va, words);
	ch->info.gpFifoEntries[ch->cpu_put] = entry;
	if (dbg) {
		uvm_debug_log_stream(ch, push, words);
		uvm_debug_log_gpfifo(ch, ch->cpu_put, entry);
	}
	wmb();
	ch->cpu_put = (ch->cpu_put + 1) % ch->num_gpfifo;
	*ch->info.gpPut = ch->cpu_put;
	ch->pending++;
	ch->reserved--;
	/* posted writes to the GPU must have landed before the doorbell when PUT is in system memory */
	if (ch->info.dummyBar1Mapping != NULL)
		(void)*ch->info.dummyBar1Mapping;
	uvm_doorbell_barrier();
	if (dbg) {
		uvm_log("debug_push: ch%u GP_PUT <- %u (%s release value %ju), doorbell %p <- %#x", ch->index,
		    ch->cpu_put, host_sem ? "host" : "copy-engine", (uintmax_t)value,
		    (volatile void *)ch->info.workSubmissionOffset, ch->info.workSubmissionToken);
		uvm_debug_push_done();
	}
	*ch->info.workSubmissionOffset = ch->info.workSubmissionToken;
	uvm_doorbell_barrier();
	mtx_unlock(&ch->lock);
	push->value = value;
}

void
uvm_push_end(struct uvm_push *push)
{
	uvm_push_end_common(push, false);
}

void
uvm_push_end_host_sem(struct uvm_push *push)
{
	uvm_push_end_common(push, true);
}

NV_STATUS
uvm_push_wait(struct uvm_push *push)
{
	return (uvm_channel_wait_value(push->channel, push->value));
}

NV_STATUS
uvm_push_end_and_wait(struct uvm_push *push)
{
	uvm_push_end(push);
	return (uvm_push_wait(push));
}
