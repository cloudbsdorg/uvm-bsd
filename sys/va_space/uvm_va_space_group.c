/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_va_space_group.c - range groups (01 section 5.8): bookkeeping only, no managed intervals yet
 */

#include "va_space/uvm_va_space_priv.h"

NV_STATUS
uvm_vas_create_range_group(struct uvm_va_space *vas, uint64_t *id)
{
	struct uvm_core_group *g;

	g = malloc(sizeof(*g), M_NVIDIA_UVM, M_WAITOK | M_ZERO);
	g->migratable = true;
	sx_xlock(&vas->lock);
	uvm_core_group_create(&vas->groups, g);
	sx_xunlock(&vas->lock);
	*id = g->id;
	return (NV_OK);
}

NV_STATUS
uvm_vas_destroy_range_group(struct uvm_va_space *vas, uint64_t id)
{
	struct uvm_core_group *g = NULL;
	int error;

	sx_xlock(&vas->lock);
	error = uvm_core_group_lookup(&vas->groups, id, &g);
	if (error == 0)
		error = uvm_core_group_remove(&vas->groups, g);
	sx_xunlock(&vas->lock);
	if (error != 0)
		return (NV_ERR_OBJECT_NOT_FOUND);
	free(g, M_NVIDIA_UVM);
	return (NV_OK);
}

NV_STATUS
uvm_vas_range_group_lookup(struct uvm_va_space *vas, uint64_t id)
{
	int error;

	sx_slock(&vas->lock);
	error = uvm_core_group_lookup(&vas->groups, id, NULL);
	sx_sunlock(&vas->lock);
	return (error == 0 ? NV_OK : NV_ERR_OBJECT_NOT_FOUND);
}
