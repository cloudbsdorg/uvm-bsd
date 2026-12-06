/*
 * Copyright (c) 2026 REVYTECH, Inc.
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * hal_fixture_test.c - a made-up GPU generation registers through the real mechanism (the generation linker
 * set of sys/nvidia/hal/uvm_hal_generation.h) from this test alone and is found, judged and mapped like a real
 * one, independently of the real generation rows linked beside it (the test names none of them: it takes
 * whichever other row the registry holds).  Nothing under sys/nvidia/chips changes for
 * it: a generation is a registration, and the framework has no list of them.
 *
 * Every number below is invented; no hardware has this architecture id or these classes.
 */

#include <stdio.h>

#include "nvidia/hal/uvm_hal_methods.h"

static int fails;

#define	CHECK(cond, ...) do {						\
	if (!(cond)) {							\
		fails++;						\
		printf("FAIL %s:%d: ", __FILE__, __LINE__);		\
		printf(__VA_ARGS__);					\
		printf("\n");						\
	}								\
} while (0)

/* the invented generation: architecture id, classes and engine id layout */
enum {
	FIXTURE_ARCH = 0x7FF0,
	FIXTURE_HOST_CLASS = 0x7F6F,
	FIXTURE_HOST_CLASS_ALT = 0x7E6F,
	FIXTURE_CE_CLASS = 0x7FB5,
	FIXTURE_CE_ID_FIRST = 10,
	FIXTURE_CE_ID_LAST = 19,
	FIXTURE_HOST_ID_FIRST = 20,
	FIXTURE_HOST_ID_LAST = 29,
	FIXTURE_GRAPHICS_ID_BASE = 500,
	FIXTURE_BAR1_ID = 400,
	FIXTURE_BAR2_ID = 450,
	FIXTURE_UNREGISTERED_ARCH = 0x7FF1
};

static const struct uvm_hal_generation uvm_fixture_generation = {
	.name = "Fixture generation",
	.arch = FIXTURE_ARCH,
	.host_class = FIXTURE_HOST_CLASS,
	.host_class_alt = FIXTURE_HOST_CLASS_ALT,
	.ce_class = FIXTURE_CE_CLASS,
	.mmu_version = UVM_MMU_VERSION_2,
	.max_channel_va = UVM_CHANNEL_VA_LIMIT_40BIT,
	.rm_va_size = UVM_RM_VA_SIZE_128TB,
	.cancel_engine_id_bits = UVM_CANCEL_ENGINE_ID_7BIT,
	.supported = true,
	.engines = {
		.ce = { FIXTURE_CE_ID_FIRST, FIXTURE_CE_ID_LAST },
		.host = { FIXTURE_HOST_ID_FIRST, FIXTURE_HOST_ID_LAST },
		.graphics_base = FIXTURE_GRAPHICS_ID_BASE,
		.bar1 = FIXTURE_BAR1_ID,
		.bar2 = FIXTURE_BAR2_ID,
	},
};

UVM_HAL_GENERATION_REGISTER(uvm_fixture_generation);

/* any registered generation other than the fixture, or NULL */
static const struct uvm_hal_generation *
other_row(void)
{
	const struct uvm_hal_generation **g;

	UVM_HAL_GENERATION_FOREACH(g)
		if (*g != &uvm_fixture_generation)
			return (*g);
	return (NULL);
}

static void
check_found_and_judged(const struct uvm_hal_generation *g)
{
	const struct uvm_hal_generation *other = other_row();

	CHECK(g == &uvm_fixture_generation, "the fixture is found by its architecture id");
	CHECK(g != NULL && g->supported && g->mmu_version == UVM_MMU_VERSION_2 &&
	    g->max_channel_va == UVM_CHANNEL_VA_LIMIT_40BIT, "the fields come back as registered");
	CHECK(uvm_hal_generation_by_arch(FIXTURE_UNREGISTERED_ARCH) == NULL, "a neighbouring id is not registered");
	CHECK(uvm_hal_classes_supported(FIXTURE_ARCH, FIXTURE_HOST_CLASS, FIXTURE_CE_CLASS), "the fixture class pair");
	CHECK(uvm_hal_classes_supported(FIXTURE_ARCH, FIXTURE_HOST_CLASS_ALT, FIXTURE_CE_CLASS),
	    "the alternate host class RM may report");
	CHECK(!uvm_hal_classes_supported(FIXTURE_ARCH, FIXTURE_HOST_CLASS, FIXTURE_CE_CLASS + 1),
	    "a copy class the fixture does not name");
	CHECK(other != NULL, "a real generation is registered beside the fixture");
	CHECK(other != NULL && !uvm_hal_classes_supported(FIXTURE_ARCH, other->host_class, FIXTURE_CE_CLASS),
	    "another generation's host class is not the fixture's");
}

static void
check_engine_map(const struct uvm_hal_generation *g)
{
	CHECK(uvm_hal_engine_type(g, FIXTURE_CE_ID_FIRST) == UVM_MMU_ENGINE_CE &&
	    uvm_hal_engine_type(g, FIXTURE_CE_ID_LAST) == UVM_MMU_ENGINE_CE, "copy engine ids");
	CHECK(uvm_hal_engine_type(g, FIXTURE_HOST_ID_FIRST) == UVM_MMU_ENGINE_HOST &&
	    uvm_hal_engine_type(g, FIXTURE_HOST_ID_LAST) == UVM_MMU_ENGINE_HOST, "host ids");
	CHECK(uvm_hal_engine_type(g, FIXTURE_BAR1_ID) == UVM_MMU_ENGINE_BAR1 &&
	    uvm_hal_engine_type(g, FIXTURE_BAR2_ID) == UVM_MMU_ENGINE_BAR2, "BAR ids");
	CHECK(uvm_hal_engine_type(g, FIXTURE_GRAPHICS_ID_BASE) == UVM_MMU_ENGINE_GRAPHICS, "graphics from the base up");
	CHECK(uvm_hal_engine_type(g, FIXTURE_CE_ID_FIRST - 1) == UVM_MMU_ENGINE_UNKNOWN, "below every range");
}

/* the other rows keep answering for their own ids, and no architecture id is registered twice */
static void
check_other_rows_unaffected(void)
{
	const struct uvm_hal_generation **a, **b;
	const struct uvm_hal_generation *other = other_row();
	int dup = 0;

	CHECK(other != NULL && uvm_hal_generation_by_arch(other->arch) == other, "another row is found by its own id");
	CHECK(other != NULL && uvm_hal_engine_type(other, other->engines.ce.first) == UVM_MMU_ENGINE_CE,
	    "and maps its own engine ids");
	UVM_HAL_GENERATION_FOREACH(a)
		UVM_HAL_GENERATION_FOREACH(b)
			if (a != b && (*a)->arch == (*b)->arch)
				dup++;
	CHECK(dup == 0, "no architecture id is registered twice (%d)", dup);
}

int
main(void)
{
	const struct uvm_hal_generation *g = uvm_hal_generation_by_arch(FIXTURE_ARCH);

	check_found_and_judged(g);
	if (g != NULL)
		check_engine_map(g);
	check_other_rows_unaffected();
	if (fails == 0)
		printf("hal_fixture_test: PASS\n");
	return (fails != 0);
}
