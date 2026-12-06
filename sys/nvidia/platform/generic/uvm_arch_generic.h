/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_arch_generic.h - the CPU-architecture hooks of the channel code for every architecture without a header of
 * its own (amd64 among them).
 */

#ifndef UVM_ARCH_GENERIC_H
#define UVM_ARCH_GENERIC_H

#include <machine/atomic.h>

/* order the CPU's writes to the pushbuffer, GPFIFO and GP_PUT before the doorbell write: a full barrier */
static inline void
uvm_doorbell_barrier(void)
{
	mb();
}

#endif /* UVM_ARCH_GENERIC_H */
