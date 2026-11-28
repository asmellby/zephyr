/*
 * Copyright (c) 2026 Silicon Laboratories Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Tests of the SiSDK Memory Manager API on the Zephyr heap.
 */

#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/irq_offload.h>
#include <zephyr/ztest.h>

#include <sl_memory_manager.h>
#include <sli_memory_manager.h>

#include "common.h"

ZTEST(silabs_memory_manager, test_heap_region)
{
	extern char _end[];
	sl_memory_region_t heap = sl_memory_get_heap_region();
	sl_memory_region_t stack = sl_memory_get_stack_region();

	zassert_true((uintptr_t)heap.addr >= (uintptr_t)_end);
	zassert_true((uintptr_t)heap.addr - (uintptr_t)_end < 64, "heap starts far above _end");
	zassert_equal((uintptr_t)heap.addr % 8, 0);
	zassert_equal(sl_memory_get_total_heap_size(), heap.size);
#if CONFIG_SILABS_SISDK_MEMORY_MANAGER_HEAP_SIZE < 0
	zassert_equal((uintptr_t)heap.addr + heap.size, SRAM_END);
#else
	zassert_true(heap.size <= CONFIG_SILABS_SISDK_MEMORY_MANAGER_HEAP_SIZE);
	zassert_true(heap.size > CONFIG_SILABS_SISDK_MEMORY_MANAGER_HEAP_SIZE - 8);
#endif
	zassert_equal(stack.size, CONFIG_ISR_STACK_SIZE);
	zassert_true((uintptr_t)stack.addr + stack.size <= (uintptr_t)heap.addr);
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
	for (size_t align = 1; align <= 512; align <<= 1) {
		void *lt = NULL;
		void *st = NULL;

		zassert_ok(sl_memory_alloc_advanced(40, align, BLOCK_TYPE_LONG_TERM, &lt));
		zassert_ok(sl_memory_alloc_advanced(40, align, BLOCK_TYPE_SHORT_TERM, &st));
		zassert_equal((uintptr_t)lt % MAX(align, 8), 0, "long-term %p, align %zu", lt,
			      align);
		zassert_equal((uintptr_t)st % MAX(align, 8), 0, "short-term %p, align %zu", st,
			      align);
		zassert_ok(sl_memory_free(st));
		zassert_ok(sl_memory_free(lt));
	}
}

ZTEST(silabs_memory_manager, test_reservation)
{
	sl_memory_reservation_t handle = {0};
	sl_memory_reservation_t *dyn = NULL;
	void *block = NULL;
	void *again = NULL;
	void *lt = NULL;
	size_t size = 0;

	zassert_ok(sl_memory_alloc(64, BLOCK_TYPE_LONG_TERM, &lt));
	zassert_ok(sl_memory_reserve_block(1000, 64, &handle, &block));
	zassert_true(in_heap(block));
	zassert_equal((uintptr_t)block % 64, 0);
	zassert_true((uintptr_t)block > (uintptr_t)lt);
	zassert_ok(sl_memory_reservation_get_size(&handle, &size));
	/* 1000 rounded up to 64; a remainder too small to split stays in the block. */
	zassert_true((size >= 1024) && (size % 8 == 0), "size %zu", size);
	zassert_not_ok(sl_memory_reserve_block(64, 8, &handle, &again),
		       "a used handle was accepted");
	zassert_ok(sl_memory_reservation_add_retention(&handle));
	zassert_ok(sl_memory_reservation_remove_retention(&handle));
	zassert_ok(sl_memory_release_block(&handle));
	zassert_is_null(handle.block_address);

	/* The released space is reserved again at the same place. */
	zassert_ok(sl_memory_reserve_block(1000, 64, &handle, &again));
	zassert_equal_ptr(again, block);
	zassert_ok(sl_memory_release_block(&handle));

	/* A handle from the heap. */
	zassert_ok(sl_memory_reservation_handle_alloc(&dyn));
	zassert_ok(sl_memory_reserve_block(200, 8, dyn, &block));
	zassert_ok(sl_memory_release_block(dyn));
	zassert_ok(sl_memory_reservation_handle_free(dyn));

	zassert_ok(sl_memory_free(lt));
}

ZTEST(silabs_memory_manager, test_pool_handle_and_delete)
{
	sl_memory_pool_t *pool = NULL;
	void *blocks[4];
	size_t used = sl_memory_get_used_heap_size();

	zassert_ok(sl_memory_pool_handle_alloc(&pool));
	zassert_ok(sl_memory_create_pool(48, ARRAY_SIZE(blocks), pool));
	zassert_equal(sl_memory_pool_get_total_block_count(pool), ARRAY_SIZE(blocks));
	for (size_t i = 0; i < ARRAY_SIZE(blocks); i++) {
		zassert_ok(sl_memory_pool_alloc(pool, &blocks[i]));
		zassert_true(in_heap(blocks[i]));
	}
	zassert_equal(sl_memory_pool_get_free_block_count(pool), 0);
	zassert_equal(sl_memory_pool_get_used_block_count(pool), ARRAY_SIZE(blocks));
	zassert_not_ok(sl_memory_pool_alloc(pool, &(void *){NULL}));
	for (size_t i = 0; i < ARRAY_SIZE(blocks); i++) {
		zassert_ok(sl_memory_pool_free(pool, blocks[i]));
	}
	zassert_equal(sl_memory_pool_get_free_block_count(pool), ARRAY_SIZE(blocks));
	zassert_ok(sl_memory_delete_pool(pool));
	zassert_ok(sl_memory_pool_handle_free(pool));
	zassert_equal(sl_memory_get_used_heap_size(), used, "pool delete leaked heap memory");
}

static void isr_alloc(const void *arg)
{
	void **out = (void **)arg;

	(void)sl_memory_alloc(32, BLOCK_TYPE_SHORT_TERM, &out[0]);
	out[1] = sl_malloc(32);
}

ZTEST(silabs_memory_manager, test_isr)
{
	void *out[2] = {NULL, NULL};

	irq_offload(isr_alloc, out);
	zassert_true(in_heap(out[0]) && in_heap(out[1]));
	zassert_ok(sl_memory_free(out[0]));
	sl_free(out[1]);
}

ZTEST(silabs_memory_manager, test_statistics)
{
	sl_memory_heap_info_t before;
	sl_memory_heap_info_t after;
	void *lt = NULL;
	void *st = NULL;

	sl_memory_reset_heap_high_watermark();
	zassert_ok(sl_memory_get_heap_info(&before));
	zassert_equal(before.total_size, sl_memory_get_total_heap_size());
	zassert_equal(before.used_size, sl_memory_get_used_heap_size());
	zassert_equal(before.free_size, sl_memory_get_free_heap_size());
	TC_PRINT("used %zu, free %zu, total %zu, free blocks %zu, used blocks %zu\n",
		 before.used_size, before.free_size, before.total_size, before.free_block_count,
		 before.used_block_count);
	zassert_equal(before.used_size + before.free_size, before.total_size,
		      "used %zu + free %zu != total %zu", before.used_size, before.free_size,
		      before.total_size);

	zassert_ok(sl_memory_alloc(1000, BLOCK_TYPE_LONG_TERM, &lt));
	zassert_ok(sl_memory_alloc(2000, BLOCK_TYPE_SHORT_TERM, &st));
	zassert_ok(sl_memory_get_heap_info(&after));
	zassert_equal(after.used_block_count, before.used_block_count + 2);
	zassert_equal(after.used_size + after.free_size, after.total_size);
	zassert_true(after.used_size >= before.used_size + 3000);
	zassert_true(sl_memory_get_heap_high_watermark() >= after.used_size);

	zassert_ok(sl_memory_free(st));
	zassert_ok(sl_memory_free(lt));
	zassert_equal(sl_memory_get_used_heap_size(), before.used_size);
	zassert_true(sl_memory_get_heap_high_watermark() >= after.used_size,
		     "high watermark fell after free");
}

/*
 * A second heap in .bss. Wi-SUN creates one in the same way and links it
 * after the general-purpose heap, so that sl_free() and
 * sl_memory_release_block() find it.
 */
static uint8_t __aligned(8) local_heap_buf[4096];
static sl_memory_heap_t local_heap;

ZTEST(silabs_memory_manager, test_heap_variants)
{
	sl_memory_heap_info_t info;
	sl_memory_reservation_t handle = {0};
	uint8_t *p = NULL;
	uint8_t *q = NULL;
	void *r = NULL;

	if (local_heap.base_addr == NULL) {
		zassert_ok(sli_memory_create_heap(local_heap_buf, sizeof(local_heap_buf),
						  SL_MEMORY_HEAP_ALLOC_GENERAL_RAM, &local_heap));
		zassert_is_null(sli_general_purpose_heap.next_handle);
		sli_general_purpose_heap.next_handle = &local_heap;
	}

	zassert_ok(sl_memory_heap_alloc(&local_heap, 100, BLOCK_TYPE_LONG_TERM, (void **)&p));
	zassert_ok(sl_memory_heap_alloc_advanced(&local_heap, 100, 64, BLOCK_TYPE_SHORT_TERM,
						 (void **)&q));
	zassert_true(p >= local_heap_buf && p < local_heap_buf + sizeof(local_heap_buf));
	zassert_true(q > p && q < local_heap_buf + sizeof(local_heap_buf));
	zassert_equal((uintptr_t)q % 64, 0);
	zassert_ok(sl_memory_heap_free(&local_heap, q));

	memset(p, 0x77, 100);
	zassert_ok(sl_memory_heap_realloc(&local_heap, p, 300, (void **)&q));
	zassert_equal(q[99], 0x77);
	zassert_ok(sl_memory_heap_free(&local_heap, q));

	zassert_ok(sl_memory_heap_calloc(&local_heap, 10, 10, BLOCK_TYPE_LONG_TERM, (void **)&p));
	for (size_t i = 0; i < 100; i++) {
		zassert_equal(p[i], 0);
	}

	zassert_ok(sl_memory_heap_reserve_block(&local_heap, 256, 8, &handle, &r));
	zassert_true((uint8_t *)r >= local_heap_buf &&
		     (uint8_t *)r < local_heap_buf + sizeof(local_heap_buf));
	zassert_ok(sl_memory_release_block(&handle));

	zassert_ok(sl_memory_heap_get_info(&local_heap, &info));
	zassert_equal(info.total_size, sizeof(local_heap_buf));
	zassert_equal(info.used_block_count, 1);
	sl_free(p);
	zassert_ok(sl_memory_heap_get_info(&local_heap, &info));
	zassert_equal(info.used_block_count, 0, "sl_free() did not find the local heap");

	/* The general-purpose heap does not know the local heap. */
	zassert_false(in_heap(local_heap_buf));
}
