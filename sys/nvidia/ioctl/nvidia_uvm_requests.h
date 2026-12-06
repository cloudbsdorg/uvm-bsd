/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * nvidia_uvm_requests.h - the request numbers and the native FreeBSD request word encoding (01 section 2.1)
 */

#ifndef _NVIDIA_UVM_REQUESTS_H_
#define	_NVIDIA_UVM_REQUESTS_H_

#include "nvidia/ioctl/nvidia_uvm_types.h"

/* 2.1 request numbers: raw small integers, compared in full 32 bits */
#define	UVM_INITIALIZE				0x30000001u
#define	UVM_DEINITIALIZE			0x30000002u
#define	UVM_CREATE_RANGE_GROUP			23
#define	UVM_DESTROY_RANGE_GROUP			24
#define	UVM_REGISTER_GPU_VASPACE		25
#define	UVM_UNREGISTER_GPU_VASPACE		26
#define	UVM_REGISTER_CHANNEL			27
#define	UVM_UNREGISTER_CHANNEL			28
#define	UVM_ENABLE_PEER_ACCESS			29
#define	UVM_DISABLE_PEER_ACCESS			30
#define	UVM_SET_RANGE_GROUP			31
#define	UVM_MAP_EXTERNAL_ALLOCATION		33
#define	UVM_FREE				34
#define	UVM_REGISTER_GPU			37
#define	UVM_UNREGISTER_GPU			38
#define	UVM_PAGEABLE_MEM_ACCESS			39
#define	UVM_PREVENT_MIGRATION_RANGE_GROUPS	40
#define	UVM_ALLOW_MIGRATION_RANGE_GROUPS	41
#define	UVM_SET_PREFERRED_LOCATION		42
#define	UVM_UNSET_PREFERRED_LOCATION		43
#define	UVM_ENABLE_READ_DUPLICATION		44
#define	UVM_DISABLE_READ_DUPLICATION		45
#define	UVM_SET_ACCESSED_BY			46
#define	UVM_UNSET_ACCESSED_BY			47
#define	UVM_MIGRATE				51
#define	UVM_MIGRATE_RANGE_GROUP			53
#define	UVM_ENABLE_SYSTEM_WIDE_ATOMICS		54
#define	UVM_DISABLE_SYSTEM_WIDE_ATOMICS		55
#define	UVM_TOOLS_INIT_EVENT_TRACKER		56
#define	UVM_TOOLS_SET_NOTIFICATION_THRESHOLD	57
#define	UVM_TOOLS_EVENT_QUEUE_ENABLE_EVENTS	58
#define	UVM_TOOLS_EVENT_QUEUE_DISABLE_EVENTS	59
#define	UVM_TOOLS_ENABLE_COUNTERS		60
#define	UVM_TOOLS_DISABLE_COUNTERS		61
#define	UVM_TOOLS_READ_PROCESS_MEMORY		62
#define	UVM_TOOLS_WRITE_PROCESS_MEMORY		63
#define	UVM_TOOLS_GET_PROCESSOR_UUID_TABLE	64
#define	UVM_MAP_DYNAMIC_PARALLELISM_REGION	65
#define	UVM_UNMAP_EXTERNAL			66
#define	UVM_TOOLS_FLUSH_EVENTS			67
#define	UVM_ALLOC_SEMAPHORE_POOL		68
#define	UVM_CLEAN_UP_ZOMBIE_RESOURCES		69
#define	UVM_PAGEABLE_MEM_ACCESS_ON_GPU		70
#define	UVM_POPULATE_PAGEABLE			71
#define	UVM_VALIDATE_VA_RANGE			72
#define	UVM_CREATE_EXTERNAL_RANGE		73
#define	UVM_MAP_EXTERNAL_SPARSE			74
#define	UVM_MM_INITIALIZE			75
#define	UVM_TOOLS_INIT_EVENT_TRACKER_V2		76
#define	UVM_TOOLS_GET_PROCESSOR_UUID_TABLE_V2	77
#define	UVM_ALLOC_DEVICE_P2P			78
#define	UVM_CLEAR_ALL_ACCESS_COUNTERS		79
#define	UVM_DISCARD				80
#define	UVM_IS_8_SUPPORTED			2047

/*
 * The native FreeBSD request encoding.
 *
 * libcuda issues the raw numbers above through the Linuxulator, whose
 * ioctl path hands them to this module unchanged.  FreeBSD's own ioctl(2)
 * refuses a request word with no direction bit (ENOTTY), so a native
 * FreeBSD caller (the test harness) wraps the raw number: IOC_VOID with
 * the number in the low 16 bits, except the initialisation family whose
 * 0x3000xxxx form carries group byte 0x30 and the low byte of the number.
 * uvm_ioctl_native_decode() is the inverse; the module applies it to a
 * request that arrives through the native path.  With IOC_VOID and a zero
 * size, the kernel passes the user's argument word itself, so the
 * parameter pointer reaches the driver as it does under Linux.
 */
#define	UVM_IOCTL_NATIVE_GROUP_INIT	0x30
#ifdef __FreeBSD__
#define	UVM_IOCTL_NATIVE(n)						\
	((unsigned long)(IOC_VOID | (((n) & 0xffff0000u) == 0x30000000u ?	\
	    ((UVM_IOCTL_NATIVE_GROUP_INIT << 8) | ((n) & 0xffu)) :	\
	    ((n) & 0xffffu))))
#else
#define	UVM_IOCTL_NATIVE(n)	((unsigned long)(n))
#endif

/*
 * uvm_ioctl_native_decode - the raw UVM request number behind a native
 * FreeBSD request word, or 0 (never a valid number) when the word is not
 * one UVM_IOCTL_NATIVE() produces.
 * Time:  O(1).  Space: O(1).
 */
static inline NvU32
uvm_ioctl_native_decode(unsigned long cmd)
{
	NvU32 c = (NvU32)cmd;

	/* only IOC_VOID, zero size; everything else is not ours */
	if ((c & 0xffff0000u) != 0x20000000u)
		return (0);
	if (((c >> 8) & 0xffu) == UVM_IOCTL_NATIVE_GROUP_INIT)
		return (0x30000000u | (c & 0xffu));
	return (c & 0xffffu);
}

#endif /* _NVIDIA_UVM_REQUESTS_H_ */
