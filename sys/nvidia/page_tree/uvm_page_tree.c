/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_page_tree.c - page trees: the PTE kinds, the page directory base, create, destroy and put of PTE ranges (05)
 */

#include "uvm.h"
#include <sys/signalvar.h>
#include "nvidia/page_tree/uvm_pt_refs.h"
#include "nvidia/page_tree/uvm_page_tree_priv.h"

uint64_t
uvm_page_tree_invalid_pte(const struct uvm_page_tree *tree, uint64_t page_size)
{
	if (page_size == UVM_PAGE_SIZE_64K && tree->mmu_version == UVM_MMU_VERSION_2)
		return (uvm_pte2_pte_invalid());
	return (0);
}

uint64_t
uvm_page_tree_sparse_pte(const struct uvm_page_tree *tree)
{
	return (tree->mmu_version == UVM_MMU_VERSION_3 ? uvm_pte3_pte_sparse() : uvm_pte2_pte_sparse());
}

uint64_t
uvm_page_tree_sked_pte(const struct uvm_page_tree *tree)
{
	return (tree->mmu_version == UVM_MMU_VERSION_3 ? uvm_pte3_pte_sked() : uvm_pte2_pte_sked());
}

uint64_t
uvm_page_tree_pte(const struct uvm_page_tree *tree, uint64_t addr, uvm_aperture_t ap, uvm_prot_t prot,
    bool uncached)
{
	if (tree->mmu_version == UVM_MMU_VERSION_3)
		return (uvm_pte3_pte(addr, ap, prot, uncached, 0));
	return (uvm_pte2_pte(addr, ap, prot, uncached));
}

struct uvm_pdb
uvm_page_tree_pdb(const struct uvm_page_tree *tree)
{
	struct uvm_pdb pdb;

	pdb.phys = uvm_pt_gpu_addr(tree, tree->root);
	pdb.vidmem = 0;
	return (pdb);
}

NV_STATUS
uvm_page_tree_create(struct uvm_gpu *gpu, bool is_user, struct uvm_page_tree **out)
{
	struct uvm_page_tree *tree;

	tree = malloc(sizeof(*tree), M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	tree->gpu = gpu;
	tree->mmu_version = gpu->mmu_version;
	tree->is_user = is_user;
	sx_init(&tree->lock, "nvidia_uvm_page_tree");
	uvm_tracker_init(&tree->tracker);
	tree->root = uvm_pt_alloc(tree, 0, 0, NULL, 0, -1, 0);
	if (tree->root == NULL) {
		uvm_tracker_deinit(&tree->tracker);
		sx_destroy(&tree->lock);
		free(tree, M_NVIDIA_UVM);
		return (NV_ERR_NO_MEMORY);
	}
	tree->root->refs = 1;
	if (uvm_tracker_wait(&tree->tracker) != NV_OK) {
		uvm_page_tree_destroy(tree);
		return (uvm_global_status());
	}
	*out = tree;
	return (NV_OK);
}

/*
 * uvm_page_tree_record_rm_root - after the page directory hand-over RM has
 * copied its own top-level entries into our root (02 section 3.5); read
 * them back and mark their indexes as RM's.
 */
NV_STATUS
uvm_page_tree_record_rm_root(struct uvm_page_tree *tree)
{
	const volatile uint64_t *root = tree->root->kva;
	uint32_t i, esize = uvm_mmu_entry_size(tree->mmu_version, 0) / 8;

	tree->root_rm_mask = 0;
	for (i = 0; i < tree->root->entries; i++) {
		if (root[i * esize] != 0 && tree->root->children[i] == NULL)
			tree->root_rm_mask |= 1ULL << i;
	}
	if (tree->root_rm_mask != 0)
		uvm_log("page tree: RM owns root entries %#jx after the hand-over", (uintmax_t)tree->root_rm_mask);
	return (NV_OK);
}

void
uvm_page_tree_destroy(struct uvm_page_tree *tree)
{
	if (tree == NULL)
		return;
	(void)uvm_tracker_wait(&tree->tracker);
	if (tree->root != NULL) {
		if (tree->root->refs != 1)
			uvm_log("page tree destroyed with %u references on the root", tree->root->refs);
		uvm_pt_free_memory(tree, tree->root);
	}
	uvm_tracker_deinit(&tree->tracker);
	sx_destroy(&tree->lock);
	free(tree, M_NVIDIA_UVM);
}

/*
 * uvm_page_tree_get_ptes - the PTE table and entry run covering [va,
 * va+size) at `page_size`; the run must lie within one table.  Directories
 * on the path are created as needed.  Caller holds tree->lock.
 */
NV_STATUS
uvm_page_tree_get_ptes(struct uvm_page_tree *tree, uint64_t page_size, uint64_t va, uint64_t size,
    struct uvm_pt_range *range)
{
	struct uvm_page_table *t = tree->root, *child;
	uint32_t pte_depth = uvm_mmu_pte_depth(tree->mmu_version, page_size);
	uint32_t dual = uvm_mmu_dual_depth(tree->mmu_version);
	uint32_t depth, index, first, last;
	NV_STATUS status;

	if (size == 0 || (va & (page_size - 1)) != 0 || (size & (page_size - 1)) != 0)
		return (NV_ERR_INVALID_ADDRESS);
	sx_assert(&tree->lock, SA_XLOCKED);
	t->refs++;
	for (depth = 0; depth < pte_depth; depth++) {
		int half = -1;

		index = uvm_mmu_index(tree->mmu_version, depth, va, page_size);
		if (depth == dual)
			half = page_size == UVM_PAGE_SIZE_64K ? 0 : 1;
		child = uvm_pt_child(tree, t, index, half, page_size, &status);
		if (child == NULL) {
			uvm_pt_put(tree, t);
			return (status);
		}
		/* the parent's reference is now carried by the child's existence */
		if (t != tree->root)
			t->refs--;
		else
			tree->root->refs--;
		t = child;
	}
	first = uvm_mmu_index(tree->mmu_version, pte_depth, va, page_size);
	last = uvm_mmu_index(tree->mmu_version, pte_depth, va + size - 1, page_size);
	if (last < first || last >= t->entries) {
		uvm_pt_put(tree, t);
		return (NV_ERR_INVALID_ADDRESS);
	}
	range->tree = tree;
	range->table = t;
	range->start_index = first;
	range->count = last - first + 1;
	range->page_size = page_size;
	range->va_start = va;
	return (NV_OK);
}

void
uvm_page_tree_put_ptes(struct uvm_page_tree *tree, struct uvm_pt_range *range)
{
	sx_assert(&tree->lock, SA_XLOCKED);
	if (range->table == NULL)
		return;
	uvm_pt_put(tree, range->table);
	range->table = NULL;
}

/*
 * uvm_page_tree_write_ptes - write `count` entries starting at index
 * `first` of the range's table.  At the dual level each PTE occupies a
 * 16-byte entry (the PTE in the big half, the small half 0).
 */
NV_STATUS
uvm_page_tree_write_ptes(struct uvm_page_tree *tree, struct uvm_pt_range *range, uint32_t first,
    const uint64_t *ptes, uint32_t count, uvm_membar_t membar, struct uvm_tracker *tracker)
{
	struct uvm_page_table *t = range->table;
	uint32_t esize = uvm_mmu_entry_size(tree->mmu_version, t->depth);
	uint32_t index = range->start_index + first;
	uint64_t va = range->va_start + (uint64_t)first * range->page_size;
	uint64_t *buf;
	NV_STATUS status;
	uint32_t i, chunk, done = 0;
	const uint32_t max_entries = (UVM_PUSH_INLINE_MAX_WORDS * 4) / 16;

	sx_assert(&tree->lock, SA_XLOCKED);
	if (first + count > range->count)
		return (NV_ERR_INVALID_ARGUMENT);
	buf = malloc(max_entries * esize, M_NVIDIA_UVM, M_WAITOK);
	while (done < count) {
		(void)uvm_pt_yield(false);
		chunk = count - done;
		if (chunk > max_entries)
			chunk = max_entries;
		for (i = 0; i < chunk; i++) {
			if (esize == 16) {
				buf[2 * i] = ptes[done + i];
				buf[2 * i + 1] = 0;
			} else {
				buf[i] = ptes[done + i];
			}
		}
		struct uvm_pt_inval inv = { t->depth, va + (uint64_t)done * range->page_size,
		    (uint64_t)chunk * range->page_size, membar };

		status = uvm_pt_write(tree, t, (index + done) * esize, buf, (size_t)chunk * esize, &inv, tracker);
		if (status != NV_OK) {
			free(buf, M_NVIDIA_UVM);
			return (status);
		}
		done += chunk;
	}
	free(buf, M_NVIDIA_UVM);
	return (NV_OK);
}

NV_STATUS
uvm_page_tree_clear_ptes(struct uvm_page_tree *tree, struct uvm_pt_range *range, uvm_membar_t membar,
    struct uvm_tracker *tracker)
{
	uint64_t *ptes;
	uint64_t inv = uvm_page_tree_invalid_pte(tree, range->page_size);
	NV_STATUS status;
	uint32_t i;

	ptes = malloc(sizeof(uint64_t) * range->count, M_NVIDIA_UVM, M_WAITOK);
	for (i = 0; i < range->count; i++)
		ptes[i] = inv;
	status = uvm_page_tree_write_ptes(tree, range, 0, ptes, range->count, membar, tracker);
	free(ptes, M_NVIDIA_UVM);
	return (status);
}
