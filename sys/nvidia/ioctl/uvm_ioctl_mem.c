/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_ioctl_mem.c - the handlers of the external mapping, policy, migration, range group, atomics, teardown, peer access, device P2P and tools requests that are not a single VA space call (01 sections 5.5 to 5.14)
 */

#include "uvm.h"
#include "nvidia/ioctl/uvm_client_owner.h"
#include "nvidia/ioctl/uvm_ioctl_priv.h"

#include <sys/uio.h>
#include <sys/capsicum.h>
#include <sys/file.h>
#include <sys/filedesc.h>
#include <sys/vnode.h>
#include <vm/vm_object.h>
#include <fs/devfs/devfs_int.h>

/* a CPU NUMA node the request does not constrain: any node is accepted */
#define	UVM_NUMA_NODE_ANY	(-1)

/*
 * uvm_check_location - the processor a policy or migration request names: the CPU (and then its NUMA node must be
 * unconstrained or node 0) or a GPU registered with this VA space (the refusals are uvm_vas_gpu_registered's).
 */
static NV_STATUS
uvm_check_location(struct uvm_va_space *vas, const NvProcessorUuid *uuid, NvS32 numa_node)
{
	if (!uvm_uuid_eq(uuid, &NV_PROCESSOR_UUID_CPU_DEFAULT))
		return (uvm_vas_gpu_registered(vas, uuid, NULL));
	if (numa_node != UVM_NUMA_NODE_ANY && numa_node != 0)
		return (NV_ERR_INVALID_ARGUMENT);
	return (NV_OK);
}


NV_STATUS
uvm_h_map_external_allocation(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_MAP_EXTERNAL_ALLOCATION_PARAMS *p = params;

	(void)fd;
	return (uvm_client_run(td, UVM_OWNER_MAP_EXTERNAL_ALLOCATION, p->rmCtrlFd, p->hClient, 0, vas, params, uvm_vas_map_external_allocation));
}


NV_STATUS
uvm_h_set_preferred_location(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_SET_PREFERRED_LOCATION_PARAMS *p = params;
	NV_STATUS status;

	(void)fd; (void)td;
	status = uvm_check_location(vas, &p->preferredLocation, p->preferredCpuNumaNode);
	if (status != NV_OK)
		return (status);
	return (uvm_vas_check_managed_interval(vas, p->requestedBase, p->length));
}

NV_STATUS
uvm_h_accessed_by(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_SET_ACCESSED_BY_PARAMS *p = params;
	NV_STATUS status;

	(void)fd; (void)td;
	status = uvm_check_location(vas, &p->accessedByUuid, UVM_NUMA_NODE_ANY);
	if (status != NV_OK)
		return (status);
	return (uvm_vas_check_managed_interval(vas, p->requestedBase, p->length));
}

NV_STATUS
uvm_h_migrate(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_MIGRATE_PARAMS *p = params;
	NV_STATUS status;

	(void)fd; (void)td;
	if ((p->flags & ~UVM_MIGRATE_FLAG_ASYNC) != 0)
		return (NV_ERR_INVALID_ARGUMENT);	/* test-only bits need the built-in tests */
	if ((p->flags & UVM_MIGRATE_FLAG_ASYNC) == 0) {
		if (p->semaphoreAddress != 0)
			return (NV_ERR_INVALID_ARGUMENT);
	} else if (p->semaphoreAddress == 0 && p->semaphorePayload != 0) {
		return (NV_ERR_INVALID_ARGUMENT);
	}
	status = uvm_check_location(vas, &p->destinationUuid, p->cpuNumaNode);
	if (status != NV_OK)
		return (status);
	return (uvm_vas_check_managed_interval(vas, p->base, p->length));
}

NV_STATUS
uvm_h_migrate_range_group(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_MIGRATE_RANGE_GROUP_PARAMS *p = params;
	NV_STATUS status;

	(void)fd; (void)td;
	status = uvm_vas_range_group_lookup(vas, p->rangeGroupId);
	if (status != NV_OK)
		return (status);
	status = uvm_check_location(vas, &p->destinationUuid, UVM_NUMA_NODE_ANY);
	if (status != NV_OK)
		return (status);
	return (NV_OK);	/* the group has no intervals: nothing to migrate */
}

NV_STATUS
uvm_h_discard(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_DISCARD_PARAMS *p = params;

	(void)fd; (void)td;
	if ((p->flags & ~UVM_DISCARD_FLAGS_UNMAP) != 0)
		return (NV_ERR_INVALID_ARGUMENT);
	return (uvm_vas_check_managed_interval(vas, p->base, p->length));
}

NV_STATUS
uvm_h_create_range_group(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_CREATE_RANGE_GROUP_PARAMS *p = params;

	(void)fd; (void)td;
	return (uvm_vas_create_range_group(vas, &p->rangeGroupId));
}

NV_STATUS
uvm_h_destroy_range_group(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_DESTROY_RANGE_GROUP_PARAMS *p = params;

	(void)fd; (void)td;
	return (uvm_vas_destroy_range_group(vas, p->rangeGroupId));
}

NV_STATUS
uvm_h_set_range_group(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_SET_RANGE_GROUP_PARAMS *p = params;
	NV_STATUS status;

	(void)fd; (void)td;
	status = uvm_vas_range_group_lookup(vas, p->rangeGroupId);
	if (status != NV_OK)
		return (status);
	return (uvm_vas_check_managed_interval(vas, p->requestedBase, p->length));
}

NV_STATUS
uvm_h_migration_range_groups(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_PREVENT_MIGRATION_RANGE_GROUPS_PARAMS *p = params;
	NV_STATUS status;
	NvU64 i;

	(void)fd; (void)td;
	if (p->numGroupIds > UVM_MAX_RANGE_GROUPS_REQUEST_SIZE)
		return (NV_ERR_INVALID_ARGUMENT);
	for (i = 0; i < p->numGroupIds; i++) {
		status = uvm_vas_range_group_lookup(vas, p->rangeGroupIds[i]);
		if (status != NV_OK)
			return (status);
	}
	return (NV_OK);	/* no intervals are assigned to any group yet */
}

static NV_STATUS
uvm_h_system_wide_atomics(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td,
    bool enable)
{
	UVM_ENABLE_SYSTEM_WIDE_ATOMICS_PARAMS *p = params;

	(void)fd; (void)td;
	return (uvm_vas_set_sys_wide_atomics(vas, &p->gpu_uuid, enable));
}

NV_STATUS
uvm_h_enable_atomics(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	return (uvm_h_system_wide_atomics(fd, vas, params, td, true));
}

NV_STATUS
uvm_h_disable_atomics(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	return (uvm_h_system_wide_atomics(fd, vas, params, td, false));
}

NV_STATUS
uvm_h_ok(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	(void)fd; (void)vas; (void)params; (void)td;
	return (NV_OK);
}

NV_STATUS
uvm_h_populate_pageable(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_POPULATE_PAGEABLE_PARAMS *p = params;
	vm_map_t map;
	vm_map_entry_t entry;
	vm_offset_t start, end;

	(void)fd; (void)vas;
	if (p->flags != 0)
		return (NV_ERR_INVALID_ARGUMENT);
	if (p->length == 0 || (p->base & PAGE_MASK) != 0 || (p->length & PAGE_MASK) != 0 ||
	    p->base + p->length < p->base)
		return (NV_ERR_INVALID_ADDRESS);
	/* the interval must be readable ordinary mappings of the calling process, not device ones */
	map = &td->td_proc->p_vmspace->vm_map;
	start = (vm_offset_t)p->base;
	end = (vm_offset_t)(p->base + p->length);
	vm_map_lock_read(map);
	for (; start < end; start = entry->end) {
		if (!vm_map_lookup_entry(map, start, &entry) || (entry->protection & VM_PROT_READ) == 0 ||
		    (entry->eflags & MAP_ENTRY_IS_SUB_MAP) != 0 ||
		    (entry->object.vm_object != NULL && (entry->object.vm_object->type == OBJT_DEVICE ||
		    entry->object.vm_object->type == OBJT_MGTDEVICE))) {
			vm_map_unlock_read(map);
			return (NV_ERR_INVALID_ADDRESS);
		}
	}
	vm_map_unlock_read(map);
	/* a best-effort populate (01 section 5.10): the pages are touched on first GPU use instead */
	return (NV_OK);
}

NV_STATUS
uvm_h_tools_process_memory(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_TOOLS_READ_PROCESS_MEMORY_PARAMS *p = params;

	(void)fd; (void)td;
	p->bytesRead = 0;
	if (p->size == 0)
		return (NV_OK);
	/* only managed memory is reachable this way; its bytes are not read yet (bytesRead 0) */
	return (uvm_vas_check_managed_interval(vas, p->targetVa & ~(uint64_t)PAGE_MASK, PAGE_SIZE));
}

NV_STATUS
uvm_h_uuid_table(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_TOOLS_GET_PROCESSOR_UUID_TABLE_PARAMS *p = params;

	(void)fd; (void)td;
	return (uvm_vas_processor_uuid_table(vas, p->tablePtr, false));
}

NV_STATUS
uvm_h_uuid_table_v2(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_TOOLS_GET_PROCESSOR_UUID_TABLE_V2_PARAMS *p = params;

	(void)fd; (void)td;
	return (uvm_vas_processor_uuid_table(vas, p->tablePtr, true));
}

NV_STATUS
uvm_h_peer_access(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_ENABLE_PEER_ACCESS_PARAMS *p = params;
	NV_STATUS status;

	(void)fd; (void)td;
	status = uvm_vas_gpu_registered(vas, &p->gpuUuidA, NULL);
	if (status == NV_OK)
		status = uvm_vas_gpu_registered(vas, &p->gpuUuidB, NULL);
	if (status != NV_OK)
		return (status);
	UVM_NOT_YET("PCIe peer access", "phase 3");
	return (NV_ERR_NOT_SUPPORTED);
}

NV_STATUS
uvm_h_alloc_device_p2p(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	UVM_ALLOC_DEVICE_P2P_PARAMS *p = params;
	struct uvm_owner_hold hold;
	NV_STATUS status;

	(void)fd; (void)vas;
	/* not implemented yet, but the check is in place so the implementation cannot skip it */
	status = uvm_client_hold(td, UVM_OWNER_ALLOC_DEVICE_P2P, p->rmCtrlFd, p->hClient, 0, &hold);
	if (status != NV_OK)
		return (status);
	UVM_NOT_YET("device P2P memory", "phase 2, 11 section 6");
	uvm_client_release(td, &hold);
	return (NV_ERR_NOT_SUPPORTED);
}


NV_STATUS
uvm_h_tools_tracker(struct uvm_fd *fd, struct uvm_va_space *vas, void *params, struct thread *td)
{
	(void)fd; (void)vas; (void)params; (void)td;
	UVM_NOT_YET("the tools event trackers and counters", "phase 3");
	return (NV_ERR_NOT_SUPPORTED);
}
