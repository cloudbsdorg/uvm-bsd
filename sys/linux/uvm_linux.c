/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_linux.c - nvidia-uvm-linux.ko: the Linux ioctl bridge of nvidia-uvm.ko
 * (uvm-spec r1, 09-freebsd-facilities.md section 3), split out so that the
 * native module needs no Linuxulator (Track #2363).
 *
 * A Linux process (libcuda) issues the raw request numbers of 01 section 2.1.
 * The Linuxulator passes every request whose low 16 bits fall in [1, 2047] to
 * the handler registered here, which checks that the file is one of the two
 * nodes of nvidia-uvm.ko and re-enters the kernel's own ioctl path with the
 * native encoding of nvidia_uvm_ioctl.h, so the per-file state (devfs
 * cdevpriv) is found the same way on both paths.
 *
 * The descriptor is checked and then resolved again by number, so a descriptor
 * that another thread of the same process closes and reuses in between can
 * receive the translated request: the window and what a caller sees are
 * described at the check below.
 *
 * This module depends on nvidia_uvm and on the Linuxulator; load it only
 * when Linux binaries use the GPU.  Unloading it removes the handler.
 */

/*
 * The Linuxulator interface belongs to the architecture the bridge is built for: the loader
 * resolves a dependency against the MODULE_VERSION of the module it names, and that name is per
 * architecture (arm64: linux64elf, amd64: linux64; linux is the 32-bit interface, which this
 * branch does not build for).  Any other architecture is refused here, before the kernel headers
 * are read, instead of being silently bound to an interface it cannot use.  The same refusal is
 * repeated at the selection below, so neither guard can be lost without the other noticing.
 */
#if !defined(__aarch64__) && !defined(__amd64__)
#error "nvidia-uvm-linux.ko supports only arm64 (linux64elf) and amd64 (linux64)"
#endif

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/module.h>
#include <sys/conf.h>
#include <sys/proc.h>
#include <sys/file.h>
#include <sys/filedesc.h>
#include <sys/capsicum.h>
#include <sys/vnode.h>
#include <sys/syscallsubr.h>
#include <sys/ioccom.h>

#include <machine/../linux/linux.h>
#include <machine/../linux/linux_proto.h>
#include <compat/linux/linux_ioctl.h>

#include "nvidia/ioctl/nvidia_uvm_ioctl.h"
#include "uvm_compat.h"

/* the one definition of the request range the Linuxulator hands us and the handler accepts (01 section 2.1) */
#define	UVM_LINUX_IOCTL_LOW	1
#define	UVM_LINUX_IOCTL_HIGH	2047

static int
uvm_linux_ioctl(struct thread *td, struct linux_ioctl_args *args)
{
	struct file *fp;
	struct cdev *cdev;
	uintptr_t arg = args->arg;
	uint32_t raw = (uint32_t)args->cmd;
	unsigned long native;
	bool ours;
	int error;

	/*
	 * The descriptor is resolved, checked and released here, and the kernel resolves it again
	 * by number for the ioctl itself (kern_ioctl below).  Between the two, another thread of
	 * the same process can close that descriptor and have the number reused: the translated
	 * request then reaches the device the new descriptor belongs to instead of this one.
	 * The request is therefore not bound to the file that was checked: it reaches the device
	 * the reused descriptor belongs to, with that device's per-file state, so the state that
	 * receives it may belong to another device.
	 * The window is the length of that path and no longer, and nothing else is touched (the
	 * file is not used after fdrop).  The device that receives the request gets the translated
	 * native request, not a number its caller chose for it: a device that does not know it
	 * answers ENOTTY, one that does is acted on.  This is a known limitation, carried over
	 * unchanged from the handler this module replaces; it is closed only by keeping the file
	 * across the call, which is not done here.
	 */
	/* is this fd one of our two nodes? Anything else is not ours: let the next handler try */
	error = fget(td, args->fd, &cap_ioctl_rights, &fp);
	if (error != 0)
		return (error);
	ours = false;
	if (fp->f_type == DTYPE_VNODE && fp->f_vnode != NULL && fp->f_vnode->v_type == VCHR) {
		cdev = fp->f_vnode->v_rdev;
		ours = uvm_cdev_is_ours(cdev);
	}
	fdrop(fp, td);
	if (!ours)
		return (ENOIOCTL);

	/* the full 32-bit request value is compared (01 section 2.1) */
	if (raw == UVM_INITIALIZE || raw == UVM_DEINITIALIZE || (raw >= UVM_LINUX_IOCTL_LOW && raw <= UVM_LINUX_IOCTL_HIGH))
		native = UVM_IOCTL_NATIVE(raw);
	else
		return (ENOSYS);
	/*
	 * IOC_VOID with a zero size: the kernel hands the driver the pointer
	 * to the argument word, so the parameter pointer travels unchanged.
	 */
	/*
	 * The Linuxulator takes Giant around every registered handler.  Nothing
	 * below needs it (the handlers use sx, mutex and sleep locks of ours;
	 * the task queues are not Giant-bound), and an ioctl can run for a
	 * long time, so run it off Giant: USB enumeration and the other Giant
	 * users must not wait behind a GPU mapping (#2295).
	 */
	DROP_GIANT();
	error = kern_ioctl(td, args->fd, native, (caddr_t)&arg);
	PICKUP_GIANT();
	return (error);
}

static struct linux_ioctl_handler uvm_linux_handler = {
	.func = uvm_linux_ioctl,
	.low = UVM_LINUX_IOCTL_LOW,
	.high = UVM_LINUX_IOCTL_HIGH,
};

static int
uvm_linux_modevent(module_t mod __unused, int what, void *arg __unused)
{
	switch (what) {
	case MOD_LOAD:
		return (linux_ioctl_register_handler(&uvm_linux_handler));
	case MOD_UNLOAD:
		linux_ioctl_unregister_handler(&uvm_linux_handler);
		return (0);
	default:
		return (EOPNOTSUPP);
	}
}

static moduledata_t uvm_linux_mod = { "nvidia_uvm_linux", uvm_linux_modevent, NULL };
DECLARE_MODULE(nvidia_uvm_linux, uvm_linux_mod, SI_SUB_DRIVERS, SI_ORDER_ANY);
MODULE_VERSION(nvidia_uvm_linux, 1);
MODULE_DEPEND(nvidia_uvm_linux, nvidia_uvm, 1, 1, 1);
/*
 * The dependency names the interface of the Linuxulator, not the name of the module file: the loader
 * resolves a dependency against the MODULE_VERSION of the module it names, and that name is per
 * architecture (arm64: linux64elf, amd64: linux64; the 32-bit Linuxulator is linux, which this branch
 * does not build for).  A 64-bit Linux process needs the 64-bit Linuxulator, so amd64 names linux64 and
 * not linux, which is the 32-bit one.  Any other architecture was refused at the top of this file.
 */
#if defined(__aarch64__)
MODULE_DEPEND(nvidia_uvm_linux, linux64elf, 1, 1, 1);
#elif defined(__amd64__)
MODULE_DEPEND(nvidia_uvm_linux, linux64, 1, 1, 1);
#else
#error "nvidia-uvm-linux.ko supports only arm64 (linux64elf) and amd64 (linux64)"
#endif
MODULE_DEPEND(nvidia_uvm_linux, linux_common, 1, 1, 1);
