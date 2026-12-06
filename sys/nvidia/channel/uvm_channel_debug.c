/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 SkunkWerks, GmbH
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_channel_debug.c - hw.nvidia_uvm.debug_push diagnostics: the method stream, GPFIFO entry and channel state of the first pushes (reads state only)
 */

#include "nvidia/channel/uvm_channel_priv.h"

/*
 * hw.nvidia_uvm.debug_push diagnostics: the method stream, GPFIFO entry,
 * GP_PUT and doorbell of the first N pushes, and the GPU VAs involved.
 * Reads state only; it never changes what is sent to the GPU.
 */
static unsigned uvm_debug_pushes_logged;

/* count one push as logged: the limit lives in uvm_debug_push_enabled, so only this file changes the counter */
void
uvm_debug_push_done(void)
{
	uvm_debug_pushes_logged++;
}

bool
uvm_debug_push_enabled(void)
{
	return (uvm.debug_push > 0 && uvm_debug_pushes_logged < (unsigned)uvm.debug_push &&
	    uvm_debug_pushes_logged < UVM_DEBUG_PUSH_MAX);
}

void
uvm_debug_log_stream(const struct uvm_channel *ch, const struct uvm_push *push, uint32_t words)
{
	char line[200];
	uint32_t pos = 0;
	size_t used;

	uvm_log("debug_push: ch%u push #%u: pushbuffer slot %d va %#jx, %u words", ch->index,
	    uvm_debug_pushes_logged, push->slot, (uintmax_t)push->gpu_va, words);
	while (pos < words) {
		used = uvm_debug_describe_method(line, sizeof(line), push->begin + pos, words - pos);
		uvm_log("debug_push:   +%#06x  %s", pos * 4, line);
		pos += (uint32_t)used;
	}
}

void
uvm_debug_log_gpfifo(const struct uvm_channel *ch, uint32_t index, uint64_t entry)
{
	char line[200];

	uvm_debug_describe_gpfifo(line, sizeof(line), entry);
	uvm_log("debug_push: ch%u GPFIFO[%u] @cpu %p = %s", ch->index, index,
	    (const void *)&ch->info.gpFifoEntries[index], line);
}

void
uvm_debug_log_channel(const struct uvm_channel *ch)
{
	const UvmGpuChannelInfo *i = &ch->info;

	uvm_log("debug_push: ch%u hw runlist %u channel %u class %#x: GPFIFO va %#jx (cpu %p, %u entries), "
	    "GP_PUT va %#jx (cpu %p), GP_GET va %#jx, doorbell va %#jx cpu %p token %#x, dummy BAR1 %p",
	    ch->index, i->hwRunlistId, i->hwChannelId, i->channelClassNum, (uintmax_t)i->gpFifoGpuVa,
	    (volatile void *)i->gpFifoEntries, i->numGpFifoEntries, (uintmax_t)i->gpPutGpuVa,
	    (volatile void *)i->gpPut,
	    (uintmax_t)i->gpGetGpuVa, (uintmax_t)i->workSubmissionOffsetGpuVa,
	    (volatile void *)i->workSubmissionOffset, i->workSubmissionToken,
	    (volatile void *)i->dummyBar1Mapping);
	uvm_log("debug_push: ch%u tracking semaphore va %#jx cpu %p; pushbuffer va %#jx cpu %p size %#x; "
	    "GPFIFO in %s memory", ch->index, (uintmax_t)ch->sema_gpu_va, (volatile void *)ch->sema_cpu,
	    (uintmax_t)ch->mgr->pb.gpu_va, (void *)ch->mgr->pb.cpu, UVM_PUSHBUFFER_SIZE,
	    ch->mgr->gpfifo_sysmem ? "system" : "video");
}
