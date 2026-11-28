/*
 * Copyright (c) 2026 Silicon Laboratories Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <sl_memory_manager.h>
#include <sl_memory_manager_zephyr.h>

#if defined(CONFIG_USERSPACE)
#include <zephyr/app_memory/app_memdomain.h>

/* Heap bounds for user threads, which cannot call the Memory Manager. */
ZTEST_BMEM uintptr_t user_heap_start;
ZTEST_BMEM uintptr_t user_heap_end;
#endif

static void *suite_setup(void)
{
#if defined(CONFIG_USERSPACE) && defined(CONFIG_SILABS_SISDK_MEMORY_MANAGER_FULL)
	sl_memory_region_t heap = sl_memory_get_heap_region();

	user_heap_start = (uintptr_t)heap.addr;
	user_heap_end = user_heap_start + heap.size;
#endif
#if defined(CONFIG_USERSPACE) && defined(CONFIG_SILABS_SISDK_MEMORY_MANAGER_LIBC)
	zassert_ok(k_mem_domain_add_partition(&k_mem_domain_default, &sl_memory_heap_partition));
#endif
	return NULL;
}

ZTEST_SUITE(silabs_memory_manager, NULL, suite_setup, NULL, NULL, NULL);
