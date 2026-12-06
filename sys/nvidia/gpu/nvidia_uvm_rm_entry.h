/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * nvidia_uvm_rm_entry.h - the nvUvmInterface* entry points nvidia.ko exports (02 section 3)
 */

#ifndef _NVIDIA_UVM_RM_ENTRY_H_
#define	_NVIDIA_UVM_RM_ENTRY_H_

#include "nvidia/gpu/nvidia_uvm_rm_fault.h"

/* module lifetime (02 section 3.1) */
NV_STATUS nvUvmInterfaceSessionCreate(uvmGpuSessionHandle *session, UvmPlatformInfo *platformInfo);
void nvUvmInterfaceSessionDestroy(uvmGpuSessionHandle session);
NV_STATUS nvUvmInterfaceRegisterUvmCallbacks(const struct UvmOpsUvmEvents *ops);
void nvUvmInterfaceDeRegisterUvmOps(void);

/* GPU lifetime (02 section 3.2) */
NV_STATUS nvUvmInterfaceRegisterGpu(const NvProcessorUuid *uuid, UvmGpuPlatformInfo *platformInfo);
void nvUvmInterfaceUnregisterGpu(const NvProcessorUuid *uuid);
NV_STATUS nvUvmInterfaceGetGpuInfo(const NvProcessorUuid *uuid,
    const UvmGpuClientInfo *clientInfo, UvmGpuInfo *gpuInfo);
NV_STATUS nvUvmInterfaceDeviceCreate(uvmGpuSessionHandle session, const UvmGpuInfo *gpuInfo,
    const NvProcessorUuid *uuid, uvmGpuDeviceHandle *device, NvBool bCreateSmcPartition);
void nvUvmInterfaceDeviceDestroy(uvmGpuDeviceHandle device);
NV_STATUS nvUvmInterfaceGetFbInfo(uvmGpuDeviceHandle device, UvmGpuFbInfo *fbInfo);
NV_STATUS nvUvmInterfaceQueryCaps(uvmGpuDeviceHandle device, UvmGpuCaps *caps);
NV_STATUS nvUvmInterfaceAddressSpaceCreate(uvmGpuDeviceHandle device, NvU64 vaBase, NvU64 vaSize,
    NvBool enableAts, uvmGpuAddressSpaceHandle *vaSpace, UvmGpuAddressSpaceInfo *vaSpaceInfo);
void nvUvmInterfaceAddressSpaceDestroy(uvmGpuAddressSpaceHandle vaSpace);
NV_STATUS nvUvmInterfaceGetEccInfo(uvmGpuDeviceHandle device, UvmGpuEccInfo *eccInfo);
NV_STATUS nvUvmInterfaceGetNvlinkInfo(uvmGpuDeviceHandle device, UvmGpuNvlinkInfo *nvlinkInfo);
NV_STATUS nvUvmInterfaceGetPmaObject(uvmGpuDeviceHandle device, void **pPma,
    const UvmPmaStatistics **pPmaPubStats);
NV_STATUS nvUvmInterfacePmaRegisterEvictionCallbacks(void *pPma, uvmPmaEvictPagesCallback evictPages,
    uvmPmaEvictRangeCallback evictRange, void *callbackData);
void nvUvmInterfacePmaUnregisterEvictionCallbacks(void *pPma);
NV_STATUS nvUvmInterfaceQueryCopyEnginesCaps(uvmGpuDeviceHandle device, UvmGpuCopyEnginesCaps *caps);

/* RM-backed memory for UVM-internal buffers (02 section 3.3) */
NV_STATUS nvUvmInterfaceMemoryAllocSys(uvmGpuAddressSpaceHandle vaSpace, NvLength length,
    UvmGpuPointer *gpuPointer, UvmGpuAllocInfo *allocInfo);
NV_STATUS nvUvmInterfaceMemoryAllocFB(uvmGpuAddressSpaceHandle vaSpace, NvLength length,
    UvmGpuPointer *gpuPointer, UvmGpuAllocInfo *allocInfo);
void nvUvmInterfaceMemoryFree(uvmGpuAddressSpaceHandle vaSpace, UvmGpuPointer gpuPointer);
NV_STATUS nvUvmInterfaceMemoryCpuMap(uvmGpuAddressSpaceHandle vaSpace, UvmGpuPointer gpuPointer,
    NvLength length, void **cpuPtr, NvU64 pageSize);
void nvUvmInterfaceMemoryCpuUnMap(uvmGpuAddressSpaceHandle vaSpace, void *cpuPtr);
NV_STATUS nvUvmInterfaceDupAllocation(uvmGpuAddressSpaceHandle srcVaSpace, NvU64 srcAddress,
    uvmGpuAddressSpaceHandle dstVaSpace, NvU64 dstVaAlignment, NvU64 *dstAddress);

/* channels (02 section 3.4) */
NV_STATUS nvUvmInterfaceTsgAllocate(uvmGpuAddressSpaceHandle vaSpace,
    const UvmGpuTsgAllocParams *allocParams, uvmGpuTsgHandle *tsg);
void nvUvmInterfaceTsgDestroy(uvmGpuTsgHandle tsg);
NV_STATUS nvUvmInterfaceChannelAllocate(uvmGpuTsgHandle tsg, const UvmGpuChannelAllocParams *allocParams,
    uvmGpuChannelHandle *channel, UvmGpuChannelInfo *channelInfo);
void nvUvmInterfaceChannelDestroy(uvmGpuChannelHandle channel);

/* page directory hand-over (02 section 3.5) */
NV_STATUS nvUvmInterfaceSetPageDirectory(uvmGpuAddressSpaceHandle vaSpace, NvU64 physAddress,
    unsigned numEntries, NvBool bVidMemAperture, NvU32 pasid, NvU64 *dmaAddress);
NV_STATUS nvUvmInterfaceUnsetPageDirectory(uvmGpuAddressSpaceHandle vaSpace);
NV_STATUS nvUvmInterfaceDupAddressSpace(uvmGpuDeviceHandle device, NvHandle hUserClient,
    NvHandle hUserVASpace, uvmGpuAddressSpaceHandle *vaSpace, UvmGpuAddressSpaceInfo *vaSpaceInfo);

/*
 * Client ownership (Track #2373).  RM resolves the client handles of the entry points
 * below with kernel privilege and checks nothing about the caller, so every
 * user-supplied hClient passes nvUvmInterfaceClientHold first.  NV_OK only when fp, a
 * file the caller holds a reference on, is an open /dev/nvidiactl file of nvidia.ko and
 * hClient is an RM client allocated on that file; NV_ERR_INSUFFICIENT_PERMISSIONS
 * otherwise (nothing taken).  On NV_OK the client is held: a free of it waits, and the
 * hold keeps its own reference on fp, so the caller may drop its own at once.  Call
 * nvUvmInterfaceClientRelease exactly once per NV_OK, never after a refusal, when the
 * RM calls that use the handle are done.  Holds are per client, nest, and block nothing
 * else.  Added to nvidia.ko in nvidia-gb10-freebsd (patches/patch-zz-nvidia_client_owner_*).
 * An nvidia.ko without them makes nvidia-uvm.ko fail to load (undefined symbol).
 */
struct file;
NV_STATUS nvUvmInterfaceClientHold(struct file *fp, NvHandle hClient);
void nvUvmInterfaceClientRelease(struct file *fp, NvHandle hClient);

/* fault buffers (02 section 3.6) */
NV_STATUS nvUvmInterfaceInitFaultInfo(uvmGpuDeviceHandle device, UvmGpuFaultInfo *faultInfo);
NV_STATUS nvUvmInterfaceDestroyFaultInfo(uvmGpuDeviceHandle device, UvmGpuFaultInfo *faultInfo);
NV_STATUS nvUvmInterfaceHasPendingNonReplayableFaults(UvmGpuFaultInfo *faultInfo, NvBool *hasPending);
NV_STATUS nvUvmInterfaceGetNonReplayableFaults(UvmGpuFaultInfo *faultInfo, void *buffer, NvU32 *numFaults);
NV_STATUS nvUvmInterfaceFlushReplayableFaultBuffer(UvmGpuFaultInfo *faultInfo, NvBool bCopyAndFlush);
NV_STATUS nvUvmInterfaceTogglePrefetchFaults(UvmGpuFaultInfo *faultInfo, NvBool bEnable);
NV_STATUS nvUvmInterfaceReportNonReplayableFault(uvmGpuDeviceHandle device, const void *faultPacket);

/* interrupt ownership (02 section 3.7) */
NV_STATUS nvUvmInterfaceOwnPageFaultIntr(uvmGpuDeviceHandle device, NvBool bOwnInterrupts);
NV_STATUS nvUvmInterfaceServiceDeviceInterruptsRM(uvmGpuDeviceHandle device);

/* user objects: channels and external memory (02 section 3.8) */
NV_STATUS nvUvmInterfaceRetainChannel(uvmGpuAddressSpaceHandle vaSpace, NvHandle hClient,
    NvHandle hChannel, uvmGpuRetainedChannelHandle *retainedChannel,
    UvmGpuChannelInstanceInfo *instanceInfo);
void nvUvmInterfaceReleaseChannel(uvmGpuRetainedChannelHandle retainedChannel);
NV_STATUS nvUvmInterfaceGetChannelResourcePtes(uvmGpuAddressSpaceHandle vaSpace,
    NvP64 resourceDescriptor, NvU64 offset, NvU64 size, UvmGpuExternalMappingInfo *mappingInfo);
NV_STATUS nvUvmInterfaceBindChannelResources(uvmGpuRetainedChannelHandle retainedChannel,
    UvmGpuChannelResourceBindParams *bindParams);
void nvUvmInterfaceStopChannel(uvmGpuRetainedChannelHandle retainedChannel, NvBool bImmediate);
NV_STATUS nvUvmInterfaceDupMemory(uvmGpuDeviceHandle device, NvHandle hClient, NvHandle hPhysMemory,
    NvHandle *hDupMemory, UvmGpuMemoryInfo *memoryInfo);
NV_STATUS nvUvmInterfaceFreeDupedHandle(uvmGpuDeviceHandle device, NvHandle hDupMemory);
NV_STATUS nvUvmInterfaceGetExternalAllocPtes(uvmGpuAddressSpaceHandle vaSpace, NvHandle hDupedMemory,
    NvU64 offset, NvU64 size, UvmGpuExternalMappingInfo *mappingInfo);

/* the physical memory allocator (02 section 3.9) */
NV_STATUS nvUvmInterfacePmaAllocPages(void *pPma, NvLength pageCount, NvU64 pageSize,
    UvmPmaAllocationOptions *options, NvU64 *pPages);
NV_STATUS nvUvmInterfacePmaPinPages(void *pPma, NvU64 *pPages, NvLength pageCount, NvU64 pageSize,
    NvU32 flags);
void nvUvmInterfacePmaFreePages(void *pPma, NvU64 *pPages, NvLength pageCount, NvU64 pageSize,
    NvU32 flags);

/* peers and access counters (02 section 3.10) */
NV_STATUS nvUvmInterfaceP2pObjectCreate(uvmGpuDeviceHandle device1, uvmGpuDeviceHandle device2,
    NvHandle *hP2pObject);
void nvUvmInterfaceP2pObjectDestroy(uvmGpuSessionHandle session, NvHandle hP2pObject);
NV_STATUS nvUvmInterfaceGetP2PCaps(uvmGpuDeviceHandle device1, uvmGpuDeviceHandle device2,
    UvmGpuP2PCapsParams *params);
NV_STATUS nvUvmInterfaceInitAccessCntrInfo(uvmGpuDeviceHandle device, UvmGpuAccessCntrInfo *info,
    NvU32 index);
NV_STATUS nvUvmInterfaceDestroyAccessCntrInfo(uvmGpuDeviceHandle device, UvmGpuAccessCntrInfo *info);
NV_STATUS nvUvmInterfaceEnableAccessCntr(uvmGpuDeviceHandle device, UvmGpuAccessCntrInfo *info,
    const UvmGpuAccessCntrConfig *config);
NV_STATUS nvUvmInterfaceDisableAccessCntr(uvmGpuDeviceHandle device, UvmGpuAccessCntrInfo *info);

/* optional: tells RM an unrecoverable error happened (02 section 3.11) */
void nvUvmInterfaceReportFatalError(NV_STATUS error);

#endif /* _NVIDIA_UVM_RM_ENTRY_H_ */
