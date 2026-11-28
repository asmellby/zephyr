/*
 * Copyright (c) 2026 Silicon Laboratories Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Tests of malloc() from user threads.
 */

#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include <zephyr/ztest_error_hook.h>
#include <zephyr/app_memory/app_memdomain.h>
#include <zephyr/sys/libc-hooks.h>

#include <sl_memory_manager.h>
#include <sl_memory_manager_zephyr.h>

#if defined(CONFIG_COMMON_LIBC_MALLOC_TLS)
#include <zephyr/sys/sync_heap.h>
#endif

#include "common.h"

extern uintptr_t user_heap_start;
extern uintptr_t user_heap_end;

#define CHILD_STACK_SIZE (1024 + CONFIG_TEST_EXTRA_STACK_SIZE)
#define CHILD_PRIORITY   7

static K_THREAD_STACK_DEFINE(child_stack, CHILD_STACK_SIZE);
static struct k_thread child;
static struct k_mem_domain child_domain;

static ZTEST_BMEM void *child_ptr;
static ZTEST_BMEM volatile bool child_survived;
static volatile unsigned int fault_reason = UINT32_MAX;

void ztest_post_fatal_error_hook(unsigned int reason, const struct arch_esf *esf)
{
	ARG_UNUSED(esf);
	fault_reason = reason;
}

static void run_child(k_thread_entry_t entry, struct k_mem_partition *extra)
{
	extern struct k_mem_partition ztest_mem_partition;
	struct k_mem_partition *parts[3] = {&ztest_mem_partition};
	uint8_t count = 1;

#if defined(Z_LIBC_PARTITION_EXISTS)
	parts[count++] = &z_libc_partition;
#endif
	if (extra != NULL) {
		parts[count++] = extra;
	}

	child_survived = false;
	fault_reason = UINT32_MAX;
	k_thread_create(&child, child_stack, K_THREAD_STACK_SIZEOF(child_stack), entry, NULL,
			NULL, NULL, CHILD_PRIORITY, K_USER, K_FOREVER);
	zassert_ok(k_mem_domain_init(&child_domain, count, parts));
	zassert_ok(k_mem_domain_add_thread(&child_domain, &child));
#if defined(CONFIG_COMMON_LIBC_MALLOC_TLS)
	extern struct sys_sync_heap tls_heap;

	zassert_ok(k_thread_malloc_heap_assign(&child, &tls_heap));
#endif
	k_thread_start(&child);
	zassert_ok(k_thread_join(&child, K_FOREVER));
}

#if defined(CONFIG_SILABS_SISDK_MEMORY_MANAGER_LIBC)

ZTEST_USER(silabs_memory_manager, test_user_malloc)
{
	char *p = malloc(64);

	zassert_not_null(p);
	zassert_true(((uintptr_t)p >= user_heap_start) && ((uintptr_t)p < user_heap_end));
	memset(p, 0xa5, 64);
	p = realloc(p, 128);
	zassert_not_null(p);
	zassert_equal((uint8_t)p[63], 0xa5);
	free(p);

	p = calloc(8, 8);
	zassert_not_null(p);
	zassert_equal(p[7], 0);
	free(p);
}

static void child_free_bad(void *p1, void *p2, void *p3)
{
	void *volatile bad = (void *)SRAM_BASE_ADDR;

	ztest_set_fault_valid(true);
	free(bad);
	child_survived = true;
}

static void child_realloc_bad(void *p1, void *p2, void *p3)
{
	void *volatile bad = (void *)0x10;

	ztest_set_fault_valid(true);
	child_ptr = realloc(bad, 16);
	child_survived = true;
}

static void child_free_inside_heap(void *p1, void *p2, void *p3)
{
	child_ptr = malloc(32);
	free(child_ptr);
	child_survived = true;
}

ZTEST(silabs_memory_manager, test_user_bad_pointer)
{
	run_child(child_free_bad, &sl_memory_heap_partition);
	zassert_false(child_survived, "free() of a pointer outside the heap returned");
	zassert_equal(fault_reason, K_ERR_KERNEL_OOPS, "reason %u", fault_reason);

	run_child(child_realloc_bad, &sl_memory_heap_partition);
	zassert_false(child_survived, "realloc() of a pointer outside the heap returned");
	zassert_equal(fault_reason, K_ERR_KERNEL_OOPS, "reason %u", fault_reason);

	run_child(child_free_inside_heap, &sl_memory_heap_partition);
	zassert_true(child_survived, "a valid free() faulted");
}

static void child_no_partition(void *p1, void *p2, void *p3)
{
	child_ptr = malloc(32);
	if (child_ptr == NULL) {
		return;
	}
	ztest_set_fault_valid(true);
	*(volatile uint32_t *)child_ptr = 0x12345678;
	child_survived = true;
}

ZTEST(silabs_memory_manager, test_user_without_partition)
{
	child_ptr = NULL;
	run_child(child_no_partition, NULL);
	zassert_not_null(child_ptr, "malloc() failed in a thread without the heap partition");
	zassert_true(in_heap(child_ptr));
	zassert_false(child_survived, "write to the heap without the partition did not fault");
	zassert_equal(fault_reason, K_ERR_CPU_EXCEPTION, "reason %u", fault_reason);
	free(child_ptr);
}

#endif /* CONFIG_SILABS_SISDK_MEMORY_MANAGER_LIBC */

#if defined(CONFIG_COMMON_LIBC_MALLOC_TLS)
#define TLS_HEAP_SIZE  4096
#define TLS_HEAP_ALIGN CONFIG_ARM_MPU_REGION_MIN_ALIGN_AND_SIZE

ZTEST_BMEM struct sys_sync_heap tls_heap;
static struct k_mem_partition tls_heap_partition;

static void child_tls(void *p1, void *p2, void *p3)
{
	child_ptr = malloc(100);
	if (child_ptr != NULL) {
		memset(child_ptr, 0x5a, 100);
		free(child_ptr);
		child_survived = true;
	}
}

ZTEST(silabs_memory_manager, test_tls_heap_from_memory_manager)
{
	void *mem = NULL;

	zassert_ok(sl_memory_alloc_advanced(TLS_HEAP_SIZE, TLS_HEAP_ALIGN, BLOCK_TYPE_LONG_TERM,
					    &mem));
	zassert_true(in_heap(mem));
	zassert_ok(sys_sync_heap_init(&tls_heap, mem, TLS_HEAP_SIZE));
	tls_heap_partition.start = (uintptr_t)mem;
	tls_heap_partition.size = TLS_HEAP_SIZE;
	tls_heap_partition.attr = K_MEM_PARTITION_P_RW_U_RW;

	child_ptr = NULL;
	run_child(child_tls, &tls_heap_partition);
	zassert_true(child_survived);
	zassert_true(((uintptr_t)child_ptr >= (uintptr_t)mem) &&
			     ((uintptr_t)child_ptr < (uintptr_t)mem + TLS_HEAP_SIZE),
		     "malloc did not use the per-thread heap");
	zassert_ok(sl_memory_free(mem));
}
#endif /* CONFIG_COMMON_LIBC_MALLOC_TLS */
