/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_page_tree_priv.h - what the page tree files share
 */

#ifndef UVM_PAGE_TREE_PRIV_H
#define UVM_PAGE_TREE_PRIV_H

/*
 * Phase-1 shape: every table lives in system memory (the spec's
 * `uvm_page_table_location` fallback), allocated through the GPU's DMA tag
 * so the entries hold bus addresses, and every table is written by the copy
 * engine, never by the CPU: a new table is zeroed by a CE memset, PTEs
 * arrive as inline pushbuffer data copied to the table, and each write ends
 * with a system membar and a TLB invalidate (04 section 1.5).  Tables are
 * one 4K DMA page each, whatever their size (a 64K-page PTE table is 256
 * bytes; the rest of its page is unused), which keeps one allocation shape.
 *
 * Reference counts: a table holds one reference per child table and per
 * PTE range handed out; when the last goes, the parent's entry is written
 * invalid, the TLB is invalidated at the parent's level, and the memory is
 * freed after that push completes.
 */

#include "uvm.h"

static inline uvm_aperture_t
uvm_pt_aperture(void)
{
	return (UVM_APERTURE_SYS);
}

/* the GPU-visible address of a table's memory */
static inline uint64_t
uvm_pt_gpu_addr(const struct uvm_page_tree *tree, const struct uvm_page_table *t)
{
	return (uvm_gpu_dma_address(tree->gpu, t->bus));
}

/* the TLB invalidate that follows a table write: the level, the span, the membar */
struct uvm_pt_inval {
	uint32_t	depth;
	uint64_t	va;
	uint64_t	size;		/* 0: everything below the root */
	uvm_membar_t	membar;
};

struct uvm_page_table *uvm_pt_alloc(struct uvm_page_tree *tree, uint32_t depth, uint64_t page_size, struct uvm_page_table *parent,
    uint32_t parent_index, int half, uint64_t va_base);
struct uvm_page_table *uvm_pt_child(struct uvm_page_tree *tree, struct uvm_page_table *parent, uint32_t index, int half,
    uint64_t page_size, NV_STATUS *status);
void uvm_pt_free_memory(struct uvm_page_tree *tree, struct uvm_page_table *t);
void uvm_pt_put(struct uvm_page_tree *tree, struct uvm_page_table *t);
NV_STATUS uvm_pt_write(struct uvm_page_tree *tree, struct uvm_page_table *t, uint32_t off, const void *data,
    size_t bytes, const struct uvm_pt_inval *inv, struct uvm_tracker *tracker);
NV_STATUS uvm_pt_yield(bool intr);

#endif /* UVM_PAGE_TREE_PRIV_H */
