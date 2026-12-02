# Copyright (c) 2026 REVYTECH, Inc.
# SPDX-License-Identifier: BSD-2-Clause
#
# nvidia-uvm-linux.ko: the optional Linux ioctl bridge of nvidia-uvm.ko (Track #2363).
# It needs the Linuxulator (its interface of this architecture: linux64elf on arm64, linux64 on amd64,
# and linux_common) and the native nvidia-uvm.ko; the native module needs neither.  Build with
#   make SYSDIR=/path/to/sys
# (the Makefile above this directory's parent builds both).

KMOD=	nvidia-uvm-linux
SRCS=	uvm_linux.c
SRCS+=	bus_if.h device_if.h vnode_if.h opt_global.h

CFLAGS+=	-I${.CURDIR} -I${.CURDIR}/..
WERROR=	-Werror
CWARNFLAGS+=	-Wall -Wextra -Wno-unused-parameter -Wmissing-prototypes -Wstrict-prototypes

# base lld only, as for nvidia-uvm.ko (see ../Makefile)
LD=		/usr/bin/ld
OBJCOPY=	/usr/bin/objcopy

.include <bsd.kmod.mk>

# The bridge is loaded beside the native module and imports uvm_cdev_is_ours from it, so a native module
# that was rebuilt makes the bridge stale: relink it, so the bridge is never older than the module it
# depends on.  The dependency is declared only when the native module is there: the bridge can also be
# built on its own.
.if exists(${.CURDIR}/../nvidia-uvm.ko)
${PROG}: ${.CURDIR}/../nvidia-uvm.ko
.endif

all: toolchain-check
toolchain-check: ${PROG}
	@if ! readelf -p .comment ${PROG} 2>/dev/null | grep -q 'Linker: LLD'; then \
		echo "${PROG}: not linked by the base lld (/usr/bin/ld); check PATH and LD" >&2; \
		rm -f ${PROG}; exit 1; \
	fi
