/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * nvidia_uvm_types.h - the primitive types, enumerations, flags and the processor UUID of the user ABI (01 section 2.5)
 */

#ifndef _NVIDIA_UVM_TYPES_H_
#define	_NVIDIA_UVM_TYPES_H_

#include <sys/types.h>
#ifndef _KERNEL
#include <stddef.h>
#include <stdint.h>
#endif
#ifdef __FreeBSD__
#include <sys/ioccom.h>
#endif

#include "nvidia/ioctl/nvidia_uvm_status.h"

/* 2.5 primitive types */
typedef uint8_t		NvU8;
typedef uint16_t	NvU16;
typedef uint32_t	NvU32;
typedef uint64_t	NvU64;
typedef int32_t		NvS32;
typedef int64_t		NvS64;
typedef uint8_t		NvBool;
typedef uint32_t	NvHandle;
typedef uint64_t	NvP64;
typedef uint64_t	NvLength;

#define	NV_TRUE		((NvBool)1)
#define	NV_FALSE	((NvBool)0)

#define	UVM_ALIGN8	__attribute__((aligned(8)))

/*
 * UVM_RM_STATUS_OFFSET - where the rmStatus field sits inside a parameter
 * structure.
 *
 * It is NOT sizeof(type) - sizeof(NV_STATUS).  A parameter structure whose
 * alignment is 8 and whose last field before rmStatus is 64-bit wide ends
 * with four bytes of tail padding, so the field the user reads is at
 * sizeof(type) - 8, not at sizeof(type) - 4 (uvm-spec r1, 01-user-abi.md
 * section 2.2 step 4 and the layouts of section 5: UVM_INITIALIZE_PARAMS
 * has rmStatus at 8 in 16 bytes, UVM_CREATE_EXTERNAL_RANGE_PARAMS at 16 in
 * 24, UVM_MIGRATE_PARAMS at 72 in 80).  A driver that writes the status at
 * the end of the structure writes it into that padding; the user then reads
 * the value the field had before the call and never sees the answer.
 *
 * The same rule is the only one both the module and the userland tests can
 * use, so it lives here.
 */
#ifdef _KERNEL
#define	UVM_RM_STATUS_OFFSET(type)	((size_t)__offsetof(type, rmStatus))
#else
#define	UVM_RM_STATUS_OFFSET(type)	((size_t)offsetof(type, rmStatus))
#endif

typedef struct NvProcessorUuid {
	NvU8	uuid[16];
} NvProcessorUuid;

/*
 * The CPU's well-known processor UUID (01 section 2.5): the module only
 * compares for equality with it and writes it to index 0 of the tools
 * UUID table.
 */
#define	NV_PROCESSOR_UUID_CPU_DEFAULT_INITIALIZER			\
	{ { 0xa6, 0x5e, 0x0f, 0x4e, 0xd7, 0xd4, 0x7b, 0xa2,		\
	    0x50, 0x47, 0x41, 0x2c, 0x14, 0x2a, 0x77, 0x73 } }
static const NvProcessorUuid NV_PROCESSOR_UUID_CPU_DEFAULT =
    NV_PROCESSOR_UUID_CPU_DEFAULT_INITIALIZER;

/* enumerations carried in NvU32 fields */
enum {
	UvmGpuMappingTypeDefault = 0,
	UvmGpuMappingTypeReadWriteAtomic = 1,
	UvmGpuMappingTypeReadWrite = 2,
	UvmGpuMappingTypeReadOnly = 3,
	UvmGpuMappingTypeCount = 4
};
enum {
	UvmGpuCachingTypeDefault = 0,
	UvmGpuCachingTypeForceUncached = 1,
	UvmGpuCachingTypeForceCached = 2,
	UvmGpuCachingTypeCount = 3
};
enum {
	UvmGpuFormatTypeDefault = 0,
	UvmGpuFormatTypeBlockLinear = 1,
	UvmGpuFormatTypeCount = 2
};
enum {
	UvmGpuFormatElementBitsDefault = 0,
	UvmGpuFormatElementBits8 = 1,
	UvmGpuFormatElementBits16 = 2,
	/* 3 is not valid */
	UvmGpuFormatElementBits32 = 4,
	UvmGpuFormatElementBits64 = 5,
	UvmGpuFormatElementBits128 = 6,
	UvmGpuFormatElementBitsCount = 7
};
enum {
	UvmGpuCompressionTypeDefault = 0,
	UvmGpuCompressionTypeEnabledNoPlc = 1,
	UvmGpuCompressionTypeCount = 2
};

typedef struct UvmGpuMappingAttributes {
	NvProcessorUuid	gpuUuid;
	NvU32		gpuMappingType;
	NvU32		gpuCachingType;
	NvU32		gpuFormatType;
	NvU32		gpuElementBits;
	NvU32		gpuCompressionType;
} UvmGpuMappingAttributes;

#define	UVM_MAX_GPUS		256
#define	UVM_MAX_GPUS_V1		32
#define	UVM_MAX_RANGE_GROUPS_REQUEST_SIZE	32

/* 3.3 UVM_INITIALIZE flags */
#define	UVM_INIT_FLAGS_DISABLE_HMM			((NvU64)1 << 0)
#define	UVM_INIT_FLAGS_MULTI_PROCESS_SHARING_MODE	((NvU64)1 << 1)
#define	UVM_INIT_FLAGS_MASK	(UVM_INIT_FLAGS_DISABLE_HMM |		\
	UVM_INIT_FLAGS_MULTI_PROCESS_SHARING_MODE)

/* 5.7 UVM_MIGRATE flags */
#define	UVM_MIGRATE_FLAG_ASYNC		((NvU32)1 << 0)
#define	UVM_MIGRATE_FLAGS_TEST_ALL	((NvU32)3 << 1)	/* test-only bits */
#define	UVM_DISCARD_FLAGS_UNMAP		((NvU64)1)

#endif /* _NVIDIA_UVM_TYPES_H_ */
