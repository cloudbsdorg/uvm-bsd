/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_va_space_ext_mapping.c - the external mapping machinery: per-GPU state, page sizes, split, remove, map one (03 section 4.2, 01 section 5.5)
 */

#include <sys/refcount.h>

#include "nvidia/page_tree/uvm_ext_split.h"
#include "nvidia/page_tree/uvm_ext_pte.h"
#include "va_space/uvm_va_space_priv.h"

struct uvm_ext_gpu_state *
uvm_ext_gpu_state(struct uvm_range *r, struct uvm_gpu *gpu, bool create)
{
	struct uvm_ext_gpu_state *s;

	TAILQ_FOREACH(s, &r->u.ext.gpus, link)
		if (s->gpu == gpu)
			return (s);
	if (!create)
		return (NULL);
	s = malloc(sizeof(*s), M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	s->gpu = gpu;
	sx_init(&s->lock, "nvidia_uvm_ext_gpu");
	TAILQ_INIT(&s->mappings);
	TAILQ_INSERT_TAIL(&r->u.ext.gpus, s, link);
	return (s);
}

/*
 * Drop one reference on the shared RM handle; the handle is freed with RM
 * when the last part of the mapping is gone (refcount_release() returns
 * true when the count it drops was the last one).
 */
static void
uvm_ext_handle_unref(struct uvm_gpu *gpu, struct uvm_ext_handle *h)
{
	if (h == NULL)
		return;
	if (refcount_release(&h->refs)) {
		nvUvmInterfaceFreeDupedHandle(gpu->rm_device, h->dup);
		free(h, M_NVIDIA_UVM);
	}
}

/* clear the PTEs of a mapping, wait, release its page tables and RM handle; caller holds s->lock */
void
uvm_ext_mapping_destroy(struct uvm_ext_gpu_state *s, struct uvm_ext_mapping *m, struct uvm_gpu_va_space *gvas)
{
	TAILQ_REMOVE(&s->mappings, m, link);
	if (gvas != NULL && m->ptes.ranges != NULL) {
		uvm_membar_t membar = m->is_sysmem ? UVM_MEMBAR_SYS : UVM_MEMBAR_GPU;

		(void)uvm_pt_range_vec_clear(gvas->tree, &m->ptes, membar, &m->tracker);
		if (m->l2_invalidate_at_unmap) {
			struct uvm_push push;

			if (uvm_push_begin(gvas->gpu, &push, &m->tracker) == NV_OK) {
				uint32_t *w = uvm_push_space(&push, UVM_HOST_L2_INVALIDATE_MAX_WORDS);

				push.next = w + uvm_host_l2_invalidate(w, 0);
				uvm_push_end(&push);
				uvm_tracker_add(&m->tracker, push.channel, push.value);
			}
		}
		(void)uvm_tracker_wait(&m->tracker);
		uvm_pt_range_vec_deinit(gvas->tree, &m->ptes);
	}
	uvm_tracker_deinit(&m->tracker);
	uvm_ext_handle_unref(s->gpu, m->handle);
	free(m, M_NVIDIA_UVM);
}

/* the largest GPU page size dividing every argument, capped (05: 512M is unused by this phase) */
static uint64_t
uvm_ext_page_size(uint64_t alloc_page_size, uint64_t base, uint64_t length, uint64_t offset, uint64_t cap)
{
	static const uint64_t sizes[] = { UVM_PAGE_SIZE_2M, UVM_PAGE_SIZE_64K, UVM_PAGE_SIZE_4K };
	unsigned i;

	for (i = 0; i < nitems(sizes); i++) {
		uint64_t ps = sizes[i];

		if (ps > cap)
			continue;
		if (alloc_page_size % ps == 0 && base % ps == 0 && length % ps == 0 && offset % ps == 0)
			return (ps);
	}
	return (0);
}

/* fetch RM's PTEs for [offset, offset+length) of the duplicated allocation and write them */
static NV_STATUS
uvm_ext_mapping_write(struct uvm_gpu_va_space *gvas, struct uvm_ext_mapping *m, const UvmGpuMappingAttributes *a,
    uint64_t offset, uint64_t length, uint64_t page_size)
{
	UvmGpuExternalMappingInfo info;
	uint64_t npages = length / page_size, done = 0;
	uint64_t *ptes;
	NV_STATUS status = NV_OK;
	const uint32_t chunk = 512;

	/* RM writes 16-byte entries for a 2M page (uvm_ext_pte.h): room for the larger */
	ptes = malloc(uvm_ext_pte_entry_size(page_size) * chunk, M_NVIDIA_UVM, M_WAITOK);
	while (done < npages) {
		uint64_t want = npages - done;
		unsigned i;

		if (want > chunk)
			want = chunk;
		memset(&info, 0, sizeof(info));
		info.cachingType = a->gpuCachingType;
		info.mappingType = a->gpuMappingType;
		info.formatType = a->gpuFormatType;
		info.elementBits = a->gpuElementBits;
		info.compressionType = a->gpuCompressionType;
		info.pteBufferSize = (uint64_t)want * uvm_ext_pte_entry_size(page_size);
		info.pteBuffer = ptes;
		info.mappingPageSize = page_size;
		status = nvUvmInterfaceGetExternalAllocPtes(gvas->rm_as, m->handle->dup, offset + done * page_size,
		    want * page_size, &info);
		if (status != NV_OK)
			break;
		if (!uvm_ext_pte_size_ok(page_size, info.pteSize) || info.numWrittenPtes == 0 ||
		    info.numWrittenPtes > want) {
			status = NV_ERR_INVALID_STATE;
			break;
		}
		uvm_ext_pte_compact(ptes, info.pteSize, info.numWrittenPtes);
		m->l2_invalidate_at_unmap |= info.bNeedL2InvalidateAtUnmap != 0;
		sx_xlock(&gvas->tree->lock);
		for (i = 0; i < m->ptes.count && status == NV_OK; i++) {
			struct uvm_pt_range *pr = &m->ptes.ranges[i];
			uint64_t pr_first = (pr->va_start - m->start) / page_size;
			uint64_t pr_last = pr_first + pr->count - 1;
			uint64_t w_last = done + info.numWrittenPtes - 1;
			uint64_t lo = pr_first > done ? pr_first : done;
			uint64_t hi = pr_last < w_last ? pr_last : w_last;

			if (lo > hi)
				continue;
			status = uvm_page_tree_write_ptes(gvas->tree, pr, (uint32_t)(lo - pr_first), ptes + (lo - done),
			    (uint32_t)(hi - lo + 1), m->is_sysmem ? UVM_MEMBAR_SYS : UVM_MEMBAR_GPU, &m->tracker);
		}
		sx_xunlock(&gvas->tree->lock);
		if (status != NV_OK)
			break;
		done += info.numWrittenPtes;
	}
	free(ptes, M_NVIDIA_UVM);
	return (status);
}

/*
 * The part of the mapping that the unmapped interval [start, end] covers,
 * rounded out to the mapping's page size: one PTE covers one whole page, so
 * a page the interval only partly covers is removed as a whole.  The parts of
 * the mapping that stay are therefore page aligned.
 */
static void
uvm_ext_overlap_pages(const struct uvm_ext_mapping *m, uint64_t start, uint64_t end, uint64_t *ov_start,
    uint64_t *ov_end)
{
	uint64_t ps = m->ptes.page_size;
	uint64_t lo = start > m->start ? start : m->start;
	uint64_t hi = end < m->end ? end : m->end;
	uint64_t excl;

	lo &= ~(ps - 1);
	excl = hi + 1;
	if ((excl & (ps - 1)) != 0)
		excl += ps - (excl & (ps - 1));
	*ov_start = lo < m->start ? m->start : lo;
	*ov_end = excl - 1 < m->end ? excl - 1 : m->end;
}

/*
 * Clear the PTEs of the removed part of a mapping, invalidate the L2 when
 * the mapping asked for it and wait for the GPU work; the pages outside the
 * part keep their PTEs.
 */
static NV_STATUS
uvm_ext_mapping_remove_part(struct uvm_ext_mapping *m, struct uvm_gpu_va_space *gvas, uint64_t start, uint64_t end)
{
	uvm_membar_t membar = m->is_sysmem ? UVM_MEMBAR_SYS : UVM_MEMBAR_GPU;
	NV_STATUS status;

	status = uvm_pt_range_vec_clear_sub(gvas->tree, &m->ptes, start, end - start + 1, membar, &m->tracker);
	if (status != NV_OK)
		return (status);
	if (m->l2_invalidate_at_unmap) {
		struct uvm_push push;

		if (uvm_push_begin(gvas->gpu, &push, &m->tracker) == NV_OK) {
			uint32_t *w = uvm_push_space(&push, UVM_HOST_L2_INVALIDATE_MAX_WORDS);

			push.next = w + uvm_host_l2_invalidate(w, 0);
			uvm_push_end(&push);
			uvm_tracker_add(&m->tracker, push.channel, push.value);
		}
	}
	return (uvm_tracker_wait(&m->tracker));
}

/*
 * Make the part [start, end] of a mapping that survives the unmap into a
 * mapping of its own: the same GPU, the same memory and the same shared RM
 * handle (one more reference), with its own page-table range vector, which
 * re-references the page tables of the part and writes no PTE, so the pages
 * of the part stay mapped the whole time.
 */
static NV_STATUS
uvm_ext_mapping_split_part(struct uvm_ext_mapping *m, struct uvm_gpu_va_space *gvas, uint64_t start, uint64_t end,
    struct uvm_ext_mapping **out)
{
	struct uvm_ext_mapping *p;
	NV_STATUS status;

	p = malloc(sizeof(*p), M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	p->start = start;
	p->end = end;
	p->gpu = m->gpu;
	p->handle = m->handle;
	p->is_sysmem = m->is_sysmem;
	p->l2_invalidate_at_unmap = m->l2_invalidate_at_unmap;
	if (p->handle != NULL)
		refcount_acquire(&p->handle->refs);
	uvm_tracker_init(&p->tracker);
	status = uvm_pt_range_vec_init(gvas->tree, p->start, end - start + 1, m->ptes.page_size, false, &p->ptes);
	if (status != NV_OK) {
		uvm_tracker_deinit(&p->tracker);
		uvm_ext_handle_unref(p->gpu, p->handle);
		free(p, M_NVIDIA_UVM);
		return (status);
	}
	*out = p;
	return (NV_OK);
}

/* drop a part that was made but not inserted into the list */
static void
uvm_ext_mapping_free_part(struct uvm_ext_mapping *p, struct uvm_gpu_va_space *gvas)
{
	uvm_pt_range_vec_deinit(gvas->tree, &p->ptes);
	uvm_tracker_deinit(&p->tracker);
	uvm_ext_handle_unref(p->gpu, p->handle);
	free(p, M_NVIDIA_UVM);
}

/* unmap the parts of this GPU's mappings that overlap [start, end]; caller holds s->lock and the VA space read lock */
NV_STATUS
uvm_ext_unmap_overlap(struct uvm_range *r, struct uvm_ext_gpu_state *s, struct uvm_gpu_va_space *gvas,
    uint64_t start, uint64_t end)
{
	struct uvm_ext_mapping *m, *next;
	NV_STATUS status = NV_OK;

	(void)r;
	TAILQ_FOREACH_SAFE(m, &s->mappings, link, next) {
		struct uvm_ext_split_plan plan;
		struct uvm_ext_mapping *left = NULL, *right = NULL;
		uint64_t ov_start, ov_end;

		if (m->end < start || m->start > end)
			continue;
		if (gvas == NULL || m->ptes.page_size == 0) {
			/* without a page tree the mapping's PTEs cannot be split */
			uvm_ext_mapping_destroy(s, m, gvas);
			continue;
		}
		uvm_ext_overlap_pages(m, start, end, &ov_start, &ov_end);
		uvm_ext_split_plan(m->start, m->end, ov_start, ov_end, &plan);
		if (!plan.keep_left && !plan.keep_right) {
			/* the whole mapping is covered: it goes as a whole */
			uvm_ext_mapping_destroy(s, m, gvas);
			continue;
		}
		/*
		 * A partial overlap: the spec splits the mapping and removes the
		 * overlap only (03 section 4.2).  The PTEs of the overlap are
		 * cleared, the parts that stay become mappings of their own and
		 * share the RM handle of the mapping they come from.
		 */
		status = uvm_ext_mapping_remove_part(m, gvas, ov_start, ov_end);
		if (status == NV_OK && plan.keep_left)
			status = uvm_ext_mapping_split_part(m, gvas, plan.left_start, plan.left_end, &left);
		if (status == NV_OK && plan.keep_right)
			status = uvm_ext_mapping_split_part(m, gvas, plan.right_start, plan.right_end, &right);
		if (status != NV_OK) {
			/* the split failed: the whole mapping goes, as it did before */
			uvm_log_ratelimited("external unmap of [%#jx, %#jx] cannot split mapping [%#jx, %#jx]: "
			    "the whole mapping is removed", (uintmax_t)start, (uintmax_t)end, (uintmax_t)m->start,
			    (uintmax_t)m->end);
			if (left != NULL)
				uvm_ext_mapping_free_part(left, gvas);
			uvm_ext_mapping_destroy(s, m, gvas);
			continue;
		}
		if (left != NULL)
			TAILQ_INSERT_BEFORE(m, left, link);
		if (right != NULL)
			TAILQ_INSERT_BEFORE(m, right, link);
		/* the old mapping goes; its page tables and handle reference go with it */
		uvm_pt_range_vec_deinit(gvas->tree, &m->ptes);
		uvm_tracker_deinit(&m->tracker);
		uvm_ext_handle_unref(m->gpu, m->handle);
		TAILQ_REMOVE(&s->mappings, m, link);
		free(m, M_NVIDIA_UVM);
	}
	return (status);
}

NV_STATUS
uvm_ext_map_one(struct uvm_va_space *vas, struct uvm_range *r, const UvmGpuMappingAttributes *a,
    const UVM_MAP_EXTERNAL_ALLOCATION_PARAMS *p)
{
	struct uvm_gpu *gpu;
	struct uvm_gpu_va_space *gvas;
	struct uvm_ext_gpu_state *s;
	struct uvm_ext_mapping *m;
	struct uvm_ext_handle *h;
	UvmGpuMemoryInfo meminfo;
	NvHandle dup = 0;
	uint64_t page_size, cap;
	NV_STATUS status;

	if (!uvm_attrs_valid(a))
		return (NV_ERR_INVALID_ARGUMENT);
	gpu = uvm_vas_gpu_locked(vas, &a->gpuUuid);
	gvas = gpu != NULL ? vas->gvas[gpu->id] : NULL;
	if (gvas == NULL || gvas->dead)
		return (NV_ERR_INVALID_DEVICE);
	if (p->base + p->length - 1 >= gpu->max_channel_va)
		return (NV_ERR_OUT_OF_RANGE);
	status = nvUvmInterfaceDupMemory(gpu->rm_device, p->hClient, p->hMemory, &dup, &meminfo);
	if (status != NV_OK)
		return (status);
	if (p->offset + p->length > meminfo.size || p->offset + p->length < p->offset) {
		nvUvmInterfaceFreeDupedHandle(gpu->rm_device, dup);
		return (NV_ERR_INVALID_OFFSET);
	}
	if (!meminfo.sysmem && meminfo.deviceDescendant && !uvm_uuid_eq(&meminfo.uuid, &gpu->uuid)) {
		nvUvmInterfaceFreeDupedHandle(gpu->rm_device, dup);
		return (NV_ERR_INVALID_DEVICE);	/* peer memory: a later phase */
	}
	cap = UVM_PAGE_SIZE_2M;
	if (!meminfo.sysmem && gpu->fb.maxVidmemPageSize != 0 && gpu->fb.maxVidmemPageSize < cap)
		cap = gpu->fb.maxVidmemPageSize;
	page_size = uvm_ext_page_size(meminfo.pageSize != 0 ? meminfo.pageSize : UVM_PAGE_SIZE_4K, p->base,
	    p->length, p->offset, cap);
	if (page_size == 0) {
		nvUvmInterfaceFreeDupedHandle(gpu->rm_device, dup);
		return (NV_ERR_INVALID_ADDRESS);
	}
	s = uvm_ext_gpu_state(r, gpu, true);
	sx_xlock(&s->lock);
	uvm_ext_unmap_overlap(r, s, gvas, p->base, p->base + p->length - 1);
	m = malloc(sizeof(*m), M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	m->start = p->base;
	m->end = p->base + p->length - 1;
	m->gpu = gpu;
	h = malloc(sizeof(*h), M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	h->dup = dup;
	refcount_init(&h->refs, 1);
	m->handle = h;
	m->is_sysmem = meminfo.sysmem != 0;
	uvm_tracker_init(&m->tracker);
	status = uvm_pt_range_vec_init(gvas->tree, m->start, p->length, page_size, true, &m->ptes);
	if (status == NV_OK)
		status = uvm_ext_mapping_write(gvas, m, a, p->offset, p->length, page_size);
	if (status == NV_OK)
		status = uvm_tracker_wait(&m->tracker);
	if (status != NV_OK) {
		TAILQ_INSERT_TAIL(&s->mappings, m, link);
		uvm_ext_mapping_destroy(s, m, gvas);
		sx_xunlock(&s->lock);
		return (status);
	}
	TAILQ_INSERT_TAIL(&s->mappings, m, link);
	sx_xunlock(&s->lock);
	return (NV_OK);
}
