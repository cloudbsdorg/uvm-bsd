/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 SkunkWerks, GmbH
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_channel_tracker.c - trackers: sets of (channel, value) pairs a caller waits on (04 section 2.4)
 */

#include "nvidia/channel/uvm_channel_priv.h"

void
uvm_tracker_init(struct uvm_tracker *t)
{
	t->entries = &t->inline_entry;
	t->count = 0;
	t->capacity = 1;
}

void
uvm_tracker_deinit(struct uvm_tracker *t)
{
	if (t->entries != &t->inline_entry)
		free(t->entries, M_NVIDIA_UVM);
	uvm_tracker_init(t);
}

/*
 * uvm_tracker_add - record (channel, value), keeping the maximum per channel.
 * Time:  O(n) over the tracker's entries.
 */
int
uvm_tracker_add(struct uvm_tracker *t, struct uvm_channel *ch, uint64_t value)
{
	struct uvm_tracker_entry *n;
	unsigned i, cap;

	for (i = 0; i < t->count; i++) {
		if (t->entries[i].channel == ch) {
			if (t->entries[i].value < value)
				t->entries[i].value = value;
			return (0);
		}
	}
	if (t->count == t->capacity) {
		cap = t->capacity * 2;
		n = malloc(cap * sizeof(*n), M_NVIDIA_UVM, M_WAITOK);
		memcpy(n, t->entries, t->count * sizeof(*n));
		if (t->entries != &t->inline_entry)
			free(t->entries, M_NVIDIA_UVM);
		t->entries = n;
		t->capacity = cap;
	}
	t->entries[t->count].channel = ch;
	t->entries[t->count].value = value;
	t->count++;
	return (0);
}

int
uvm_tracker_add_tracker(struct uvm_tracker *dst, const struct uvm_tracker *src)
{
	unsigned i;

	for (i = 0; i < src->count; i++)
		uvm_tracker_add(dst, src->entries[i].channel, src->entries[i].value);
	return (0);
}

void
uvm_tracker_remove_completed(struct uvm_tracker *t)
{
	unsigned i = 0;

	while (i < t->count) {
		if (uvm_channel_value_complete(t->entries[i].channel, t->entries[i].value))
			t->entries[i] = t->entries[--t->count];
		else
			i++;
	}
}

NV_STATUS
uvm_tracker_wait(struct uvm_tracker *t)
{
	NV_STATUS status = NV_OK, s;
	unsigned i;

	for (i = 0; i < t->count; i++) {
		s = uvm_channel_wait_value(t->entries[i].channel, t->entries[i].value);
		if (s != NV_OK && status == NV_OK)
			status = s;
	}
	if (status == NV_OK)
		t->count = 0;
	return (status);
}
