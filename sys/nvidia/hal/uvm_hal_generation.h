/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * uvm_hal_generation.h - the per-generation description the HAL is parameterised by (uvm-spec r1,
 * 12-hal-per-generation.md section 1) and the registry the generations register in.
 *
 * This is the framework: it names no generation.  Each generation lives in its own directory,
 * sys/nvidia/chips/<generation>/, and registers one struct uvm_hal_generation through
 * UVM_HAL_GENERATION_REGISTER, a linker set.  A new generation adds its directory and one word to the CHIPS
 * line of sys/Makefile; nothing in this file or in the lookups changes.
 */

#ifndef _UVM_HAL_GENERATION_H_
#define	_UVM_HAL_GENERATION_H_

#include <sys/types.h>
#include <sys/linker_set.h>
#ifdef _KERNEL
#include <sys/_null.h>
#else
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#endif

typedef enum {
	UVM_MMU_ENGINE_UNKNOWN = 0,
	UVM_MMU_ENGINE_GRAPHICS,
	UVM_MMU_ENGINE_CE,
	UVM_MMU_ENGINE_HOST,
	UVM_MMU_ENGINE_BAR1,
	UVM_MMU_ENGINE_BAR2
} uvm_mmu_engine_type_t;

/* the MMU format of a generation (uvm-spec r1, 05-page-tables.md); the numbers are the format versions */
enum uvm_mmu_version {
	UVM_MMU_VERSION_2 = 2,	/* 49-bit VA, four directory levels and a PTE level */
	UVM_MMU_VERSION_3 = 3	/* 57-bit VA, five directory levels */
};

/* the highest virtual address a channel of the generation can use, plus one */
#define	UVM_CHANNEL_VA_LIMIT_40BIT	(1ull << 40)
#define	UVM_CHANNEL_VA_LIMIT_57BIT	(1ull << 57)

/* the size of the internal address space RM is asked to create */
#define	UVM_RM_VA_SIZE_128TB		(1ull << 47)
#define	UVM_RM_VA_SIZE_64PB		(1ull << 56)

/* the width of the engine id field of a targeted fault cancel */
enum uvm_cancel_engine_id_bits {
	UVM_CANCEL_ENGINE_ID_7BIT = 7,
	UVM_CANCEL_ENGINE_ID_9BIT = 9
};

/* an inclusive range of MMU engine ids */
struct uvm_hal_id_range {
	uint32_t	first, last;
};

/* the MMU engine id layout of a generation */
struct uvm_hal_engine_ids {
	struct uvm_hal_id_range	ce;
	struct uvm_hal_id_range	host;
	uint32_t		graphics_base;	/* graphics engines are the ids from here up */
	uint32_t		bar1, bar2;
};

struct uvm_hal_generation {
	const char		*name;
	uint32_t		arch;			/* RM architecture id */
	uint32_t		host_class;
	uint32_t		host_class_alt;		/* a second class RM may report, or 0 */
	uint32_t		ce_class;
	uint32_t		ce_class_alt;
	enum uvm_mmu_version	mmu_version;
	uint64_t		max_channel_va;
	uint64_t		rm_va_size;
	enum uvm_cancel_engine_id_bits cancel_engine_id_bits;
	bool			needs_pb_segment_base;
	bool			supported;		/* this implementation has its HAL */
	struct uvm_hal_engine_ids engines;
};

/* the registry: a linker set of pointers to the registered generations */
SET_DECLARE(uvm_hal_generations, const struct uvm_hal_generation);

/* register a generation: UVM_HAL_GENERATION_REGISTER(uvm_<generation>_generation); at file scope of its generation file */
#define	UVM_HAL_GENERATION_REGISTER(gen)	DATA_SET(uvm_hal_generations, gen)

/* visit every registered generation: UVM_HAL_GENERATION_FOREACH(g) with `const struct uvm_hal_generation **g` */
#define	UVM_HAL_GENERATION_FOREACH(g)		SET_FOREACH(g, uvm_hal_generations)

static inline const struct uvm_hal_generation *
uvm_hal_generation_by_arch(uint32_t arch)
{
	const struct uvm_hal_generation **g;

	UVM_HAL_GENERATION_FOREACH(g)
		if ((*g)->arch == arch)
			return (*g);
	return (NULL);
}

/* does this implementation drive the (arch, host class, CE class) RM reported? */
static inline int
uvm_hal_classes_supported(uint32_t arch, uint32_t host_class, uint32_t ce_class)
{
	const struct uvm_hal_generation *g = uvm_hal_generation_by_arch(arch);

	if (g == NULL || !g->supported)
		return (0);
	if (host_class != g->host_class && (g->host_class_alt == 0 || host_class != g->host_class_alt))
		return (0);
	if (ce_class != g->ce_class && (g->ce_class_alt == 0 || ce_class != g->ce_class_alt))
		return (0);
	return (1);
}

static inline uvm_mmu_engine_type_t
uvm_hal_engine_type(const struct uvm_hal_generation *g, uint32_t id)
{
	if (g == NULL)
		return (UVM_MMU_ENGINE_UNKNOWN);
	if (id >= g->engines.ce.first && id <= g->engines.ce.last)
		return (UVM_MMU_ENGINE_CE);
	if (id >= g->engines.host.first && id <= g->engines.host.last)
		return (UVM_MMU_ENGINE_HOST);
	if (id == g->engines.bar1)
		return (UVM_MMU_ENGINE_BAR1);
	if (id == g->engines.bar2)
		return (UVM_MMU_ENGINE_BAR2);
	if (id >= g->engines.graphics_base)
		return (UVM_MMU_ENGINE_GRAPHICS);
	return (UVM_MMU_ENGINE_UNKNOWN);
}

#endif /* _UVM_HAL_GENERATION_H_ */
