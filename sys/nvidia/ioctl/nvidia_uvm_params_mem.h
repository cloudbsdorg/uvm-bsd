/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * nvidia_uvm_params_mem.h - the parameter structures of managed memory, migration, atomics, teardown, tools and access counter requests (01 section 5.7, 5.9 to 5.13)
 */

#ifndef _NVIDIA_UVM_PARAMS_MEM_H_
#define	_NVIDIA_UVM_PARAMS_MEM_H_

#include "nvidia/ioctl/nvidia_uvm_types.h"

/* 5.7 managed memory policy and migration */
typedef struct {
	NvU64		requestedBase UVM_ALIGN8;	/* IN */
	NvU64		length UVM_ALIGN8;		/* IN */
	NvProcessorUuid	preferredLocation;		/* IN */
	NvS32		preferredCpuNumaNode;		/* IN */
	NV_STATUS	rmStatus;			/* OUT */
} UVM_SET_PREFERRED_LOCATION_PARAMS;

typedef struct {
	NvU64		requestedBase UVM_ALIGN8;	/* IN */
	NvU64		length UVM_ALIGN8;		/* IN */
	NV_STATUS	rmStatus;			/* OUT */
} UVM_UNSET_PREFERRED_LOCATION_PARAMS;

typedef struct {
	NvU64		requestedBase UVM_ALIGN8;	/* IN */
	NvU64		length UVM_ALIGN8;		/* IN */
	NvProcessorUuid	accessedByUuid;			/* IN */
	NV_STATUS	rmStatus;			/* OUT */
} UVM_SET_ACCESSED_BY_PARAMS;

typedef UVM_SET_ACCESSED_BY_PARAMS UVM_UNSET_ACCESSED_BY_PARAMS;
typedef UVM_UNSET_PREFERRED_LOCATION_PARAMS UVM_ENABLE_READ_DUPLICATION_PARAMS;
typedef UVM_UNSET_PREFERRED_LOCATION_PARAMS UVM_DISABLE_READ_DUPLICATION_PARAMS;

typedef struct {
	NvU64		base UVM_ALIGN8;		/* IN */
	NvU64		length UVM_ALIGN8;		/* IN */
	NvProcessorUuid	destinationUuid;		/* IN */
	NvU32		flags;				/* IN */
	NvU64		semaphoreAddress UVM_ALIGN8;	/* IN */
	NvU32		semaphorePayload;		/* IN */
	NvS32		cpuNumaNode;			/* IN */
	NvU64		userSpaceStart UVM_ALIGN8;	/* OUT */
	NvU64		userSpaceLength UVM_ALIGN8;	/* OUT */
	NV_STATUS	rmStatus;			/* OUT */
} UVM_MIGRATE_PARAMS;

typedef struct {
	NvU64		rangeGroupId UVM_ALIGN8;	/* IN */
	NvProcessorUuid	destinationUuid;		/* IN */
	NV_STATUS	rmStatus;			/* OUT */
} UVM_MIGRATE_RANGE_GROUP_PARAMS;

typedef struct {
	NvU64		base UVM_ALIGN8;	/* IN */
	NvU64		length;			/* IN (naturally aligned) */
	NvU64		flags UVM_ALIGN8;	/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_DISCARD_PARAMS;

/* 5.9 system-wide atomics */
typedef struct {
	NvProcessorUuid	gpu_uuid;		/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_ENABLE_SYSTEM_WIDE_ATOMICS_PARAMS;

typedef UVM_ENABLE_SYSTEM_WIDE_ATOMICS_PARAMS UVM_DISABLE_SYSTEM_WIDE_ATOMICS_PARAMS;

/* 5.10 teardown helpers */
typedef struct {
	NV_STATUS	rmStatus;		/* OUT */
} UVM_CLEAN_UP_ZOMBIE_RESOURCES_PARAMS;

typedef struct {
	NvU64		base UVM_ALIGN8;	/* IN */
	NvU64		length UVM_ALIGN8;	/* IN */
	NvU32		flags;			/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_POPULATE_PAGEABLE_PARAMS;

/* 5.11 tools ioctls on the main node */
typedef struct {
	NvU64		buffer UVM_ALIGN8;	/* IN: user pointer */
	NvU64		size UVM_ALIGN8;	/* IN */
	NvU64		targetVa UVM_ALIGN8;	/* IN */
	NvU64		bytesRead UVM_ALIGN8;	/* OUT */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_TOOLS_READ_PROCESS_MEMORY_PARAMS;

typedef struct {
	NvU64		buffer UVM_ALIGN8;	/* IN: user pointer */
	NvU64		size UVM_ALIGN8;	/* IN */
	NvU64		targetVa UVM_ALIGN8;	/* IN */
	NvU64		bytesWritten UVM_ALIGN8;/* OUT */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_TOOLS_WRITE_PROCESS_MEMORY_PARAMS;

typedef struct {
	NvU64		tablePtr UVM_ALIGN8;	/* IN: user pointer */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_TOOLS_GET_PROCESSOR_UUID_TABLE_PARAMS;

typedef UVM_TOOLS_GET_PROCESSOR_UUID_TABLE_PARAMS UVM_TOOLS_GET_PROCESSOR_UUID_TABLE_V2_PARAMS;

typedef struct {
	NV_STATUS	rmStatus;		/* OUT */
} UVM_TOOLS_FLUSH_EVENTS_PARAMS;

/* 5.13 access counters */
typedef struct {
	NV_STATUS	rmStatus;		/* OUT */
} UVM_CLEAR_ALL_ACCESS_COUNTERS_PARAMS;

/* 5.14 device P2P memory */
typedef struct {
	NvU64		base UVM_ALIGN8;	/* IN */
	NvU64		length UVM_ALIGN8;	/* IN */
	NvU64		offset UVM_ALIGN8;	/* IN */
	NvProcessorUuid	gpuUuid;		/* IN */
	NvS32		rmCtrlFd;		/* IN */
	NvHandle	hClient;		/* IN */
	NvHandle	hMemory;		/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_ALLOC_DEVICE_P2P_PARAMS;

/* 7.1 the tools node */
typedef struct {
	NvU64		queueBuffer UVM_ALIGN8;		/* IN */
	NvU64		queueBufferSize UVM_ALIGN8;	/* IN: entries */
	NvU64		controlBuffer UVM_ALIGN8;	/* IN */
	NvProcessorUuid	processor;			/* IN */
	NvU32		allProcessors;			/* IN */
	NvU32		uvmFd;				/* IN */
	NV_STATUS	rmStatus;			/* OUT */
} UVM_TOOLS_INIT_EVENT_TRACKER_PARAMS;

typedef UVM_TOOLS_INIT_EVENT_TRACKER_PARAMS UVM_TOOLS_INIT_EVENT_TRACKER_V2_PARAMS;

typedef struct {
	NvU32		notificationThreshold;	/* IN */
	NV_STATUS	rmStatus;		/* OUT */
} UVM_TOOLS_SET_NOTIFICATION_THRESHOLD_PARAMS;

typedef struct {
	NvU64		eventTypeFlags UVM_ALIGN8;	/* IN */
	NV_STATUS	rmStatus;			/* OUT */
} UVM_TOOLS_EVENT_QUEUE_ENABLE_EVENTS_PARAMS;

typedef UVM_TOOLS_EVENT_QUEUE_ENABLE_EVENTS_PARAMS UVM_TOOLS_EVENT_QUEUE_DISABLE_EVENTS_PARAMS;

typedef struct {
	NvU64		counterTypeFlags UVM_ALIGN8;	/* IN */
	NV_STATUS	rmStatus;			/* OUT */
} UVM_TOOLS_ENABLE_COUNTERS_PARAMS;

typedef UVM_TOOLS_ENABLE_COUNTERS_PARAMS UVM_TOOLS_DISABLE_COUNTERS_PARAMS;

/* 7.2 queue control block (528 bytes, 8-aligned) */
#define	UVM_TOOLS_EVENT_TYPE_COUNT	64
typedef struct {
	NvU32		get_ahead;
	NvU32		get_behind;
	NvU32		put_ahead;
	NvU32		put_behind;
	NvU64		dropped[UVM_TOOLS_EVENT_TYPE_COUNT] UVM_ALIGN8;
} UvmToolsEventControlData;

/* 7.3 event records: V1 entries are 64 bytes, V2 entries 72 */
enum UvmEventType {
	UvmEventTypeCpuFault = 1,
	UvmEventTypeMigration = 2,
	UvmEventTypeGpuFault = 3,
	UvmEventTypeGpuFaultReplay = 4,
	UvmEventTypeFaultBufferOverflow = 5,
	UvmEventTypeFatalFault = 6,
	UvmEventTypeReadDuplicate = 7,
	UvmEventTypeReadDuplicateInvalidate = 8,
	UvmEventTypePageSizeChange = 9,
	UvmEventTypeThrashingDetected = 10,
	UvmEventTypeThrottlingStart = 11,
	UvmEventTypeThrottlingEnd = 12,
	UvmEventTypeMapRemote = 13,
	UvmEventTypeEviction = 14,
	UvmEventTypeTestHmmSplitInvalidate = 62,
	UvmEventTypeTestAccessCounter = 63
};
#define	UVM_TOOLS_EVENT_TYPES_ALL_MASK	0x7ffeULL	/* bits 1..14 */

typedef struct {
	NvU8	eventType;
	NvU8	accessType;
	NvU8	pad0[2];
	NvU32	cpuId;
	NvU64	address UVM_ALIGN8;
	NvU64	timeStamp UVM_ALIGN8;
	NvU32	pid;
	NvU32	threadId;
	NvU64	pc UVM_ALIGN8;
} UvmEventCpuFaultInfo;

typedef struct {
	NvU8	eventType;
	NvU8	faultType;
	NvU8	accessType;
	NvU8	processorIndex;
	NvU8	reason;
	NvU8	pad0[3];
	NvU64	address UVM_ALIGN8;
	NvU64	timeStamp UVM_ALIGN8;
} UvmEventFatalFaultInfo;

typedef struct {
	NvU8	eventType;
	NvU8	faultType;
	NvU8	reason;
	NvU8	pad0;
	NvU16	processorIndex;
	NvU8	pad1[2];
	NvU64	address UVM_ALIGN8;
	NvU64	timeStamp UVM_ALIGN8;
} UvmEventFatalFaultInfo_V2;

typedef union {
	NvU8			eventType;
	UvmEventCpuFaultInfo	cpuFault;
	UvmEventFatalFaultInfo	fatalFault;
	NvU8			raw[64];
} UvmEventEntry;

typedef union {
	NvU8			eventType;
	UvmEventCpuFaultInfo	cpuFault;
	UvmEventFatalFaultInfo_V2 fatalFault;
	NvU8			raw[72];
} UvmEventEntry_V2;

/* 7.4 counters */
#define	UVM_TOOLS_COUNTER_COUNT		10

/* 7.5 enumerations shared by events */
enum UvmEventFaultType {
	UvmFaultTypeInvalid = 0, UvmFaultTypeInvalidPde = 1, UvmFaultTypeInvalidPte = 2,
	UvmFaultTypeWrite = 3, UvmFaultTypeAtomic = 4, UvmFaultTypeInvalidPdeSize = 5,
	UvmFaultTypeLimitViolation = 6, UvmFaultTypeUnboundInstBlock = 7,
	UvmFaultTypePrivViolation = 8, UvmFaultTypePitchMaskViolation = 9,
	UvmFaultTypeWorkCreation = 10, UvmFaultTypeUnsupportedAperture = 11,
	UvmFaultTypeCompressionFailure = 12, UvmFaultTypeUnsupportedKind = 13,
	UvmFaultTypeRegionViolation = 14, UvmFaultTypePoison = 15, UvmFaultTypeCcViolation = 16
};
enum UvmEventMemoryAccessType {
	UvmEventMemoryAccessTypeInvalid = 0, UvmEventMemoryAccessTypeRead = 1,
	UvmEventMemoryAccessTypeWrite = 2, UvmEventMemoryAccessTypeAtomic = 3,
	UvmEventMemoryAccessTypePrefetch = 4
};
enum UvmEventFatalReason {
	UvmEventFatalReasonInvalidAddress = 1, UvmEventFatalReasonInvalidPermissions = 2,
	UvmEventFatalReasonInvalidFaultType = 3, UvmEventFatalReasonOutOfMemory = 4,
	UvmEventFatalReasonInternalError = 5, UvmEventFatalReasonInvalidOperation = 6
};
enum UvmEventFaultClientType {
	UvmEventFaultClientTypeGpc = 1, UvmEventFaultClientTypeHub = 2
};

#endif /* _NVIDIA_UVM_PARAMS_MEM_H_ */
