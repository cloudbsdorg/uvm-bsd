# Copyright (c) 2026 REVYTECH, Inc.
# SPDX-License-Identifier: BSD-2-Clause
#
# nvidia-uvm.ko: the clean-room UVM driver for FreeBSD (uvm-spec r1).
# Build against the kernel source the running kernel was built from:
#   make SYSDIR=/path/to/sys
# The module links against nvidia.ko's exported nvUvmInterface* symbols
# (nvidia-gb10-freebsd, branch agent/uvm-phase0 or later).  It needs no
# Linuxulator and imports nothing from linux* or LinuxKPI: the Linux ioctl
# bridge is the optional module linux/nvidia-uvm-linux.ko (Track #2363).

KMOD=	nvidia-uvm
SRCS=	uvm_main.c uvm_ioctl.c uvm_ioctl_init.c uvm_ioctl_client.c uvm_ioctl_gpu.c uvm_ioctl_mem.c uvm_gpu.c uvm_gpu_support.c uvm_gpu_intr.c uvm_channel.c uvm_backend_nvidia.c \
	uvm_page_tree.c uvm_page_tree_table.c uvm_page_tree_vec.c uvm_faults.c uvm_mmap.c \
	uvm_core_range.c uvm_core_group.c uvm_core_device.c
SRCS+=	uvm_channel_debug.c uvm_channel_tracker.c uvm_channel_progress.c uvm_channel_push.c uvm_channel_probe.c
# the HAL generations: one directory per generation in nvidia/chips/, each registering in a linker set; a new
# generation is a new directory and one more word here
CHIPS=	ga10x ad10x gh100 gb100 gb20x
.for chip in ${CHIPS}
SRCS+=	${chip}_generation.c
.PATH: ${.CURDIR}/nvidia/chips/${chip}
.endfor
SRCS+=	uvm_va_space.c uvm_va_space_range.c uvm_va_space_group.c uvm_va_space_gpu.c uvm_va_space_mm.c \
	uvm_va_space_channel.c uvm_va_space_sema.c uvm_va_space_managed.c uvm_va_space_ext_mapping.c \
	uvm_va_space_ext_requests.c uvm_va_space_sked.c uvm_va_space_gpu_va_space.c
# the one symbol a compatibility provider (sys/linux/nvidia-uvm-linux.ko) imports; every other symbol stays local
EXPORT_SYMS=	uvm_cdev_is_ours
SRCS+=	bus_if.h device_if.h vnode_if.h opt_global.h

CFLAGS+=	-I${.CURDIR} -I${.CURDIR}/core
# every warning is an error: a sign-compare or a missing prototype is a bug here
WERROR=	-Werror
CWARNFLAGS+=	-Wall -Wextra -Wno-unused-parameter -Wmissing-prototypes -Wstrict-prototypes

# the vendor-neutral core lives in its own directory; its sources are found
# there, so that its objects are built beside the module's other objects and
# the core's directory holds sources only
.PATH: ${.CURDIR}/core
# the VA space, split by concern (ranges, channels, semaphore pools, external mappings, GPU registration)
.PATH: ${.CURDIR}/va_space
# the NVIDIA backend: ioctl layer, GPU object and RM glue, channels, fault handling, page trees
.for dir in ioctl gpu channel faults page_tree
.PATH: ${.CURDIR}/nvidia/${dir}
.endfor

# The base toolchain only.  A PATH with /usr/local/bin first picks up
# binutils' GNU ld and objcopy, and GNU ld links a .ko that the kernel's
# link_elf cannot resolve ("symbol nvUvmInterfaceChannelDestroy undefined");
# that cost three test boots on amp001 (2026-11-19/20).
LD=		/usr/bin/ld
OBJCOPY=	/usr/bin/objcopy

.include <bsd.kmod.mk>

# refuse a module that base lld did not link, whatever PATH or LD said
all: toolchain-check
toolchain-check: ${PROG}
	@if ! readelf -p .comment ${PROG} 2>/dev/null | grep -q 'Linker: LLD'; then \
		echo "${PROG}: not linked by the base lld (/usr/bin/ld); check PATH and LD" >&2; \
		rm -f ${PROG}; exit 1; \
	fi
