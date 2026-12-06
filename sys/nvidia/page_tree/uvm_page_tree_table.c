/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_page_tree_table.c - page tables: zeroing, freeing, writing a PDE and dropping a reference, with
 * the TLB invalidate that follows (05 section 2)
 */

#include "uvm.h"
#include <sys/signalvar.h>
#include "nvidia/page_tree/uvm_pt_refs.h"
#include "nvidia/page_tree/uvm_page_tree_priv.h"

/*
 * uvm_pt_yield - called between units of a long page-table loop (#2295).
 * Always lets other threads run; with `intr` it also reports a pending
 * signal (NV_ERR_SIGNAL_PENDING, the EINTR/ERESTART of sig_intr()), so a
 * map that cannot finish stops and the caller unwinds its page-table
 * references.  Clears and unmaps pass intr = false: stopping one would
 * leave PTEs pointing at memory the caller is about to free.
 */
NV_STATUS
uvm_pt_yield(bool intr)
{
	maybe_yield();
	if (intr && sig_intr() != 0)
		return (NV_ERR_SIGNAL_PENDING);
	return (NV_OK);
}

/*
 * uvm_pt_write - copy `bytes` of entry data to offset `off` of a table
 * through the copy engine (inline pushbuffer data, physical system-memory
 * destination), then the TLB invalidate `inv` describes.  Adds the push to
 * the tree's tracker and the caller's.
 */
NV_STATUS
uvm_pt_write(struct uvm_page_tree *tree, struct uvm_page_table *t, uint32_t off, const void *data,
    size_t bytes, const struct uvm_pt_inval *inv, struct uvm_tracker *tracker)
{
	uint32_t inval_depth = inv->depth;
	uint64_t va = inv->va, va_size = inv->size;
	uvm_membar_t membar = inv->membar;

	struct uvm_push push;
	struct uvm_gpu_address dst, src;
	struct uvm_pdb pdb = uvm_page_tree_pdb(tree);
	NV_STATUS status;
	uint32_t *w;
	uint64_t src_va;

	KASSERT(bytes <= UVM_PUSH_INLINE_MAX_WORDS * 4, ("page table write too large"));
	status = uvm_push_begin(tree->gpu, &push, &tree->tracker);
	if (status != NV_OK)
		return (status);
	uvm_push_inline_data(&push, data, bytes, &src_va);
	src.address = src_va;
	src.is_virtual = 1;
	src.aperture = UVM_APERTURE_SYS;
	dst.address = uvm_pt_gpu_addr(tree, t) + off;
	dst.is_virtual = 0;
	dst.aperture = uvm_pt_aperture();
	w = uvm_push_space(&push, uvm_ce_memcopy_words(bytes));
	push.next = w + uvm_ce_memcopy(w, &dst, &src, bytes, UVM_MEMBAR_SYS, 0);
	/* the MMU reads page tables through L2; the CE wrote around it: WFI + membar before the invalidate */
	UVM_PUSH(&push, uvm_host_wfi);
	UVM_PUSH(&push, uvm_host_membar, UVM_MEMBAR_SYS);
	if (va_size == 0)
		UVM_PUSH(&push, uvm_host_tlb_invalidate_all, &pdb, inval_depth, membar, tree->mmu_version);
	else
		UVM_PUSH(&push, uvm_host_tlb_invalidate_va, &pdb, inval_depth, va, va_size, membar,
		    tree->mmu_version);
	uvm_push_end(&push);
	uvm_tracker_add(&tree->tracker, push.channel, push.value);
	if (tracker != NULL)
		uvm_tracker_add(tracker, push.channel, push.value);
	return (NV_OK);
}

/* zero a new table with the copy engine so no stale L2 line can describe it */
static NV_STATUS
uvm_pt_zero(struct uvm_page_tree *tree, struct uvm_page_table *t)
{
	struct uvm_push push;
	struct uvm_gpu_address dst;
	NV_STATUS status;
	uint32_t *w;

	status = uvm_push_begin(tree->gpu, &push, &tree->tracker);
	if (status != NV_OK)
		return (status);
	dst.address = uvm_pt_gpu_addr(tree, t);
	dst.is_virtual = 0;
	dst.aperture = uvm_pt_aperture();
	w = uvm_push_space(&push, UVM_CE_MEMSET_MAX_WORDS(PAGE_SIZE));
	push.next = w + uvm_ce_memset_8(w, &dst, 0, PAGE_SIZE, UVM_MEMBAR_SYS);
	UVM_PUSH(&push, uvm_host_wfi);
	UVM_PUSH(&push, uvm_host_membar, UVM_MEMBAR_SYS);
	uvm_push_end(&push);
	uvm_tracker_add(&tree->tracker, push.channel, push.value);
	return (NV_OK);
}

struct uvm_page_table *
uvm_pt_alloc(struct uvm_page_tree *tree, uint32_t depth, uint64_t page_size, struct uvm_page_table *parent,
    uint32_t parent_index, int half, uint64_t va_base)
{
	struct uvm_page_table *t;
	NV_STATUS status;
	unsigned nchildren;

	t = malloc(sizeof(*t), M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	t->depth = depth;
	t->page_size = page_size;
	t->entries = uvm_mmu_entries(tree->mmu_version, depth, page_size);
	t->bytes = uvm_mmu_table_bytes(tree->mmu_version, depth, page_size);
	t->parent = parent;
	t->parent_index = parent_index;
	t->parent_half = half;
	t->va_base = va_base;
	if (depth < uvm_mmu_pte_depth(tree->mmu_version, UVM_PAGE_SIZE_4K)) {
		nchildren = t->entries * (depth == uvm_mmu_dual_depth(tree->mmu_version) ? 2 : 1);
		t->children = malloc(sizeof(*t->children) * nchildren, M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	}
	status = uvm_gpu_sysmem_alloc(tree->gpu, PAGE_SIZE, &t->kva, &t->map, &t->bus);
	if (status != NV_OK) {
		free(t->children, M_NVIDIA_UVM);
		free(t, M_NVIDIA_UVM);
		return (NULL);
	}
	if (uvm_pt_zero(tree, t) != NV_OK) {
		uvm_gpu_sysmem_free(tree->gpu, t->kva, t->map, PAGE_SIZE);
		free(t->children, M_NVIDIA_UVM);
		free(t, M_NVIDIA_UVM);
		return (NULL);
	}
	return (t);
}

void
uvm_pt_free_memory(struct uvm_page_tree *tree, struct uvm_page_table *t)
{
	uvm_gpu_sysmem_free(tree->gpu, t->kva, t->map, PAGE_SIZE);
	free(t->children, M_NVIDIA_UVM);
	free(t, M_NVIDIA_UVM);
}

/*
 * uvm_pt_write_pde - write the parent's entry for `child` (or an invalid
 * entry when child is NULL): a single 8-byte PDE, or the 16-byte dual PDE
 * whose two halves come from the parent's children array.
 */
static NV_STATUS
uvm_pt_write_pde(struct uvm_page_tree *tree, struct uvm_page_table *parent, uint32_t index, uvm_membar_t membar)
{
	uint64_t entry[2];
	uint32_t esize = uvm_mmu_entry_size(tree->mmu_version, parent->depth);
	uint64_t span = uvm_mmu_entry_span(tree->mmu_version, parent->depth);
	uint64_t va = parent->va_base + (uint64_t)index * span;

	if (esize == 16) {
		struct uvm_page_table *big = parent->children[2 * index];
		struct uvm_page_table *small = parent->children[2 * index + 1];
		uint64_t big_addr = big != NULL ? uvm_pt_gpu_addr(tree, big) : 0;
		uint64_t small_addr = small != NULL ? uvm_pt_gpu_addr(tree, small) : 0;

		if (tree->mmu_version == UVM_MMU_VERSION_3)
			uvm_pte3_dual_pde(entry, big_addr, uvm_pt_aperture(), small_addr, uvm_pt_aperture());
		else
			uvm_pte2_dual_pde(entry, big_addr, uvm_pt_aperture(), small_addr, uvm_pt_aperture());
	} else {
		struct uvm_page_table *child = parent->children[index];

		if (child == NULL)
			entry[0] = 0;
		else if (tree->mmu_version == UVM_MMU_VERSION_3)
			entry[0] = uvm_pte3_pde(uvm_pt_gpu_addr(tree, child), uvm_pt_aperture());
		else
			entry[0] = uvm_pte2_pde(uvm_pt_gpu_addr(tree, child), uvm_pt_aperture());
	}
	struct uvm_pt_inval inv = { parent->depth, va, span, membar };

	return (uvm_pt_write(tree, parent, index * esize, entry, esize, &inv, NULL));
}

/*
 * uvm_pt_child - the table under `parent` at `index` (and half, at the dual
 * level) covering `va`, created on demand with its PDE written after the
 * table is initialised.  Takes one reference on the child for the caller.
 */
struct uvm_page_table *
uvm_pt_child(struct uvm_page_tree *tree, struct uvm_page_table *parent, uint32_t index, int half,
    uint64_t page_size, NV_STATUS *status)
{
	struct uvm_page_table **slot;
	struct uvm_page_table *child;
	uint32_t child_depth = parent->depth + 1;
	uint64_t child_page_size = child_depth > uvm_mmu_dual_depth(tree->mmu_version) ? page_size : 0;
	uint64_t va = parent->va_base + (uint64_t)index * uvm_mmu_entry_span(tree->mmu_version, parent->depth);

	if (parent->depth == 0 && (tree->root_rm_mask & (1ULL << index)) != 0) {
		/* RM filled this root entry at the hand-over: not ours to replace */
		uvm_log_ratelimited("page tree: root entry %u belongs to RM; VA %#jx cannot be mapped", index,
		    (uintmax_t)va);
		*status = NV_ERR_INVALID_ADDRESS;
		return (NULL);
	}
	slot = &parent->children[half >= 0 ? 2 * index + half : index];
	child = *slot;
	if (child == NULL) {
		child = uvm_pt_alloc(tree, child_depth, child_page_size, parent, index, half, va);
		if (child == NULL) {
			*status = NV_ERR_NO_MEMORY;
			return (NULL);
		}
		*slot = child;
		parent->refs++;
		*status = uvm_pt_write_pde(tree, parent, index, UVM_MEMBAR_SYS);
		if (*status != NV_OK) {
			*slot = NULL;
			parent->refs--;
			uvm_tracker_wait(&tree->tracker);
			uvm_pt_free_memory(tree, child);
			return (NULL);
		}
	}
	child->refs++;
	*status = NV_OK;
	return (child);
}

/*
 * drop one reference; a table with none left is unlinked, its PDE cleared,
 * and freed.  The root is counted down like any table (a freed child gives
 * back the reference it held on its parent) but is never freed here.
 */
void
uvm_pt_put(struct uvm_page_tree *tree, struct uvm_page_table *t)
{
	struct uvm_page_table *parent;

	while (t != NULL) {
		if (!uvm_pt_ref_release(&t->refs, t == tree->root))
			return;
		parent = t->parent;
		parent->children[t->parent_half >= 0 ? 2 * t->parent_index + t->parent_half : t->parent_index] =
		    NULL;
		(void)uvm_pt_write_pde(tree, parent, t->parent_index, UVM_MEMBAR_SYS);
		(void)uvm_tracker_wait(&tree->tracker);
		uvm_pt_free_memory(tree, t);
		t = parent;
	}
}
