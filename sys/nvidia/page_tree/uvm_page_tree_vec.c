/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_page_tree_vec.c - page table range vectors: the map, write and clear loops over the tables of a range
 */

#include "uvm.h"
#include <sys/signalvar.h>
#include "nvidia/page_tree/uvm_pt_refs.h"
#include "nvidia/page_tree/uvm_page_tree_priv.h"

/*
 * uvm_pt_range_vec_init - the PTE ranges covering [va, va+size) at one page
 * size, one per table the run touches (a table covers 2M of 4K or 64K
 * pages, 512M of 2M pages).
 */
struct uvm_pt_vec_kctx {
	struct uvm_page_tree	*tree;
	struct uvm_pt_range_vec	*vec;
	uint64_t		page_size;
};

static NV_STATUS
uvm_pt_vec_kget(void *ctx, unsigned n, uint64_t va, uint64_t piece)
{
	struct uvm_pt_vec_kctx *k = ctx;

	return (uvm_page_tree_get_ptes(k->tree, k->page_size, va, piece, &k->vec->ranges[n]));
}

static void
uvm_pt_vec_kput(void *ctx, unsigned n)
{
	struct uvm_pt_vec_kctx *k = ctx;

	uvm_page_tree_put_ptes(k->tree, &k->vec->ranges[n]);
}

static NV_STATUS
uvm_pt_vec_kyield(void *ctx, bool intr)
{
	(void)ctx;
	return (uvm_pt_yield(intr));
}

static const struct uvm_pt_vec_ops uvm_pt_vec_kops = { uvm_pt_vec_kget, uvm_pt_vec_kput, uvm_pt_vec_kyield };

/*
 * `intr`: stop on a pending signal (NV_ERR_SIGNAL_PENDING) after the first
 * table.  Pass false where the caller cannot undo a half-done operation,
 * such as the split of a partial unmap.
 */
NV_STATUS
uvm_pt_range_vec_init(struct uvm_page_tree *tree, uint64_t va, uint64_t size, uint64_t page_size, bool intr,
    struct uvm_pt_range_vec *vec)
{
	uint64_t table_span = page_size == UVM_PAGE_SIZE_2M ? (1ULL << 29) : (1ULL << 21);
	uint64_t end = va + size;
	struct uvm_pt_vec_kctx k = { tree, vec, page_size };
	unsigned n = 0;
	NV_STATUS status;

	memset(vec, 0, sizeof(*vec));
	if (size == 0 || end < va)
		return (NV_ERR_INVALID_ADDRESS);
	vec->va = va;
	vec->size = size;
	vec->page_size = page_size;
	vec->count = (unsigned)(((end - 1) / table_span) - (va / table_span) + 1);
	vec->ranges = malloc(sizeof(*vec->ranges) * vec->count, M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	sx_xlock(&tree->lock);
	status = uvm_pt_vec_build(&uvm_pt_vec_kops, &k, va, size, table_span, intr, &n);
	sx_xunlock(&tree->lock);
	if (status != NV_OK) {
		free(vec->ranges, M_NVIDIA_UVM);
		vec->ranges = NULL;
		vec->count = 0;
	}
	return (status);
}

void
uvm_pt_range_vec_deinit(struct uvm_page_tree *tree, struct uvm_pt_range_vec *vec)
{
	unsigned i;

	if (vec->ranges == NULL)
		return;
	sx_xlock(&tree->lock);
	for (i = 0; i < vec->count; i++)
		uvm_page_tree_put_ptes(tree, &vec->ranges[i]);
	sx_xunlock(&tree->lock);
	free(vec->ranges, M_NVIDIA_UVM);
	vec->ranges = NULL;
	vec->count = 0;
}

/* write the PTEs of the whole vector from a flat array (one per page) */
NV_STATUS
uvm_pt_range_vec_write(struct uvm_page_tree *tree, struct uvm_pt_range_vec *vec, const uint64_t *ptes,
    uvm_membar_t membar, struct uvm_tracker *tracker)
{
	unsigned i;
	uint64_t done = 0;
	NV_STATUS status = NV_OK;

	sx_xlock(&tree->lock);
	for (i = 0; i < vec->count && status == NV_OK; i++) {
		(void)uvm_pt_yield(false);
		status = uvm_page_tree_write_ptes(tree, &vec->ranges[i], 0, ptes + done, vec->ranges[i].count,
		    membar, tracker);
		done += vec->ranges[i].count;
	}
	sx_xunlock(&tree->lock);
	return (status);
}

NV_STATUS
uvm_pt_range_vec_write_same(struct uvm_page_tree *tree, struct uvm_pt_range_vec *vec, uint64_t pte,
    uvm_membar_t membar, struct uvm_tracker *tracker)
{
	uint64_t *ptes;
	uint64_t n = vec->size / vec->page_size, i;
	NV_STATUS status;

	ptes = malloc(sizeof(uint64_t) * n, M_NVIDIA_UVM, M_WAITOK);
	for (i = 0; i < n; i++) {
		if ((i & 0xfff) == 0)
			(void)uvm_pt_yield(false);
		ptes[i] = pte;
	}
	status = uvm_pt_range_vec_write(tree, vec, ptes, membar, tracker);
	free(ptes, M_NVIDIA_UVM);
	return (status);
}

NV_STATUS
uvm_pt_range_vec_clear(struct uvm_page_tree *tree, struct uvm_pt_range_vec *vec, uvm_membar_t membar,
    struct uvm_tracker *tracker)
{
	unsigned i;
	NV_STATUS status = NV_OK;

	sx_xlock(&tree->lock);
	for (i = 0; i < vec->count && status == NV_OK; i++) {
		(void)uvm_pt_yield(false);
		status = uvm_page_tree_clear_ptes(tree, &vec->ranges[i], membar, tracker);
	}
	sx_xunlock(&tree->lock);
	return (status);
}

/*
 * uvm_pt_range_vec_clear_sub - clear the PTEs of the pages of [va, va+size)
 * only, inside the vector's range; the pages outside keep their PTEs.  The
 * sub-range must be aligned to the vector's page size and lie inside the
 * vector, as one PTE covers one page.
 *
 * Time: O(ranges + pages cleared).  Space: O(pages of one table).
 */
NV_STATUS
uvm_pt_range_vec_clear_sub(struct uvm_page_tree *tree, struct uvm_pt_range_vec *vec, uint64_t va, uint64_t size,
    uvm_membar_t membar, struct uvm_tracker *tracker)
{
	uint64_t page_size = vec->page_size;
	uint64_t sub_first, sub_last;
	unsigned i;
	NV_STATUS status = NV_OK;

	if (vec->ranges == NULL || vec->count == 0 || page_size == 0)
		return (NV_ERR_INVALID_ADDRESS);
	if (size == 0 || (va & (page_size - 1)) != 0 || (size & (page_size - 1)) != 0)
		return (NV_ERR_INVALID_ADDRESS);
	if (va < vec->va || va + size > vec->va + vec->size)
		return (NV_ERR_INVALID_ADDRESS);
	sub_first = (va - vec->va) / page_size;
	sub_last = sub_first + size / page_size - 1;
	sx_xlock(&tree->lock);
	for (i = 0; i < vec->count && status == NV_OK; i++) {
		struct uvm_pt_range *pr = &vec->ranges[i];
		uint64_t pr_first = (pr->va_start - vec->va) / page_size;
		uint64_t pr_last = pr_first + pr->count - 1;
		uint64_t lo = pr_first > sub_first ? pr_first : sub_first;
		uint64_t hi = pr_last < sub_last ? pr_last : sub_last;
		uint64_t invalid = uvm_page_tree_invalid_pte(tree, pr->page_size);
		uint64_t *ptes;
		uint32_t j, count;

		if (lo > hi)
			continue;
		(void)uvm_pt_yield(false);
		count = (uint32_t)(hi - lo + 1);
		ptes = malloc(sizeof(uint64_t) * count, M_NVIDIA_UVM, M_WAITOK);
		for (j = 0; j < count; j++)
			ptes[j] = invalid;
		status = uvm_page_tree_write_ptes(tree, pr, (uint32_t)(lo - pr_first), ptes, count, membar, tracker);
		free(ptes, M_NVIDIA_UVM);
	}
	sx_xunlock(&tree->lock);
	return (status);
}
