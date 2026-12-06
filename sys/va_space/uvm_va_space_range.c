/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_va_space_range.c - ranges: the range tree entry point, the checks every request makes, destruction, free and validate (03 section 4)
 */

#include "va_space/uvm_va_space_priv.h"

NV_STATUS
uvm_range_create(struct uvm_va_space *vas, enum uvm_range_type type, uint64_t start, uint64_t end,
    struct uvm_range **out)
{
	struct uvm_range *r;
	int error;

	sx_assert(&vas->lock, SA_XLOCKED);
	r = malloc(sizeof(*r), M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	r->core.start = start;
	r->core.end = end;
	r->type = type;
	r->vas = vas;
	switch (type) {
	case UVM_RANGE_EXTERNAL:
		TAILQ_INIT(&r->u.ext.gpus);
		break;
	case UVM_RANGE_SEMA_POOL:
	case UVM_RANGE_MANAGED:
		TAILQ_INIT(&r->u.sema.gpus);
		uvm_tracker_init(&r->u.sema.tracker);
		break;
	case UVM_RANGE_CHANNEL:
		uvm_tracker_init(&r->u.chan.tracker);
		break;
	default:
		break;
	}
	error = uvm_core_range_insert(&vas->ranges, &r->core);
	if (error != 0) {
		free(r, M_NVIDIA_UVM);
		return (NV_ERR_UVM_ADDRESS_IN_USE);
	}
	*out = r;
	return (NV_OK);
}

bool
uvm_interval_ok(uint64_t base, uint64_t length, uint64_t align)
{
	if (length == 0 || (base & (align - 1)) != 0 || (length & (align - 1)) != 0)
		return (false);
	if (base + length - 1 < base)
		return (false);
	return (true);
}

/* the mapping/caching/format/element/compression enumerations of 01 section 2.5 */
bool
uvm_attrs_valid(const UvmGpuMappingAttributes *a)
{
	return (a->gpuMappingType < UvmGpuMappingTypeCount && a->gpuCachingType < UvmGpuCachingTypeCount &&
	    a->gpuFormatType < UvmGpuFormatTypeCount && a->gpuElementBits < UvmGpuFormatElementBitsCount &&
	    a->gpuElementBits != 3 && a->gpuCompressionType < UvmGpuCompressionTypeCount);
}

/* the registered GPU for a UUID, or NULL; caller holds the VA space lock */
struct uvm_gpu *
uvm_vas_gpu_locked(struct uvm_va_space *vas, const NvProcessorUuid *uuid)
{
	int i;

	for (i = UVM_ID_GPU_FIRST; i <= UVM_ID_GPU_LAST; i++)
		if (vas->gpus[i] != NULL && uvm_uuid_eq(&vas->gpus[i]->uuid, uuid))
			return (vas->gpus[i]);
	return (NULL);
}

NV_STATUS
uvm_vas_gpu_registered(struct uvm_va_space *vas, const NvProcessorUuid *uuid, struct uvm_gpu **out)
{
	struct uvm_gpu *gpu;

	sx_slock(&vas->lock);
	gpu = uvm_vas_gpu_locked(vas, uuid);
	sx_sunlock(&vas->lock);
	if (gpu == NULL)
		return (NV_ERR_INVALID_DEVICE);
	if (out != NULL)
		*out = gpu;
	return (NV_OK);
}

/* destroy a non-channel range; the VA space is held for read (RM and GPU work happen) */
void
uvm_range_teardown(struct uvm_range *r)
{
	switch (r->type) {
	case UVM_RANGE_EXTERNAL:
		uvm_ext_range_destroy(r);
		break;
	case UVM_RANGE_SEMA_POOL:
	case UVM_RANGE_MANAGED:
		uvm_sema_pool_destroy(r);
		break;
	case UVM_RANGE_SKED:
		uvm_sked_range_destroy(r);
		break;
	default:
		break;
	}
}

void
uvm_range_destroy(struct uvm_range *r)
{
	uvm_range_teardown(r);
	sx_xlock(&r->vas->lock);
	uvm_core_range_remove(&r->vas->ranges, &r->core);
	sx_xunlock(&r->vas->lock);
	free(r, M_NVIDIA_UVM);
}

NV_STATUS
uvm_vas_free(struct uvm_va_space *vas, uint64_t base, uint64_t length)
{
	struct uvm_range *r;
	NV_STATUS status = NV_OK;

	if (length == 0 || base + length - 1 < base)
		return (NV_ERR_INVALID_ADDRESS);
	sx_xlock(&vas->serialize);
	sx_slock(&vas->lock);
	r = uvm_range_find(vas, base);
	if (r == NULL || r->core.start != base || r->core.end != base + length - 1 ||
	    (r->type != UVM_RANGE_EXTERNAL && r->type != UVM_RANGE_SEMA_POOL && r->type != UVM_RANGE_SKED)) {
		status = NV_ERR_INVALID_ADDRESS;
		sx_sunlock(&vas->lock);
		goto out;
	}
	uvm_range_teardown(r);
	sx_sunlock(&vas->lock);
	sx_xlock(&vas->lock);
	uvm_core_range_remove(&vas->ranges, &r->core);
	sx_xunlock(&vas->lock);
	free(r, M_NVIDIA_UVM);
out:
	sx_xunlock(&vas->serialize);
	return (status);
}

NV_STATUS
uvm_vas_validate(struct uvm_va_space *vas, uint64_t base, uint64_t length)
{
	struct uvm_range *r;
	NV_STATUS status;

	if (length == 0 || base + length - 1 < base)
		return (NV_ERR_INVALID_ADDRESS);
	sx_slock(&vas->lock);
	r = uvm_range_find(vas, base);
	status = (r != NULL && r->core.start == base && r->core.end == base + length - 1) ? NV_OK : NV_ERR_INVALID_ADDRESS;
	sx_sunlock(&vas->lock);
	return (status);
}

static bool
uvm_range_is_managed(const struct uvm_core_range *cr)
{
	return (__containerof(cr, struct uvm_range, core)->type == UVM_RANGE_MANAGED);
}

/*
 * The policy and migration ioctls need an interval fully covered by managed
 * ranges with no gap (01 section 5.7).  The policy itself is not kept yet:
 * every managed range is CPU resident and mapped on every GPU, which is the
 * state a preferred location of the CPU with the GPUs accessing it asks for.
 */
NV_STATUS
uvm_vas_check_managed_interval(struct uvm_va_space *vas, uint64_t base, uint64_t length)
{
	bool covered;

	if (!uvm_interval_ok(base, length, PAGE_SIZE))
		return (NV_ERR_INVALID_ADDRESS);
	sx_slock(&vas->lock);
	covered = uvm_core_range_covered(&vas->ranges, base, base + length - 1, uvm_range_is_managed);
	sx_sunlock(&vas->lock);
	return (covered ? NV_OK : NV_ERR_INVALID_ADDRESS);
}
