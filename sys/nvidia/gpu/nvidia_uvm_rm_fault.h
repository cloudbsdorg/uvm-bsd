/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * nvidia_uvm_rm_fault.h - the RM fault, PMA, peer, access counter structures and the callback table
 */

#ifndef _NVIDIA_UVM_RM_FAULT_H_
#define	_NVIDIA_UVM_RM_FAULT_H_

#include "nvidia/gpu/nvidia_uvm_rm_channel.h"

/* UvmPmaAllocationOptions (56) */
typedef struct {
	NvU32	flags;			/* @0 */
	NvU32	minimumSpeed;		/* @4 */
	NvU64	physBegin;		/* @8 */
	NvU64	physEnd;		/* @16 */
	NvU32	regionId;		/* @24 */
	NvU64	alignment;		/* @32 */
	NvU64	numPagesAllocated;	/* OUT @40 */
	NvU32	resultFlags;		/* OUT @48 */
} UvmPmaAllocationOptions;

#define	UVM_PMA_ALLOCATE_DONT_EVICT		(1u << 0)
#define	UVM_PMA_ALLOCATE_PINNED			(1u << 1)
#define	UVM_PMA_ALLOCATE_SPECIFY_MINIMUM_SPEED	(1u << 2)
#define	UVM_PMA_ALLOCATE_SPECIFY_ADDRESS_RANGE	(1u << 3)
#define	UVM_PMA_ALLOCATE_SPECIFY_REGION_ID	(1u << 4)
#define	UVM_PMA_ALLOCATE_PREFER_SLOWEST		(1u << 5)
#define	UVM_PMA_ALLOCATE_CONTIGUOUS		(1u << 6)
#define	UVM_PMA_ALLOCATE_PERSISTENT		(1u << 7)
#define	UVM_PMA_ALLOCATE_PROTECTED_REGION	(1u << 8)
#define	UVM_PMA_ALLOCATE_FORCE_ALIGNMENT	(1u << 9)
#define	UVM_PMA_ALLOCATE_NO_ZERO		(1u << 10)
#define	UVM_PMA_ALLOCATE_TURN_BLACKLIST_OFF	(1u << 11)
#define	UVM_PMA_ALLOCATE_ALLOW_PARTIAL		(1u << 12)
#define	UVM_PMA_ALLOCATE_RESULT_IS_ZERO		(1u << 0)
#define	UVM_PMA_FREE_IS_ZERO			(1u << 0)
#define	UVM_PMA_CALLED_FROM_PMA_EVICTION	16384

/* UvmPmaStatistics (48): read-only to UVM */
typedef struct {
	volatile NvU64	numPages2m;
	volatile NvU64	numFreePages64k;
	volatile NvU64	numFreePages2m;
	volatile NvU64	numPages2mProtected;
	volatile NvU64	numFreePages64kProtected;
	volatile NvU64	numFreePages2mProtected;
} UvmPmaStatistics;

/* UvmPlatformInfo (2) */
typedef struct {
	NvBool	atsSupported;
	NvBool	confComputingEnabled;
} UvmPlatformInfo;

/*
 * UvmGpuPlatformInfo (24): the FreeBSD glue's output of
 * nvUvmInterfaceRegisterGpu.  It never crosses into the RM core, so its
 * shape is this port's own: the PCI device_t and the DMA window RM
 * programmed for the GPU.
 */
typedef struct {
	void	*dev;				/* device_t */
	NvU64	dma_addressable_start;
	NvU64	dma_addressable_limit;
} UvmGpuPlatformInfo;

/* UvmGpuP2PCapsParams (64) */
typedef struct {
	NvU32	peerIds[2];		/* @0 */
	NvU32	egmPeerIds[2];		/* @8 */
	NvU32	p2pLink;		/* @16 */
	NvU32	optimalNvlinkWriteCEs[2]; /* @20 */
	NvU32	totalLinkLineRateMBps;	/* @28 */
	NvU64	bar1DmaAddress[2];	/* @32 */
	NvU64	bar1DmaSize[2];		/* @48 */
} UvmGpuP2PCapsParams;

/* UvmGpuAccessCntrInfo (72), UvmGpuAccessCntrConfig (8) */
typedef struct {
	volatile NvU32	*pAccessCntrBufferGet;	/* @0 */
	volatile NvU32	*pAccessCntrBufferPut;	/* @8 */
	volatile NvU32	*pAccessCntrBufferFull;	/* @16 */
	volatile NvU32	*pHubIntr;		/* @24 */
	volatile NvU32	*pHubIntrEnSet;		/* @32 */
	volatile NvU32	*pHubIntrEnClear;	/* @40 */
	NvU32		accessCounterMask;	/* @48 */
	void		*bufferAddress;		/* @56 */
	NvU32		bufferSize;		/* @64 */
	NvHandle	accessCntrBufferHandle;	/* @68 */
} UvmGpuAccessCntrInfo;

typedef struct {
	NvU32	granularity;	/* 0 64K, 1 2M, 2 16M, 3 16G */
	NvU32	threshold;	/* 1..65535 */
} UvmGpuAccessCntrConfig;

/* PMA eviction callbacks UVM registers (02 section 3.9) */
typedef NV_STATUS (*uvmPmaEvictPagesCallback)(void *callbackData, NvU64 pageSize,
    NvU64 *pPages, NvU32 count, NvU64 physBegin, NvU64 physEnd, NvU32 memType);
typedef NV_STATUS (*uvmPmaEvictRangeCallback)(void *callbackData, NvU64 physBegin,
    NvU64 physEnd, NvU32 memType);

/*
 * The callback table UVM installs with nvUvmInterfaceRegisterUvmCallbacks
 * (02 section 5).  isrTopHalf is called from nvidia.ko's interrupt path
 * before RM's own servicing; it returns NV_OK when it scheduled servicing,
 * NV_WARN_MORE_PROCESSING_REQUIRED when UVM work was pending but could not
 * be taken, NV_ERR_NO_INTR_PENDING when there was no UVM work.
 */
struct UvmOpsUvmEvents {
	NV_STATUS (*suspend)(void);				/* @0 */
	NV_STATUS (*resume)(void);				/* @8 */
	NV_STATUS (*startDevice)(const NvProcessorUuid *);	/* @16, may be NULL */
	NV_STATUS (*stopDevice)(const NvProcessorUuid *);	/* @24, may be NULL */
	NV_STATUS (*isrTopHalf)(const NvProcessorUuid *);	/* @32 */
	NV_STATUS (*drainP2P)(const NvProcessorUuid *);		/* @40 */
	NV_STATUS (*resumeP2P)(const NvProcessorUuid *);	/* @48 */
};

#endif /* _NVIDIA_UVM_RM_FAULT_H_ */
