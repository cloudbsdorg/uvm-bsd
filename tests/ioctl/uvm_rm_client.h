/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_rm_client.h - the RM root client, the handle the RM allocates on /dev/nvidiactl (the file that owns it,
 * Track #2373).  One copy of the NVOS21 parameters, for the three programs that need it: uvm_owner_probe,
 * uvm_owner_race and uvm_ioctl_test.
 */
#ifndef UVM_RM_CLIENT_H
#define UVM_RM_CLIENT_H

#include <sys/types.h>
#include <sys/ioctl.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>

#include "nvidia/ioctl/nvidia_uvm_ioctl.h"	/* NvU32 */

/* the ioctl of nvidia.ko that allocates an RM client (the NVOS21_PARAMETERS of nvos.h, MIT) */
#define	UVM_RM_IOCTL_MAGIC	'F'
#define	UVM_RM_ESC_ALLOC	0x2B

/* the classes the programs ask for: NV01_ROOT_CLIENT of nvos.h, and the root class the probe asks for */
#define	UVM_RM_CLASS_ROOT_CLIENT	0x41
#define	UVM_RM_CLASS_ROOT		0x00

typedef struct {
	NvU32	hRoot;
	NvU32	hObjectParent;
	NvU32	hObjectNew;
	NvU32	hClass;
	NvU64	pAllocParms __attribute__((aligned(8)));
	NvU32	paramsSize;
	NvU32	status;
} uvm_rm_nvos21;

/*
 * uvm_rm_alloc_client <ctl fd> <class> <client out>: allocates an RM client on that nvidiactl file.  Returns 0
 * when the RM answered (the handle is stored), or -1 with the RM status in <status out> (NULL when the caller does not
 * want it), and with errno set when the ioctl itself failed and 0 when the RM refused.
 */
static inline int
uvm_rm_alloc_client(int fd, NvU32 class_id, NvU32 *client_out, NvU32 *status_out)
{
	uvm_rm_nvos21 a;

	memset(&a, 0, sizeof(a));
	a.hClass = class_id;
	if (ioctl(fd, _IOWR(UVM_RM_IOCTL_MAGIC, UVM_RM_ESC_ALLOC, uvm_rm_nvos21), &a) != 0) {
		if (status_out != NULL)
			*status_out = a.status;
		return (-1);
	}
	if (a.status != 0) {
		/* the ioctl worked and the RM refused: there is no errno to report, and none is left over from before */
		errno = 0;
		if (status_out != NULL)
			*status_out = a.status;
		return (-1);
	}
	if (status_out != NULL)
		*status_out = 0;
	*client_out = a.hObjectNew;
	return (0);
}

#endif
