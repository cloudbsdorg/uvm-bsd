/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * nvidia_uvm_rm_types.h - RM handles and the GPU, address space, allocation and frame buffer information structures (02-rm-interface.md)
 */

#ifndef _NVIDIA_UVM_RM_TYPES_H_
#define	_NVIDIA_UVM_RM_TYPES_H_

#include "nvidia/ioctl/nvidia_uvm_ioctl.h"

typedef uint64_t UvmGpuPointer;

typedef struct uvmGpuSession_tag	*uvmGpuSessionHandle;
typedef struct uvmGpuDevice_tag		*uvmGpuDeviceHandle;
typedef struct uvmGpuAddressSpace_tag	*uvmGpuAddressSpaceHandle;
typedef struct uvmGpuTsg_tag		*uvmGpuTsgHandle;
typedef struct uvmGpuChannel_tag	*uvmGpuChannelHandle;
typedef void				*uvmGpuRetainedChannelHandle;

/* 16-byte RM notification record: its status half-word at byte 14 */
typedef struct {
	NvU32	timeStampLo;
	NvU32	timeStampHi;
	NvU32	info32;
	NvU16	info16;
	NvU16	status;
} UvmRmNotification;

/* UvmGpuClientInfo (8) */
typedef struct {
	NvHandle	hClient;
	NvHandle	hSmcPartRef;
} UvmGpuClientInfo;

/* UvmGpuConfComputeCaps (2) */
typedef struct {
	NvBool	bConfComputingEnabled;
	NvBool	bKeyRotationEnabled;
} UvmGpuConfComputeCaps;

/* UvmGpuInfo (240, align 8) */
#define	UVM_GPU_NAME_LENGTH	0x40
typedef struct {
	char		name[UVM_GPU_NAME_LENGTH];	/* @0 */
	NvProcessorUuid	uuid;				/* @64 */
	NvU32		gpuArch;			/* @80 */
	NvU32		gpuImplementation;		/* @84 */
	NvU32		hostClass;			/* @88 */
	NvU32		ceClass;			/* @92 */
	NvU32		computeClass;			/* @96 */
	NvBool		gpuInTcc;			/* @100 */
	NvU32		subdeviceCount;			/* @104 */
	NvU32		virtMode;			/* @108 */
	NvBool		isSimulated;			/* @112 */
	NvU32		gpcCount;			/* @116 */
	NvU32		maxGpcCount;			/* @120 */
	NvU32		tpcCount;			/* @124 */
	NvU32		maxTpcPerGpcCount;		/* @128 */
	NvU32		accessCntrBufferCount;		/* @132 */
	NvBool		smcEnabled;			/* @136 */
	NvU32		smcSwizzId;			/* @140 */
	UvmGpuClientInfo smcUserClientInfo;		/* @144 */
	UvmGpuConfComputeCaps gpuConfComputeCaps;	/* @152 */
	NvU32		sysmemLink;			/* @156 */
	NvU32		sysmemLinkRateMBps;		/* @160 */
	NvU64		systemMemoryWindowStart;	/* @168 */
	NvU64		systemMemoryWindowSize;		/* @176 */
	NvBool		connectedToSwitch;		/* @184 */
	NvU64		nvswitchMemoryWindowStart;	/* @192 */
	NvBool		egmEnabled;			/* @200 */
	NvU8		egmPeerId;			/* @201 */
	NvU64		egmBaseAddr;			/* @208 */
	NvU64		nvswitchEgmMemoryWindowStart;	/* @216 */
	NvBool		atsSupport;			/* @224 */
	NvBool		nonPasidAtsSupport;		/* @225 */
	NvBool		cdmmEnabled;			/* @226 */
	NvBool		nvlDirectConnect;		/* @227 */
	NvU64		nvlDirectConnectMemoryWindowStart; /* @232 */
} UvmGpuInfo;

/* UvmGpuInfo.virtMode */
enum { UVM_VIRT_MODE_NONE = 0, UVM_VIRT_MODE_LEGACY = 1,
	UVM_VIRT_MODE_SRIOV_HEAVY = 2, UVM_VIRT_MODE_SRIOV_STANDARD = 3 };
/* UvmGpuInfo.sysmemLink, UvmGpuP2PCapsParams.p2pLink */
enum { UVM_LINK_TYPE_NONE = 0, UVM_LINK_TYPE_PCIE = 1, UVM_LINK_TYPE_NVLINK_1 = 2,
	UVM_LINK_TYPE_NVLINK_2 = 3, UVM_LINK_TYPE_NVLINK_3 = 4, UVM_LINK_TYPE_NVLINK_4 = 5,
	UVM_LINK_TYPE_NVLINK_5 = 6, UVM_LINK_TYPE_C2C = 7 };

/* UvmGpuCaps (8) */
typedef struct {
	NvBool	numaEnabled;
	NvU32	numaNodeId;
} UvmGpuCaps;

/* UvmGpuAddressSpaceInfo (48) */
typedef struct {
	NvU64		bigPageSize;		/* @0 */
	NvBool		atsEnabled;		/* @8 */
	volatile NvU32	*time0Offset;		/* @16 */
	volatile NvU32	*time1Offset;		/* @24 */
	NvU32		maxSubctxCount;		/* @32 */
	NvBool		smcEnabled;		/* @36 */
	NvU32		smcSwizzId;		/* @40 */
	NvU32		smcGpcCount;		/* @44 */
} UvmGpuAddressSpaceInfo;

/* UvmGpuAllocInfo (40) */
typedef struct {
	NvU64		gpuPhysOffset;		/* OUT */
	NvU64		pageSize;
	NvU64		alignment;
	NvBool		bContiguousPhysAlloc;
	NvBool		bMemGrowsDown;
	NvBool		bPersistentVidmem;
	NvHandle	hPhysHandle;
	NvBool		bUnprotected;
} UvmGpuAllocInfo;

/* UvmGpuFbInfo (64) */
typedef struct {
	NvU64		maxAllocatableAddress;	/* @0 */
	NvU32		heapSize;		/* KB @8 */
	NvU32		reservedHeapSize;	/* KB @12 */
	NvBool		bZeroFb;		/* @16 */
	NvU64		maxVidmemPageSize;	/* @24 */
	NvBool		bStaticBar1Enabled;	/* @32 */
	NvBool		bStaticBar1WriteCombined; /* @33 */
	NvU64		staticBar1StartOffset;	/* @40 */
	NvU64		staticBar1Size;		/* @48 */
	NvU32		heapStart;		/* KB @56 */
} UvmGpuFbInfo;

/* UvmGpuEccInfo (32) and UvmGpuNvlinkInfo (32) */
typedef struct {
	NvU32		eccMask;
	NvU32		eccOffset;
	void		*eccReadLocation;
	NvBool		*eccErrorNotifier;
	NvBool		bEccEnabled;
} UvmGpuEccInfo;

typedef struct {
	NvU32		nvlinkMask;
	NvU32		nvlinkOffset;
	void		*nvlinkReadLocation;
	NvBool		*nvlinkErrorNotifier;
	NvBool		bNvlinkRecoveryEnabled;
} UvmGpuNvlinkInfo;

/*
 * UvmGpuCopyEngineCaps (8): nine one-bit flags packed from bit 0 upward,
 * then the physical-engine mask.  Kept as a plain 16-bit word (no
 * bitfields) so the layout is the compiler-independent one.
 */
typedef struct {
	NvU16		flags;
	NvU16		pad;
	NvU32		cePceMask;
} UvmGpuCopyEngineCaps;

#define	UVM_CE_CAP_SUPPORTED	(1u << 0)
#define	UVM_CE_CAP_GRCE		(1u << 1)
#define	UVM_CE_CAP_SHARED	(1u << 2)
#define	UVM_CE_CAP_SYSMEM_READ	(1u << 3)
#define	UVM_CE_CAP_SYSMEM_WRITE	(1u << 4)
#define	UVM_CE_CAP_SYSMEM	(1u << 5)
#define	UVM_CE_CAP_NVLINK_P2P	(1u << 6)
#define	UVM_CE_CAP_P2P		(1u << 7)
#define	UVM_CE_CAP_SECURE	(1u << 8)
#define	UVM_CE_CAP_HAS(c, bit)	(((c)->flags & UVM_CE_CAP_##bit) != 0)

#define	UVM_COPY_ENGINE_COUNT_MAX	64
typedef struct {
	UvmGpuCopyEngineCaps copyEngineCaps[UVM_COPY_ENGINE_COUNT_MAX];
} UvmGpuCopyEnginesCaps;

#endif /* _NVIDIA_UVM_RM_TYPES_H_ */
