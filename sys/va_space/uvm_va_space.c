/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_va_space.c - VA space lifetime: create, reference counting and destroy (uvm-spec r1, 03 section 2; 01 section 3.5)
 */

#include "va_space/uvm_va_space_priv.h"

NV_STATUS
uvm_va_space_create(uint64_t flags, struct uvm_va_space **out)
{
	struct uvm_va_space *vas;

	if ((flags & ~UVM_INIT_FLAGS_MASK) != 0)
		return (NV_ERR_INVALID_ARGUMENT);
	vas = malloc(sizeof(*vas), M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	sx_init(&vas->lock, "nvidia_uvm_va_space");
	sx_init(&vas->serialize, "nvidia_uvm_va_space_ser");
	uvm_core_range_tree_init(&vas->ranges);
	uvm_core_group_set_init(&vas->groups);
	vas->init_flags = flags;
	vas->refs = 1;
	vas->owner_pid = curproc->p_pid;
	if (uvm.enable_va_space_mm) {
		vas->vm = vmspace_acquire_ref(curproc);
		if (vas->vm == NULL) {
			sx_destroy(&vas->serialize);
			sx_destroy(&vas->lock);
			free(vas, M_NVIDIA_UVM);
			return (NV_ERR_PAGE_TABLE_NOT_AVAIL);
		}
	}
	sx_xlock(&uvm.lock);
	TAILQ_INSERT_TAIL(&uvm.va_spaces, vas, link);
	sx_xunlock(&uvm.lock);
	*out = vas;
	return (NV_OK);
}

void
uvm_va_space_ref(struct uvm_va_space *vas)
{
	atomic_add_int(&vas->refs, 1);
}

void
uvm_va_space_unref(struct uvm_va_space *vas)
{
	if (atomic_fetchadd_int(&vas->refs, -1) == 1)
		uvm_va_space_destroy(vas);
}

void
uvm_va_space_destroy(struct uvm_va_space *vas)
{
	struct uvm_range *r, *next;
	struct uvm_core_group *g;
	int i;

	sx_xlock(&uvm.lock);
	TAILQ_REMOVE(&uvm.va_spaces, vas, link);
	sx_xunlock(&uvm.lock);

	/*
	 * Managed ranges: the pager objects that map them may outlive this VA
	 * space (at process exit the fd closes before the map is torn down).
	 * Detach them all under the managed lock, which a pager dtor holds
	 * while it destroys its range, so a range is torn down here or there
	 * and never both; the teardown loop below then owns every range.
	 */
	sx_xlock(&uvm.managed_lock);
	for (r = uvm_range_first(vas); r != NULL; r = uvm_range_next(vas, r)) {
		enum uvm_mobj_state next_state;
		struct uvm_managed_obj *obj;

		if (r->type != UVM_RANGE_MANAGED)
			continue;
		obj = r->u.sema.obj;
		KASSERT(obj != NULL && obj->range == r && obj->state == UVM_MOBJ_LINKED, ("managed range %p unlinked", r));
		if (uvm_mobj_event_decide(obj->state, UVM_MOBJ_VAS_DESTROY, &next_state) == UVM_MOBJ_DO_DETACH) {
			obj->range = NULL;
			obj->state = next_state;
			r->u.sema.obj = NULL;
		}
	}
	sx_xunlock(&uvm.managed_lock);

	/* the fd is closed: nothing else reaches this VA space except fault bottom halves via channels */
	uvm_va_space_mm_shutdown(vas);

	for (i = UVM_ID_GPU_FIRST; i <= UVM_ID_GPU_LAST; i++) {
		if (vas->gpus[i] != NULL)
			(void)uvm_vas_unregister_gpu(vas, &vas->gpus[i]->uuid);
	}
	for (r = uvm_range_first(vas); r != NULL; r = next) {
		next = uvm_range_next(vas, r);
		uvm_range_teardown(r);
		uvm_core_range_remove(&vas->ranges, &r->core);
		free(r, M_NVIDIA_UVM);
	}
	while ((g = LIST_FIRST(&vas->groups.list)) != NULL) {
		uvm_core_group_remove(&vas->groups, g);
		free(g, M_NVIDIA_UVM);
	}
	if (vas->vm != NULL)
		vmspace_free(vas->vm);
	sx_destroy(&vas->serialize);
	sx_destroy(&vas->lock);
	free(vas, M_NVIDIA_UVM);
}
