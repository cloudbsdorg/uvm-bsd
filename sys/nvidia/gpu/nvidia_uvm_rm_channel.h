/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * nvidia_uvm_rm_channel.h - the RM channel, memory and external mapping structures
 */

#ifndef _NVIDIA_UVM_RM_CHANNEL_H_
#define	_NVIDIA_UVM_RM_CHANNEL_H_

#include "nvidia/gpu/nvidia_uvm_rm_types.h"

/* UvmGpuChannelInfo (120) */
typedef struct {
	volatile NvU32	*gpGet;			/* @0 */
	volatile NvU32	*gpPut;			/* @8 */
	UvmGpuPointer	*gpFifoEntries;		/* @16 */
	NvU32		numGpFifoEntries;	/* @24 */
	NvU32		channelClassNum;	/* @28 */
	UvmRmNotification *errorNotifier;	/* @32 */
	UvmRmNotification *keyRotationNotifier;	/* @40 */
	NvU32		hwRunlistId;		/* @48 */
	NvU32		hwChannelId;		/* @52 */
	volatile NvU32	*dummyBar1Mapping;	/* @56 */
	volatile NvU32	*workSubmissionOffset;	/* @64 */
	NvU32		workSubmissionToken;	/* @72 */
	volatile NvU32	*pWorkSubmissionToken;	/* @80 */
	NvU64		gpFifoGpuVa;		/* @88 */
	NvU64		gpPutGpuVa;		/* @96 */
	NvU64		gpGetGpuVa;		/* @104 */
	NvU64		workSubmissionOffsetGpuVa; /* @112 */
} UvmGpuChannelInfo;

/* UvmGpuTsgAllocParams (8), UvmGpuChannelAllocParams (12) */
enum { UVM_GPU_CHANNEL_ENGINE_TYPE_GR = 1, UVM_GPU_CHANNEL_ENGINE_TYPE_CE = 2,
	UVM_GPU_CHANNEL_ENGINE_TYPE_SEC2 = 3 };
enum { UVM_BUFFER_LOCATION_DEFAULT = 0, UVM_BUFFER_LOCATION_SYS = 1,
	UVM_BUFFER_LOCATION_VID = 2 };

typedef struct {
	NvU32	engineType;
	NvU32	engineIndex;
} UvmGpuTsgAllocParams;

typedef struct {
	NvU32	numGpFifoEntries;
	NvU32	gpFifoLoc;
	NvU32	gpPutLoc;
} UvmGpuChannelAllocParams;

/* UvmGpuMemoryInfo (56) */
typedef struct {
	NvU32		kind;			/* @0 */
	NvBool		sysmem;			/* @4 */
	NvBool		egm;			/* @5 */
	NvBool		deviceDescendant;	/* @6 */
	NvU64		pageSize;		/* @8 */
	NvBool		contig;			/* @16 */
	NvU64		physAddr;		/* @24 */
	NvU64		size;			/* @32 */
	NvProcessorUuid	uuid;			/* @40 */
} UvmGpuMemoryInfo;

/* UvmGpuChannelResourceInfo (80) */
typedef struct {
	NvP64		resourceDescriptor;	/* @0, opaque RM descriptor */
	NvU32		resourceId;		/* @8 */
	NvU64		alignment;		/* @16 */
	UvmGpuMemoryInfo resourceInfo;		/* @24 */
} UvmGpuChannelResourceInfo;

/* UvmGpuChannelInstanceInfo (1120) */
#define	UVM_GPU_CHANNEL_MAX_RESOURCES	13
typedef struct {
	NvU64		base;			/* @0 instance block physical address */
	NvBool		sysmem;			/* @8 */
	NvU32		runlistId;		/* @12 */
	NvU32		chId;			/* @16 */
	NvBool		bInSubctx;		/* @20 */
	NvU32		subctxId;		/* @24 */
	NvBool		bTsgChannel;		/* @28 */
	NvU32		tsgId;			/* @32 */
	NvU32		tsgMaxSubctxCount;	/* @36 */
	UvmGpuChannelResourceInfo resourceInfo[UVM_GPU_CHANNEL_MAX_RESOURCES]; /* @40 */
	NvU32		resourceCount;		/* @1080 */
	NvU32		channelEngineType;	/* @1084 */
	NvU32		clearFaultedToken;	/* @1088 */
	volatile NvU32	*pChramChannelRegister;	/* @1096 */
	volatile NvU32	*pRunlistPRIBaseRegister; /* @1104 */
	NvU32		smcEngineId;		/* @1112 */
	NvU32		smcEngineVeIdOffset;	/* @1116 */
} UvmGpuChannelInstanceInfo;

/* UvmGpuChannelResourceBindParams (16) */
typedef struct {
	NvU32	resourceId;
	NvU64	resourceVa;
} UvmGpuChannelResourceBindParams;

/* UvmGpuExternalMappingInfo (72) */
typedef struct {
	NvU32		cachingType;		/* IN @0 */
	NvU32		mappingType;		/* IN @4 */
	NvU32		formatType;		/* IN @8 */
	NvU32		elementBits;		/* IN @12 */
	NvU32		compressionType;	/* IN @16 */
	NvU64		pteBufferSize;		/* IN @24, bytes */
	NvU64		mappingPageSize;	/* IN @32 */
	NvU64		*pteBuffer;		/* IN @40 */
	NvU64		numWrittenPtes;		/* OUT @48 */
	NvU64		numRemainingPtes;	/* OUT @56 */
	NvU32		pteSize;		/* OUT @64 */
	NvBool		bNeedL2InvalidateAtUnmap; /* OUT @68 */
} UvmGpuExternalMappingInfo;

/* UvmGpuFaultInfo (184) */
typedef struct {
	struct {
		volatile NvU32	*pFaultBufferGet;	/* @0 */
		volatile NvU32	*pFaultBufferPut;	/* @8 */
		volatile NvU32	*pFaultBufferInfo;	/* @16, deprecated */
		volatile NvU32	*pPmcIntr;		/* @24 */
		volatile NvU32	*pPmcIntrEnSet;		/* @32 */
		volatile NvU32	*pPmcIntrEnClear;	/* @40 */
		volatile NvU32	*pPrefetchCtrl;		/* @48 */
		NvU32		replayableFaultMask;	/* @56 */
		void		*bufferAddress;		/* @64 */
		NvU32		bufferSize;		/* @72, bytes */
		void		*bufferMetadata;	/* @80, CC only */
		NvU8		cslCtx[16];		/* @88, CC only */
	} replayable;
	struct {
		void		*shadowBufferAddress;	/* @104 */
		void		*shadowBufferContext;	/* @112 */
		NvU32		bufferSize;		/* @120 */
		void		*isr_sp;		/* @128, glue-allocated RM stack */
		void		*isr_bh_sp;		/* @136, glue-allocated RM stack */
		volatile NvU32	*pFaultBufferPut;	/* @144, CC only */
		NvU32		shadowBufferGet;	/* @152, CC only */
		void		*shadowBufferMetadata;	/* @160, CC only */
	} nonReplayable;
	NvHandle	faultBufferHandle;		/* @168, non-zero = initialised */
	void		*pDevice;			/* @176 */
} UvmGpuFaultInfo;

#endif /* _NVIDIA_UVM_RM_CHANNEL_H_ */
