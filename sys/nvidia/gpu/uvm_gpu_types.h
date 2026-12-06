/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 SkunkWerks, GmbH
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_gpu_types.h - the GPU object, fault buffers and the backend hookup (02 section 3.2, 03 section 1, 06)
 */

#ifndef _UVM_GPU_TYPES_H_
#define	_UVM_GPU_TYPES_H_

#include "uvm_base.h"
#include "nvidia/channel/uvm_channel_types.h"
#include "nvidia/page_tree/uvm_page_tree_types.h"

/* ---- GPU objects (02 section 3.2, 03 section 1, 06) ---- */

struct uvm_va_space;
struct uvm_gpu_va_space;
struct uvm_user_channel;

/* instance pointer -> user channel attribution (03 section 3.2, 08 section 3) */
struct uvm_instance_entry {
	TAILQ_ENTRY(uvm_instance_entry) link;
	uint64_t		inst_phys;
	uvm_aperture_t		aperture;
	struct uvm_user_channel	*channel;
};

struct uvm_fault_buffer {
	struct mtx		service_lock;	/* taken as a binary semaphore */
	bool			service_busy;
	uint32_t		entries;
	uint32_t		cached_get;
	uint32_t		cached_put;
	struct task		task;
	uint64_t		faults_fetched;
	uint64_t		faults_cancelled;
	uint64_t		faults_stale;
	uint64_t		replays;
	uint64_t		flushes;
	uint64_t		bottom_halves;
	uint64_t		overflows;
};

struct uvm_nonreplayable_buffer {
	struct mtx		service_lock;
	bool			service_busy;
	struct task		task;
	uint8_t			*packets;	/* nonReplayable.bufferSize bytes */
	uint64_t		faults_fetched;
	uint64_t		faults_reported;
	uint64_t		bottom_halves;
};

struct uvm_gpu {
	uvm_gpu_id_t		id;
	u_int			refs;		/* VA spaces that registered it plus retainers */
	NvProcessorUuid		uuid;
	char			name[UVM_GPU_NAME_LENGTH];
	struct uvm_core_device	*core_dev;	/* the device of the core, when it has one */
	UvmGpuInfo		info;
	UvmGpuPlatformInfo	platform;
	UvmGpuFbInfo		fb;
	enum uvm_fb_state	fb_state;	/* absent, usable or broken: the frame buffer information */
	UvmGpuEccInfo		ecc;
	UvmGpuNvlinkInfo	nvlink;
	UvmGpuCaps		caps;
	UvmGpuAddressSpaceInfo	as_info;
	UvmGpuCopyEnginesCaps	ce_caps;
	UvmGpuFaultInfo		fault_info;
	uvmGpuDeviceHandle	rm_device;
	uvmGpuAddressSpaceHandle rm_as;
	void			*pma;		/* NULL on a GPU without video memory: RM has no PMA there */
	const UvmPmaStatistics	*pma_stats;	/* NULL with it */
	bool			pma_callbacks_registered;
	bool			fault_info_valid;
	bool			owns_fault_intr;
	bool			in_table;
	const struct uvm_hal_generation *gen;
	uint32_t		mmu_version;
	uint64_t		max_channel_va;
	bus_dma_tag_t		dmat;		/* one-page tag: page tables and buffers the GPU reads */
	struct uvm_channel_manager *chmgr;
	struct taskqueue	*bh_tq;		/* bottom halves */
	struct taskqueue	*kill_tq;	/* report non-replayable faults to RM */
	struct mtx		isr_lock;	/* interrupt state */
	int			intr_disable_count;
	bool			isr_suspended;
	bool			replayable_intr_enabled;
	struct uvm_fault_buffer	replayable;
	struct uvm_nonreplayable_buffer nonreplayable;
	struct mtx		instance_lock;
	TAILQ_HEAD(, uvm_instance_entry) instances;
	uint64_t		isr_top_halves;
};

NV_STATUS uvm_gpu_retain_by_uuid(const NvProcessorUuid *uuid, struct uvm_gpu **out);
NV_STATUS uvm_gpu_retain_by_uuid_client(const NvProcessorUuid *uuid, const UvmGpuClientInfo *client,
    struct uvm_gpu **out);
NV_STATUS uvm_gpu_fault_top_half(struct uvm_gpu *gpu);
void	uvm_gpu_release(struct uvm_gpu *gpu);
struct uvm_gpu *uvm_gpu_lookup_uuid_locked(const NvProcessorUuid *uuid);
NV_STATUS uvm_gpu_isr_top_half(const NvProcessorUuid *uuid);
void	uvm_gpu_fault_buffer_flush(struct uvm_gpu *gpu);
void	uvm_gpu_instance_add(struct uvm_gpu *gpu, struct uvm_user_channel *ch);
void	uvm_gpu_instance_remove(struct uvm_gpu *gpu, struct uvm_user_channel *ch);
struct uvm_user_channel *uvm_gpu_instance_lookup(struct uvm_gpu *gpu, uint64_t inst_phys, uvm_aperture_t ap);
NV_STATUS uvm_gpu_suspend_all(void);
NV_STATUS uvm_gpu_resume_all(void);
NV_STATUS uvm_gpu_sysmem_alloc(struct uvm_gpu *gpu, size_t bytes, void **kva, bus_dmamap_t *map, bus_addr_t *bus);
void	uvm_gpu_sysmem_free(struct uvm_gpu *gpu, void *kva, bus_dmamap_t map, size_t bytes);
uint64_t uvm_gpu_dma_address(const struct uvm_gpu *gpu, bus_addr_t bus);

/* ---- the NVIDIA backend of the core (sys/uvm_backend_nvidia.c) ---- */

/* the backend that is registered with the core when the module loads */
extern struct uvm_core_backend uvm_nvidia_backend;

/* the status of the vendor that a core errno becomes */
NV_STATUS uvm_nvidia_core_status(int core_errno);

#endif /* _UVM_GPU_TYPES_H_ */
