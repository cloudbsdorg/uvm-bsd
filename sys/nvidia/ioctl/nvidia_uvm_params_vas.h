/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * nvidia_uvm_params_vas.h - the parameter structures of initialisation, GPU, VA space, channel, peer, range group, external range and semaphore pool requests (01 section 5.1 to 5.6, 5.8, 5.12)
 */

#ifndef _NVIDIA_UVM_PARAMS_VAS_H_
#define	_NVIDIA_UVM_PARAMS_VAS_H_

#include "nvidia/ioctl/nvidia_uvm_types.h"

/* 5.1 initialisation family */
typedef struct {
	NvU64		flags UVM_ALIGN8;	/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_INITIALIZE_PARAMS;

typedef struct {
	NvS32		uvmFd;			/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_MM_INITIALIZE_PARAMS;

typedef struct {
	NvU32		is8Supported;		/* OUT */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_IS_8_SUPPORTED_PARAMS;

typedef struct {
	NvBool		pageableMemAccess;	/* OUT */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_PAGEABLE_MEM_ACCESS_PARAMS;

typedef struct {
	NvProcessorUuid	gpu_uuid;		/* IN */
	NvBool		pageableMemAccess;	/* OUT */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_PAGEABLE_MEM_ACCESS_ON_GPU_PARAMS;

/* 5.2 GPU registration */
typedef struct {
	NvProcessorUuid	gpu_uuid;		/* IN/OUT */
	NvBool		numaEnabled;		/* OUT */
	NvS32		numaNodeId;		/* OUT */
	NvS32		rmCtrlFd;		/* IN */
	NvHandle	hClient;		/* IN */
	NvHandle	hSmcPartRef;		/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_REGISTER_GPU_PARAMS;

typedef struct {
	NvProcessorUuid	gpu_uuid;		/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_UNREGISTER_GPU_PARAMS;

/* 5.3 GPU VA space registration */
typedef struct {
	NvProcessorUuid	gpuUuid;		/* IN */
	NvS32		rmCtrlFd;		/* IN */
	NvHandle	hClient;		/* IN */
	NvHandle	hVaSpace;		/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_REGISTER_GPU_VASPACE_PARAMS;

typedef struct {
	NvProcessorUuid	gpuUuid;		/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_UNREGISTER_GPU_VASPACE_PARAMS;

/* 5.4 channel registration */
typedef struct {
	NvProcessorUuid	gpuUuid;		/* IN */
	NvS32		rmCtrlFd;		/* IN */
	NvHandle	hClient;		/* IN */
	NvHandle	hChannel;		/* IN */
	NvU64		base UVM_ALIGN8;	/* IN */
	NvU64		length UVM_ALIGN8;	/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_REGISTER_CHANNEL_PARAMS;

typedef struct {
	NvProcessorUuid	gpuUuid;		/* IN (unused for lookup) */
	NvHandle	hClient;		/* IN */
	NvHandle	hChannel;		/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_UNREGISTER_CHANNEL_PARAMS;

/* 5.12 peer access */
typedef struct {
	NvProcessorUuid	gpuUuidA;		/* IN */
	NvProcessorUuid	gpuUuidB;		/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_ENABLE_PEER_ACCESS_PARAMS;

typedef UVM_ENABLE_PEER_ACCESS_PARAMS UVM_DISABLE_PEER_ACCESS_PARAMS;

/* 5.8 range groups */
typedef struct {
	NvU64		rangeGroupId UVM_ALIGN8;	/* OUT */
	NV_STATUS	rmStatus;			/* OUT */
} UVM_CREATE_RANGE_GROUP_PARAMS;

typedef struct {
	NvU64		rangeGroupId UVM_ALIGN8;	/* IN */
	NV_STATUS	rmStatus;			/* OUT */
} UVM_DESTROY_RANGE_GROUP_PARAMS;

typedef struct {
	NvU64		rangeGroupId UVM_ALIGN8;	/* IN */
	NvU64		requestedBase UVM_ALIGN8;	/* IN */
	NvU64		length UVM_ALIGN8;		/* IN */
	NV_STATUS	rmStatus;			/* OUT */
} UVM_SET_RANGE_GROUP_PARAMS;

typedef struct {
	NvU64		rangeGroupIds[UVM_MAX_RANGE_GROUPS_REQUEST_SIZE] UVM_ALIGN8; /* IN */
	NvU64		numGroupIds UVM_ALIGN8;		/* IN */
	NV_STATUS	rmStatus;			/* OUT */
} UVM_PREVENT_MIGRATION_RANGE_GROUPS_PARAMS;

typedef UVM_PREVENT_MIGRATION_RANGE_GROUPS_PARAMS UVM_ALLOW_MIGRATION_RANGE_GROUPS_PARAMS;

/* 5.5 external ranges and allocations */
typedef struct {
	NvU64		base UVM_ALIGN8;	/* IN */
	NvU64		length UVM_ALIGN8;	/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_CREATE_EXTERNAL_RANGE_PARAMS;

typedef struct {
	NvU64		base UVM_ALIGN8;	/* IN */
	NvU64		length UVM_ALIGN8;	/* IN */
	NvU64		offset UVM_ALIGN8;	/* IN */
	UvmGpuMappingAttributes perGpuAttributes[UVM_MAX_GPUS];	/* IN */
	NvU64		gpuAttributesCount UVM_ALIGN8;	/* IN */
	NvS32		rmCtrlFd;		/* IN */
	NvU32		hClient;		/* IN */
	NvU32		hMemory;		/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_MAP_EXTERNAL_ALLOCATION_PARAMS;

typedef struct {
	NvU64		base UVM_ALIGN8;	/* IN */
	NvU64		length UVM_ALIGN8;	/* IN */
	NvProcessorUuid	gpuUuid;		/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_MAP_EXTERNAL_SPARSE_PARAMS;

typedef UVM_MAP_EXTERNAL_SPARSE_PARAMS UVM_UNMAP_EXTERNAL_PARAMS;
typedef UVM_MAP_EXTERNAL_SPARSE_PARAMS UVM_MAP_DYNAMIC_PARALLELISM_REGION_PARAMS;

typedef struct {
	NvU64		base UVM_ALIGN8;	/* IN */
	NvU64		length UVM_ALIGN8;	/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_FREE_PARAMS;

typedef UVM_FREE_PARAMS UVM_VALIDATE_VA_RANGE_PARAMS;

/* 5.6 semaphore pools */
typedef struct {
	NvU64		base UVM_ALIGN8;	/* IN */
	NvU64		length UVM_ALIGN8;	/* IN */
	UvmGpuMappingAttributes perGpuAttributes[UVM_MAX_GPUS];	/* IN */
	NvU64		gpuAttributesCount UVM_ALIGN8;	/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_ALLOC_SEMAPHORE_POOL_PARAMS;

#endif /* _NVIDIA_UVM_PARAMS_VAS_H_ */
