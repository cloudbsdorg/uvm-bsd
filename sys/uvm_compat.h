/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_compat.h - the interface nvidia-uvm.ko exports to a compatibility
 * provider (today only nvidia-uvm-linux.ko, Track #2363).  The native module
 * knows nothing of any provider; a provider asks it whether a device is one
 * of its two nodes and then enters the kernel's ioctl path with the native
 * encoding of nvidia_uvm_ioctl.h.
 */
#ifndef _UVM_COMPAT_H_
#define _UVM_COMPAT_H_

#ifdef _KERNEL
#include <sys/types.h>
#else
#include <stdbool.h>
#endif

struct cdev;

/* true when cdev is /dev/nvidia-uvm or /dev/nvidia-uvm-tools of the loaded native module */
bool	uvm_cdev_is_ours(struct cdev *cdev);

#endif /* _UVM_COMPAT_H_ */
