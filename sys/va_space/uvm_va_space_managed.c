/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_va_space_managed.c - managed ranges and their pager objects (01 section 4.1, 03 section 4.1)
 */

#include "va_space/uvm_va_space_priv.h"

/*
 * ---- managed ranges (01 section 4.1, 03 section 4.1) ----
 *
 * First step of managed memory: a range that is CPU resident and mapped on
 * every GPU, backed by zeroed system memory like a semaphore pool.  No
 * fault is ever taken on the GPU side; the CPU side is the device pager.
 */

/*
 * uvm_vas_create_managed - the range [start, start+size) with its memory
 * and its pager handle.  The memory has two references, the range's and the
 * handle's.  NV_ERR_UVM_ADDRESS_IN_USE when the interval overlaps a range.
 */
NV_STATUS
uvm_vas_create_managed(struct uvm_va_space *vas, uint64_t start, uint64_t size, struct uvm_managed_obj **out)
{
	struct uvm_managed_obj *obj;
	struct uvm_sema_mem *mem;
	struct uvm_range *r;
	struct uvm_gpu *first_gpu = NULL;
	NV_STATUS status;
	int j;

	if (uvm_managed_mmap_check(start, size, PAGE_SIZE) != NV_OK)
		return (NV_ERR_INVALID_ADDRESS);
	sx_slock(&vas->lock);
	for (j = UVM_ID_GPU_FIRST; j <= UVM_ID_GPU_LAST && first_gpu == NULL; j++)
		first_gpu = vas->gpus[j];
	/* the interval must be free before any memory is spent on it */
	if (uvm_range_find_overlap(vas, start, start + size - 1) != NULL) {
		sx_sunlock(&vas->lock);
		return (NV_ERR_UVM_ADDRESS_IN_USE);
	}
	sx_sunlock(&vas->lock);

	mem = uvm_sema_mem_alloc(first_gpu, size);
	if (mem == NULL)
		return (NV_ERR_NO_MEMORY);
	mem->user_start = start;
	obj = malloc(sizeof(*obj), M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	obj->mem = uvm_sema_mem_ref(mem);
	obj->start = start;
	obj->state = UVM_MOBJ_LINKED;

	sx_xlock(&vas->lock);
	status = uvm_range_create(vas, UVM_RANGE_MANAGED, start, start + size - 1, &r);
	if (status != NV_OK) {	/* lost a race with another mapping of the same addresses */
		sx_xunlock(&vas->lock);
		uvm_sema_mem_unref(obj->mem);
		uvm_sema_mem_unref(mem);
		free(obj, M_NVIDIA_UVM);
		return (status);
	}
	r->u.sema.mem = mem;
	r->u.sema.obj = obj;
	obj->range = r;
	uvm_pager_obj_new();	/* until the pager destructor, or the failure paths, call uvm_pager_obj_done() */
	sx_downgrade(&vas->lock);
	for (j = UVM_ID_GPU_FIRST; j <= UVM_ID_GPU_LAST && status == NV_OK; j++) {
		if (vas->gvas[j] != NULL && !vas->gvas[j]->dead)
			status = uvm_sema_pool_map_gpu(r, vas->gvas[j]);
	}
	sx_sunlock(&vas->lock);
	if (status != NV_OK) {
		uvm_managed_obj_release(obj);	/* destroys the range and frees the handle */
		uvm_pager_obj_done();
		return (status);
	}
	*out = obj;
	return (NV_OK);
}

/*
 * uvm_managed_obj_release - the pager object is gone (or its creation
 * failed): destroy the range if its VA space is still there, then free the
 * handle.  GPU work that UVM itself pushed on the range (its PTE writes) is
 * waited for by the range's teardown (the tracker wait of every unmap); the
 * application's own GPU work on the memory is its to finish before munmap,
 * as cudaFree does.  The managed lock is held across the destroy so that a
 * VA space destroy cannot free the range under us, and the VA space cannot
 * be freed while it holds a range we found linked.  The object's count in
 * uvm.pager_objs is not dropped here: the caller drops it after its own last
 * access to module state (the pager destructor still has to release the
 * power-management lock), so the unload never frees the module under it.
 */
void
uvm_managed_obj_release(struct uvm_managed_obj *obj)
{
	enum uvm_mobj_state next_state;
	struct uvm_range *r;
	struct uvm_va_space *vas;

	sx_xlock(&uvm.managed_lock);
	switch (uvm_mobj_event_decide(obj->state, UVM_MOBJ_PAGER_DTOR, &next_state)) {
	case UVM_MOBJ_DO_DESTROY_RANGE_AND_FREE:
		r = obj->range;
		KASSERT(r != NULL && r->type == UVM_RANGE_MANAGED && r->u.sema.obj == obj, ("managed obj %p range %p", obj, r));
		vas = r->vas;
		sx_xlock(&vas->serialize);
		sx_slock(&vas->lock);
		uvm_range_teardown(r);
		sx_sunlock(&vas->lock);
		sx_xlock(&vas->lock);
		uvm_core_range_remove(&vas->ranges, &r->core);
		sx_xunlock(&vas->lock);
		sx_xunlock(&vas->serialize);
		free(r, M_NVIDIA_UVM);
		obj->range = NULL;
		break;
	case UVM_MOBJ_DO_FREE:
		KASSERT(obj->range == NULL, ("detached managed obj %p has a range", obj));
		break;
	default:
		panic("uvm managed obj %p: unexpected decision", obj);
	}
	sx_xunlock(&uvm.managed_lock);
	uvm_sema_mem_unref(obj->mem);
	free(obj, M_NVIDIA_UVM);
	/* the caller drops the object's count (uvm_pager_obj_done) once it no longer touches module state */
}
