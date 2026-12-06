/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 SkunkWerks, GmbH
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_page_tree_types.h - page tables, page trees and PTE ranges (05)
 */

#ifndef _UVM_PAGE_TREE_TYPES_H_
#define	_UVM_PAGE_TREE_TYPES_H_

#include "uvm_base.h"
#include "nvidia/channel/uvm_channel_types.h"

/* ---- page trees (05) ---- */

struct uvm_page_tree;

struct uvm_page_table {
	void			*kva;
	bus_dmamap_t		map;
	bus_addr_t		bus;		/* GPU-visible address of the table */
	uint32_t		depth;
	uint64_t		page_size;	/* at the PTE level: 4K or 64K; 0 otherwise */
	uint32_t		entries;
	uint32_t		bytes;
	u_int			refs;		/* children plus PTE ranges */
	struct uvm_page_table	*parent;
	uint32_t		parent_index;
	int			parent_half;	/* dual level: 0 big, 1 small; else -1 */
	struct uvm_page_table	**children;	/* entries (x2 at the dual level) */
	uint64_t		va_base;
};

struct uvm_page_tree {
	struct uvm_gpu		*gpu;
	uint32_t		mmu_version;
	struct sx		lock;
	struct uvm_page_table	*root;
	uint64_t		root_rm_mask;	/* root indexes RM filled at hand-over */
	struct uvm_tracker	tracker;
	bool			is_user;
};

struct uvm_pt_range {
	struct uvm_page_tree	*tree;
	struct uvm_page_table	*table;
	uint32_t		start_index;
	uint32_t		count;
	uint64_t		page_size;
	uint64_t		va_start;
};

NV_STATUS uvm_page_tree_create(struct uvm_gpu *gpu, bool is_user, struct uvm_page_tree **out);
void	uvm_page_tree_destroy(struct uvm_page_tree *tree);
struct uvm_pdb uvm_page_tree_pdb(const struct uvm_page_tree *tree);
NV_STATUS uvm_page_tree_record_rm_root(struct uvm_page_tree *tree);
NV_STATUS uvm_page_tree_get_ptes(struct uvm_page_tree *tree, uint64_t page_size, uint64_t va, uint64_t size,
    struct uvm_pt_range *range);
void	uvm_page_tree_put_ptes(struct uvm_page_tree *tree, struct uvm_pt_range *range);
NV_STATUS uvm_page_tree_write_ptes(struct uvm_page_tree *tree, struct uvm_pt_range *range,
    uint32_t first, const uint64_t *ptes, uint32_t count, uvm_membar_t membar, struct uvm_tracker *tracker);
NV_STATUS uvm_page_tree_clear_ptes(struct uvm_page_tree *tree, struct uvm_pt_range *range,
    uvm_membar_t membar, struct uvm_tracker *tracker);
uint64_t uvm_page_tree_invalid_pte(const struct uvm_page_tree *tree, uint64_t page_size);
uint64_t uvm_page_tree_sparse_pte(const struct uvm_page_tree *tree);
uint64_t uvm_page_tree_sked_pte(const struct uvm_page_tree *tree);
uint64_t uvm_page_tree_pte(const struct uvm_page_tree *tree, uint64_t addr, uvm_aperture_t ap,
    uvm_prot_t prot, bool uncached);

/* a vector of PTE ranges covering [va, va+size) at one page size (05 section 2) */
struct uvm_pt_range_vec {
	struct uvm_pt_range	*ranges;
	unsigned		count;
	uint64_t		va;
	uint64_t		size;
	uint64_t		page_size;
};

NV_STATUS uvm_pt_range_vec_init(struct uvm_page_tree *tree, uint64_t va, uint64_t size, uint64_t page_size,
    bool intr, struct uvm_pt_range_vec *vec);
void	uvm_pt_range_vec_deinit(struct uvm_page_tree *tree, struct uvm_pt_range_vec *vec);
NV_STATUS uvm_pt_range_vec_write(struct uvm_page_tree *tree, struct uvm_pt_range_vec *vec, const uint64_t *ptes,
    uvm_membar_t membar, struct uvm_tracker *tracker);
NV_STATUS uvm_pt_range_vec_write_same(struct uvm_page_tree *tree, struct uvm_pt_range_vec *vec, uint64_t pte,
    uvm_membar_t membar, struct uvm_tracker *tracker);
NV_STATUS uvm_pt_range_vec_clear(struct uvm_page_tree *tree, struct uvm_pt_range_vec *vec, uvm_membar_t membar,
    struct uvm_tracker *tracker);
NV_STATUS uvm_pt_range_vec_clear_sub(struct uvm_page_tree *tree, struct uvm_pt_range_vec *vec, uint64_t va,
    uint64_t size, uvm_membar_t membar, struct uvm_tracker *tracker);

#endif /* _UVM_PAGE_TREE_TYPES_H_ */
