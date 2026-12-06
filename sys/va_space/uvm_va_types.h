/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 SkunkWerks, GmbH
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_va_types.h - VA spaces, ranges, external mappings, semaphore pools and user channels (03)
 */

#ifndef _UVM_VA_TYPES_H_
#define	_UVM_VA_TYPES_H_

#include "uvm_base.h"
#include "nvidia/channel/uvm_channel_types.h"
#include "nvidia/page_tree/uvm_page_tree_types.h"
#include "nvidia/gpu/uvm_gpu_types.h"

/* ---- VA spaces, ranges (03) ---- */

enum uvm_range_type {
	UVM_RANGE_MANAGED = 1,
	UVM_RANGE_EXTERNAL,
	UVM_RANGE_CHANNEL,
	UVM_RANGE_SEMA_POOL,
	UVM_RANGE_SKED
};

/*
 * The duplicated RM handle of an external mapping, shared by the parts a
 * mapping is split into (03 section 4.2: "the duplicated RM handle
 * (reference counted because splitting one mapping shares the handle)").
 * The count is a refcount (sys/refcount.h); the handle is freed with RM
 * when the last part is gone.
 */
struct uvm_ext_handle {
	u_int			refs;
	NvHandle		dup;
};

/* an RM allocation mapped on one GPU inside an external range (03 section 4.2) */
struct uvm_ext_mapping {
	TAILQ_ENTRY(uvm_ext_mapping) link;
	uint64_t		start, end;	/* inclusive */
	struct uvm_gpu		*gpu;
	struct uvm_ext_handle	*handle;	/* NULL for a sparse mapping */
	bool			is_sysmem;
	bool			l2_invalidate_at_unmap;
	struct uvm_pt_range_vec	ptes;
	struct uvm_tracker	tracker;
};

struct uvm_ext_gpu_state {
	TAILQ_ENTRY(uvm_ext_gpu_state) link;
	struct uvm_gpu		*gpu;
	struct sx		lock;		/* this GPU's mapping list */
	TAILQ_HEAD(, uvm_ext_mapping) mappings;
};

/* a semaphore pool's memory: shared by the range and the user mapping's pager object */
struct uvm_sema_mem {
	u_int			refs;
	bus_dma_tag_t		tag;
	bool			own_tag;
	bus_dmamap_t		map;
	void			*kva;
	bus_addr_t		bus;
	size_t			bytes;
	uint64_t		user_start;	/* the range's start: mmap offsets are absolute */
};

struct uvm_sema_mem *uvm_sema_mem_ref(struct uvm_sema_mem *mem);
void	uvm_sema_mem_unref(struct uvm_sema_mem *mem);

/*
 * The handle of a managed range's device pager object (uvm_managed_state.h
 * has the lifetime rules).  `range` and `state` are protected by
 * uvm.managed_lock; `mem` and `start` never change.  The object holds its
 * own reference on the memory, so the CPU view outlives the VA space.
 */
struct uvm_managed_obj {
	struct uvm_sema_mem	*mem;
	struct uvm_range	*range;		/* NULL once DETACHED */
	enum uvm_mobj_state	state;
	uint64_t		start;		/* the range's start: pager offsets are absolute */
};

/* a semaphore pool's mapping on one GPU */
struct uvm_sema_gpu_map {
	TAILQ_ENTRY(uvm_sema_gpu_map) link;
	struct uvm_gpu		*gpu;
	struct uvm_pt_range_vec	ptes;
	bool			cached;
};

struct uvm_range {
	struct uvm_core_range	core;		/* the interval: core.start, core.end */
	enum uvm_range_type	type;
	struct uvm_va_space	*vas;
	union {
		struct {
			TAILQ_HEAD(, uvm_ext_gpu_state) gpus;
		} ext;
		struct {
			struct uvm_sema_mem *mem;
			struct uvm_gpu_mask cached_gpus;	/* GPUs asked to map it cached (at most one) */
			TAILQ_HEAD(, uvm_sema_gpu_map) gpus;
			struct uvm_tracker tracker;
			struct uvm_managed_obj *obj;	/* UVM_RANGE_MANAGED only: the pager's handle */
		} sema;		/* a UVM_RANGE_MANAGED range is backed and mapped like a pool */
		struct {
			struct uvm_gpu	*gpu;
			struct uvm_pt_range_vec ptes;
		} sked;
		struct {
			struct uvm_gpu_va_space *gvas;
			NvP64		descriptor;
			uint32_t	resource_id;
			uint32_t	runlist_id;
			uint32_t	tsg_id;
			bool		tsg_channel;
			u_int		refs;
			bool		mapped;
			uvm_aperture_t	aperture;
			struct uvm_pt_range_vec ptes;
			struct uvm_tracker tracker;
		} chan;
	} u;
};

struct uvm_user_channel {
	TAILQ_ENTRY(uvm_user_channel) link;
	struct uvm_gpu_va_space	*gvas;
	NvHandle		hClient, hChannel;
	uvmGpuRetainedChannelHandle rm_retained;
	UvmGpuChannelInstanceInfo *info;
	uint64_t		inst_phys;
	uvm_aperture_t		inst_aperture;
	bool			stopped;
	bool			bound;
	bool			in_instance_table;
	struct uvm_range	*resources[UVM_GPU_CHANNEL_MAX_RESOURCES];
	unsigned		nresources;
	u_int			refs;
	struct uvm_tracker	clear_faulted_tracker;
};

struct uvm_gpu_va_space {
	struct uvm_va_space	*vas;
	struct uvm_gpu		*gpu;
	uvmGpuAddressSpaceHandle rm_as;
	UvmGpuAddressSpaceInfo	info;
	struct uvm_page_tree	*tree;
	bool			page_dir_set;
	bool			dead;
	bool			disallow_new_channels;
	TAILQ_HEAD(, uvm_user_channel) channels;
	u_int			refs;
};

struct uvm_va_space {
	TAILQ_ENTRY(uvm_va_space) link;
	struct sx		lock;		/* the VA space lock */
	struct sx		serialize;	/* writer serialisation (08 order 7) */
	struct vmspace		*vm;		/* the bound address space (a reference) */
	struct vmspace		*mm_users_vm;	/* the MM fd's users reference on it (03 section 2.1), or NULL */
	pid_t			owner_pid;
	uint64_t		init_flags;
	struct uvm_core_range_tree	ranges;
	struct uvm_gpu		*gpus[UVM_MAX_GPUS + 1];
	struct uvm_gpu_va_space	*gvas[UVM_MAX_GPUS + 1];
	struct uvm_gpu_mask	registered;
	struct uvm_gpu_mask	unregister_in_progress;
	struct uvm_gpu_mask	sys_wide_atomics;
	bool			user_channels_stopped;
	bool			disallow_new_registers;
	enum uvm_mm_state	mm_state;
	struct uvm_core_group_set	groups;
	u_int			refs;
};

/*
 * The ranges of a VA space live in the core's interval tree: a module
 * range starts with the core range, so the core's ranges are found, walked
 * and taken out through the four functions below.  The VA space lock stays
 * with the module; the core takes none.
 */
static inline struct uvm_range *
uvm_range_find(struct uvm_va_space *vas, uint64_t addr)
{
	struct uvm_core_range *r;

	r = uvm_core_range_find(&vas->ranges, addr);
	if (r == NULL)
		return (NULL);
	return (__containerof(r, struct uvm_range, core));
}

static inline struct uvm_range *
uvm_range_find_overlap(struct uvm_va_space *vas, uint64_t start, uint64_t end)
{
	struct uvm_core_range *r;

	r = uvm_core_range_find_overlap(&vas->ranges, start, end);
	if (r == NULL)
		return (NULL);
	return (__containerof(r, struct uvm_range, core));
}

/* the lowest range of the VA space, or NULL when it has none */
static inline struct uvm_range *
uvm_range_first(struct uvm_va_space *vas)
{
	struct uvm_core_range *r;

	r = uvm_core_range_first(&vas->ranges);
	if (r == NULL)
		return (NULL);
	return (__containerof(r, struct uvm_range, core));
}

/* the range that follows `r` in address order, or NULL when `r` is the last */
static inline struct uvm_range *
uvm_range_next(struct uvm_va_space *vas, struct uvm_range *r)
{
	struct uvm_core_range *n;

	n = uvm_core_range_next(&vas->ranges, &r->core);
	if (n == NULL)
		return (NULL);
	return (__containerof(n, struct uvm_range, core));
}

NV_STATUS uvm_va_space_create(uint64_t flags, struct uvm_va_space **out);
void	uvm_va_space_destroy(struct uvm_va_space *vas);
void	uvm_va_space_ref(struct uvm_va_space *vas);
void	uvm_va_space_unref(struct uvm_va_space *vas);
NV_STATUS uvm_va_space_mm_bind(struct uvm_va_space *vas, enum uvm_mm_caller caller);
void	uvm_va_space_mm_release(struct uvm_va_space *vas);
NV_STATUS uvm_range_create(struct uvm_va_space *vas, enum uvm_range_type type, uint64_t start, uint64_t end,
    struct uvm_range **out);
void	uvm_range_destroy(struct uvm_range *r);

/* VA space operations behind the ioctls (uvm_va_space.c) */
NV_STATUS uvm_vas_register_gpu(struct uvm_va_space *vas, UVM_REGISTER_GPU_PARAMS *p);
NV_STATUS uvm_vas_unregister_gpu(struct uvm_va_space *vas, const NvProcessorUuid *uuid);
NV_STATUS uvm_vas_register_gpu_va_space(struct uvm_va_space *vas, UVM_REGISTER_GPU_VASPACE_PARAMS *p);
NV_STATUS uvm_vas_unregister_gpu_va_space(struct uvm_va_space *vas, const NvProcessorUuid *uuid);
NV_STATUS uvm_vas_register_channel(struct uvm_va_space *vas, UVM_REGISTER_CHANNEL_PARAMS *p);
NV_STATUS uvm_vas_unregister_channel(struct uvm_va_space *vas, UVM_UNREGISTER_CHANNEL_PARAMS *p);
NV_STATUS uvm_vas_create_external_range(struct uvm_va_space *vas, uint64_t base, uint64_t length);
NV_STATUS uvm_vas_map_external_allocation(struct uvm_va_space *vas, UVM_MAP_EXTERNAL_ALLOCATION_PARAMS *p);
NV_STATUS uvm_vas_map_external_sparse(struct uvm_va_space *vas, UVM_MAP_EXTERNAL_SPARSE_PARAMS *p);
NV_STATUS uvm_vas_unmap_external(struct uvm_va_space *vas, UVM_UNMAP_EXTERNAL_PARAMS *p);
NV_STATUS uvm_vas_free(struct uvm_va_space *vas, uint64_t base, uint64_t length);
NV_STATUS uvm_vas_validate(struct uvm_va_space *vas, uint64_t base, uint64_t length);
NV_STATUS uvm_vas_map_dynamic_parallelism(struct uvm_va_space *vas, UVM_MAP_DYNAMIC_PARALLELISM_REGION_PARAMS *p);
NV_STATUS uvm_vas_create_managed(struct uvm_va_space *vas, uint64_t start, uint64_t size,
    struct uvm_managed_obj **out);
void	uvm_managed_obj_release(struct uvm_managed_obj *obj);
NV_STATUS uvm_vas_alloc_semaphore_pool(struct uvm_va_space *vas, UVM_ALLOC_SEMAPHORE_POOL_PARAMS *p);
NV_STATUS uvm_vas_set_sys_wide_atomics(struct uvm_va_space *vas, const NvProcessorUuid *uuid, bool enable);
NV_STATUS uvm_vas_pageable_on_gpu(struct uvm_va_space *vas, const NvProcessorUuid *uuid, NvBool *out);
NV_STATUS uvm_vas_create_range_group(struct uvm_va_space *vas, uint64_t *id);
NV_STATUS uvm_vas_destroy_range_group(struct uvm_va_space *vas, uint64_t id);
NV_STATUS uvm_vas_range_group_lookup(struct uvm_va_space *vas, uint64_t id);
NV_STATUS uvm_vas_processor_uuid_table(struct uvm_va_space *vas, NvU64 user_ptr, bool v2);
NV_STATUS uvm_vas_check_managed_interval(struct uvm_va_space *vas, uint64_t base, uint64_t length);
NV_STATUS uvm_vas_gpu_registered(struct uvm_va_space *vas, const NvProcessorUuid *uuid, struct uvm_gpu **out);
struct uvm_user_channel *uvm_user_channel_ref(struct uvm_user_channel *ch);
void	uvm_user_channel_unref(struct uvm_user_channel *ch);

#endif /* _UVM_VA_TYPES_H_ */
