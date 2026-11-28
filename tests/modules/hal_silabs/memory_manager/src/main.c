/*
 * Copyright (c) 2026 Silicon Laboratories Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/irq_offload.h>
#include <zephyr/ztest.h>
#include <zephyr/app_memory/app_memdomain.h>
#include <zephyr/sys/libc-hooks.h>

#include <em_device.h>
#include <sl_memory_manager.h>
#include <sl_memory_manager_zephyr.h>

#if defined(CONFIG_COMMON_LIBC_MALLOC_TLS)
#include <zephyr/sys/sync_heap.h>
#endif

#define BANK_SIZE  DT_PROP_BY_IDX(DT_NODELABEL(sram0), sram_banks, 1)
#define SRAM_BASE_ADDR DT_REG_ADDR(DT_NODELABEL(sram0))
#define SRAM_END   (SRAM_BASE_ADDR + DT_REG_SIZE(DT_NODELABEL(sram0)))

static bool in_heap(const void *ptr)
{
	sl_memory_region_t heap = sl_memory_get_heap_region();

	return ((uintptr_t)ptr >= (uintptr_t)heap.addr) &&
	       ((uintptr_t)ptr < ((uintptr_t)heap.addr + heap.size));
}

ZTEST(silabs_memory_manager, test_short_term_above_long_term)
{
	void *lt = NULL;
	void *st = NULL;

	zassert_ok(sl_memory_alloc(64, BLOCK_TYPE_LONG_TERM, &lt));
	zassert_ok(sl_memory_alloc(64, BLOCK_TYPE_SHORT_TERM, &st));
	zassert_true(in_heap(lt) && in_heap(st));
	zassert_true((uintptr_t)st > (uintptr_t)lt, "short-term %p not above long-term %p", st,
		     lt);

	zassert_ok(sl_memory_free(st));
	zassert_ok(sl_memory_free(lt));
}

ZTEST(silabs_memory_manager, test_alignment)
{
	for (size_t align = 8; align <= 512; align <<= 1) {
		void *lt = NULL;
		void *st = NULL;

		zassert_ok(sl_memory_alloc_advanced(40, align, BLOCK_TYPE_LONG_TERM, &lt));
		zassert_ok(sl_memory_alloc_advanced(40, align, BLOCK_TYPE_SHORT_TERM, &st));
		zassert_equal((uintptr_t)lt % align, 0, "long-term %p, align %zu", lt, align);
		zassert_equal((uintptr_t)st % align, 0, "short-term %p, align %zu", st, align);
		zassert_ok(sl_memory_free(st));
		zassert_ok(sl_memory_free(lt));
	}
}

ZTEST(silabs_memory_manager, test_reservation)
{
	sl_memory_reservation_t handle = {0};
	void *block = NULL;
	void *lt = NULL;

	zassert_ok(sl_memory_alloc(64, BLOCK_TYPE_LONG_TERM, &lt));
	zassert_ok(sl_memory_reserve_block(1024, 64, &handle, &block));
	zassert_true(in_heap(block));
	zassert_equal((uintptr_t)block % 64, 0);
	zassert_true((uintptr_t)block > (uintptr_t)lt);
	zassert_ok(sl_memory_reservation_add_retention(&handle));
	zassert_ok(sl_memory_reservation_remove_retention(&handle));
	zassert_ok(sl_memory_release_block(&handle));
	zassert_ok(sl_memory_free(lt));
}

ZTEST(silabs_memory_manager, test_pool_handle)
{
	sl_memory_pool_t *pool = NULL;
	void *blocks[4];

	zassert_ok(sl_memory_pool_handle_alloc(&pool));
	zassert_ok(sl_memory_create_pool(48, ARRAY_SIZE(blocks), pool));
	for (size_t i = 0; i < ARRAY_SIZE(blocks); i++) {
		zassert_ok(sl_memory_pool_alloc(pool, &blocks[i]));
		zassert_true(in_heap(blocks[i]));
	}
	zassert_not_ok(sl_memory_pool_alloc(pool, &(void *){NULL}));
	for (size_t i = 0; i < ARRAY_SIZE(blocks); i++) {
		zassert_ok(sl_memory_pool_free(pool, blocks[i]));
	}
	zassert_ok(sl_memory_delete_pool(pool));
	zassert_ok(sl_memory_pool_handle_free(pool));
}

static void isr_alloc(const void *arg)
{
	void **out = (void **)arg;

	(void)sl_memory_alloc(32, BLOCK_TYPE_SHORT_TERM, &out[0]);
#if defined(CONFIG_COMMON_LIBC_MALLOC_SISDK)
	out[1] = malloc(32);
#endif
}

ZTEST(silabs_memory_manager, test_isr)
{
	void *out[2] = {NULL, NULL};

	irq_offload(isr_alloc, out);
	zassert_true(in_heap(out[0]));
	zassert_ok(sl_memory_free(out[0]));
#if defined(CONFIG_COMMON_LIBC_MALLOC_SISDK)
	zassert_true(in_heap(out[1]));
	free(out[1]);
#endif
}

#if defined(CONFIG_COMMON_LIBC_MALLOC_SISDK)
ZTEST(silabs_memory_manager, test_malloc_same_heap)
{
	size_t used = sl_memory_get_used_heap_size();
	void *p = malloc(100);
	void *q = sl_malloc(100);

	zassert_true(in_heap(p) && in_heap(q));
	zassert_true(sl_memory_get_used_heap_size() >= used + 200);
	free(p);
	sl_free(q);
	zassert_equal(sl_memory_get_used_heap_size(), used);
}
#endif

#if defined(CONFIG_SILABS_SISDK_MEMORY_MANAGER_RETENTION)
static bool bank_retained(uintptr_t bank_start)
{
	uint32_t bit = (bank_start - SRAM_BASE_ADDR) / BANK_SIZE - 1;

	return (SYSCFG->DMEM0RETNCTRL & BIT(bit)) == 0;
}

ZTEST(silabs_memory_manager, test_retention)
{
	uintptr_t top = SRAM_END - BANK_SIZE;
	sl_memory_reservation_t handle = {0};
	void *block = NULL;

	zassert_equal((uintptr_t)sl_memory_get_heap_region().addr +
			      sl_memory_get_heap_region().size, SRAM_END,
		      "heap must end at the end of SRAM");
	zassert_false(bank_retained(top), "empty top bank retained");

	/* A short-term block in the top bank keeps the bank retained. */
	zassert_ok(sl_memory_alloc(1000, BLOCK_TYPE_SHORT_TERM, &block));
	zassert_true((uintptr_t)block >= top);
	zassert_true(bank_retained(top));
	zassert_ok(sl_memory_free(block));
	zassert_false(bank_retained(top));

	/* A reservation is retained only after sl_memory_reservation_add_retention(). */
	zassert_ok(sl_memory_reserve_block(1024, 8, &handle, &block));
	zassert_true((uintptr_t)block >= top);
	zassert_false(bank_retained(top));
	zassert_ok(sl_memory_reservation_add_retention(&handle));
	zassert_true(bank_retained(top));
	zassert_ok(sl_memory_reservation_remove_retention(&handle));
	zassert_false(bank_retained(top));
	zassert_ok(sl_memory_release_block(&handle));

	/* A long-term block that covers whole banks keeps each of them retained. */
	sl_memory_region_t heap = sl_memory_get_heap_region();
	uintptr_t first = ROUND_UP((uintptr_t)heap.addr + 1, BANK_SIZE);

	zassert_false(bank_retained(first));
	zassert_false(bank_retained(first + BANK_SIZE));
	zassert_ok(sl_memory_alloc(first + 2 * BANK_SIZE - (uintptr_t)heap.addr,
				   BLOCK_TYPE_LONG_TERM, &block));
	zassert_true(bank_retained(first));
	zassert_true(bank_retained(first + BANK_SIZE));
	zassert_ok(sl_memory_free(block));
	zassert_false(bank_retained(first));
	zassert_false(bank_retained(first + BANK_SIZE));
}
#endif

#if defined(CONFIG_USERSPACE) && defined(CONFIG_COMMON_LIBC_MALLOC_SISDK)
ZTEST_USER(silabs_memory_manager, test_user_malloc)
{
	char *p = malloc(64);

	zassert_not_null(p);
	memset(p, 0xa5, 64);
	p = realloc(p, 128);
	zassert_not_null(p);
	zassert_equal((uint8_t)p[63], 0xa5);
	free(p);
}
#endif

#if defined(CONFIG_USERSPACE) && defined(CONFIG_COMMON_LIBC_MALLOC_TLS)
#define TLS_HEAP_SIZE 4096
#define TLS_HEAP_ALIGN CONFIG_ARM_MPU_REGION_MIN_ALIGN_AND_SIZE

static ZTEST_BMEM struct sys_sync_heap tls_heap;
static ZTEST_BMEM void *tls_ptr;
static struct k_mem_partition tls_heap_partition;
static struct k_mem_domain tls_domain;
static K_THREAD_STACK_DEFINE(tls_stack, 1024);
static struct k_thread tls_thread;

static void tls_entry(void *p1, void *p2, void *p3)
{
	tls_ptr = malloc(100);
	if (tls_ptr != NULL) {
		memset(tls_ptr, 0x5a, 100);
		free(tls_ptr);
	}
}

ZTEST(silabs_memory_manager, test_tls_heap_from_memory_manager)
{
	extern struct k_mem_partition ztest_mem_partition;
	struct k_mem_partition *parts[] = {
		&ztest_mem_partition,
		&tls_heap_partition,
#if defined(Z_LIBC_PARTITION_EXISTS)
		&z_libc_partition,
#endif
	};
	void *mem = NULL;

	zassert_ok(sl_memory_alloc_advanced(TLS_HEAP_SIZE, TLS_HEAP_ALIGN, BLOCK_TYPE_LONG_TERM,
					    &mem));
	zassert_true(in_heap(mem));
	zassert_ok(sys_sync_heap_init(&tls_heap, mem, TLS_HEAP_SIZE));

	tls_heap_partition.start = (uintptr_t)mem;
	tls_heap_partition.size = TLS_HEAP_SIZE;
	tls_heap_partition.attr = K_MEM_PARTITION_P_RW_U_RW;
	zassert_ok(k_mem_domain_init(&tls_domain, ARRAY_SIZE(parts), parts));

	k_thread_create(&tls_thread, tls_stack, K_THREAD_STACK_SIZEOF(tls_stack), tls_entry, NULL,
			NULL, NULL, 7, K_USER, K_FOREVER);
	zassert_ok(k_mem_domain_add_thread(&tls_domain, &tls_thread));
	zassert_ok(k_thread_malloc_heap_assign(&tls_thread, &tls_heap));
	k_thread_start(&tls_thread);
	zassert_ok(k_thread_join(&tls_thread, K_FOREVER));

	zassert_true(((uintptr_t)tls_ptr >= (uintptr_t)mem) &&
		     ((uintptr_t)tls_ptr < (uintptr_t)mem + TLS_HEAP_SIZE),
		     "malloc did not use the per-thread heap");
	zassert_ok(sl_memory_free(mem));
}
#endif

static void *suite_setup(void)
{
#if defined(CONFIG_USERSPACE) && defined(CONFIG_COMMON_LIBC_MALLOC_SISDK)
	zassert_ok(k_mem_domain_add_partition(&k_mem_domain_default, &sl_memory_heap_partition));
#endif
	return NULL;
}

ZTEST_SUITE(silabs_memory_manager, NULL, suite_setup, NULL, NULL, NULL);
