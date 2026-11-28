/*
 * Copyright (c) 2026 Silicon Laboratories Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Tests of the libc malloc family on the SiSDK Memory Manager heap.
 */

#define _DEFAULT_SOURCE
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/irq_offload.h>
#include <zephyr/ztest.h>
#if defined(CONFIG_COMMON_LIBC_MALLOC_SISDK)
#include <sys_malloc.h>
#endif
#if defined(CONFIG_NEWLIB_LIBC)
#include <malloc.h>
#include <unistd.h>
#endif

#include <sl_memory_manager.h>

#include "common.h"

#if defined(CONFIG_SILABS_SISDK_MEMORY_MANAGER_LIBC)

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

ZTEST(silabs_memory_manager, test_malloc_alignment)
{
	void *p;

	for (size_t align = 1; align <= 512; align <<= 1) {
		p = aligned_alloc(align, 24);
		zassert_not_null(p, "align %zu", align);
		zassert_equal((uintptr_t)p % align, 0);
		free(p);
	}

	errno = 0;
	zassert_is_null(aligned_alloc(1024, 16), "alignment above 512 accepted");
	zassert_equal(errno, ENOMEM);
	errno = 0;
	zassert_is_null(aligned_alloc(24, 16), "alignment that is not a power of two accepted");
	zassert_equal(errno, ENOMEM);
	errno = 0;
	zassert_is_null(aligned_alloc(0, 16), "alignment 0 accepted");
	zassert_equal(errno, ENOMEM);

	p = malloc(1);
	zassert_equal((uintptr_t)p % __alignof__(z_max_align_t), 0);
	free(p);
}

ZTEST(silabs_memory_manager, test_malloc_zero_and_null)
{
	size_t used = sl_memory_get_used_heap_size();

	errno = 0;
	zassert_is_null(malloc(0));
	zassert_equal(errno, 0, "malloc(0) set errno");
	free(NULL);
	zassert_equal(sl_memory_get_used_heap_size(), used);
}

ZTEST(silabs_memory_manager, test_realloc)
{
	size_t used = sl_memory_get_used_heap_size();
	uint8_t *p = realloc(NULL, 64);
	uint8_t *q;
	uint8_t *blocker;

	zassert_not_null(p, "realloc(NULL) did not allocate");
	for (size_t i = 0; i < 64; i++) {
		p[i] = (uint8_t)i;
	}

	/* Grow in place: the next block is free. */
	q = realloc(p, 128);
	zassert_equal_ptr(q, p, "grow with a free neighbour moved the block");
	p = q;

	/* Grow with a used neighbour: the block must move. */
	blocker = malloc(16);
	zassert_true(blocker > p);
	q = realloc(p, 4096);
	zassert_not_null(q);
	zassert_not_equal(q, p, "grow past a used neighbour did not move");
	for (size_t i = 0; i < 64; i++) {
		zassert_equal(q[i], (uint8_t)i, "byte %zu lost on move", i);
	}
	p = q;

	/* Shrink keeps the address and the data. */
	q = realloc(p, 32);
	zassert_equal_ptr(q, p);
	for (size_t i = 0; i < 32; i++) {
		zassert_equal(q[i], (uint8_t)i);
	}

	/* Size 0 frees the block. */
	zassert_is_null(realloc(q, 0));
	free(blocker);
	zassert_equal(sl_memory_get_used_heap_size(), used);
}

ZTEST(silabs_memory_manager, test_calloc_reallocarray)
{
	volatile size_t huge = SIZE_MAX / 2;
	uint8_t *p;

	errno = 0;
	zassert_is_null(calloc(huge, 4), "calloc overflow not detected");
	zassert_equal(errno, ENOMEM);

	p = calloc(32, 4);
	zassert_not_null(p);
	for (size_t i = 0; i < 128; i++) {
		zassert_equal(p[i], 0);
	}

	errno = 0;
	zassert_is_null(reallocarray(p, huge, 4), "reallocarray overflow not detected");
	zassert_equal(errno, ENOMEM);
	p = reallocarray(p, 64, 4);
	zassert_not_null(p);
	free(p);
}

ZTEST(silabs_memory_manager, test_malloc_exhaustion)
{
	static void *blocks[512];
	size_t used = sl_memory_get_used_heap_size();
	size_t count = 0;
	void *p;

	errno = 0;
	while (count < ARRAY_SIZE(blocks)) {
		p = malloc(1024);
		if (p == NULL) {
			break;
		}
		blocks[count++] = p;
	}
	zassert_true(count < ARRAY_SIZE(blocks), "heap did not run out");
	zassert_true(count > 0);
	zassert_equal(errno, ENOMEM, "errno %d", errno);
	TC_PRINT("heap held %zu blocks of 1024 bytes\n", count);

	free(blocks[count / 2]);
	blocks[count / 2] = malloc(1024);
	zassert_not_null(blocks[count / 2], "allocation failed after free");

	for (size_t i = 0; i < count; i++) {
		free(blocks[i]);
	}
	zassert_equal(sl_memory_get_used_heap_size(), used);
	p = malloc(sl_memory_get_free_heap_size() / 2);
	zassert_not_null(p, "heap did not recover");
	free(p);
}

#if defined(CONFIG_COMMON_LIBC_MALLOC_SISDK)
ZTEST(silabs_memory_manager, test_malloc_runtime_stats)
{
	struct sys_memory_stats stats;
	sl_memory_heap_info_t info;
	void *p;

	zassert_ok(malloc_runtime_stats_get(&stats));
	zassert_ok(sl_memory_get_heap_info(&info));
	zassert_equal(stats.allocated_bytes, info.used_size);
	zassert_equal(stats.free_bytes, info.free_size);

	p = malloc(500);
	zassert_ok(malloc_runtime_stats_get(&stats));
	zassert_equal(stats.allocated_bytes, sl_memory_get_used_heap_size());
	zassert_true(stats.max_allocated_bytes >= stats.allocated_bytes);
	free(p);

	zassert_equal(malloc_runtime_stats_get(NULL), -EINVAL);
}

#endif /* CONFIG_COMMON_LIBC_MALLOC_SISDK */

static void isr_malloc(const void *arg)
{
	void **out = (void **)arg;

	*out = malloc(32);
}

ZTEST(silabs_memory_manager, test_malloc_isr)
{
	void *p = NULL;

	irq_offload(isr_malloc, &p);
	zassert_true(in_heap(p));
	free(p);
}

#if defined(CONFIG_NEWLIB_LIBC)
ZTEST(silabs_memory_manager, test_newlib_memalign_and_usable_size)
{
	uint8_t *p;
	void *q;

	for (size_t align = 8; align <= 512; align <<= 1) {
		p = memalign(align, 40);
		zassert_not_null(p, "align %zu", align);
		zassert_true(in_heap(p));
		zassert_equal((uintptr_t)p % align, 0);
		free(p);
	}

	p = malloc(100);
	zassert_true(malloc_usable_size(p) >= 100, "usable size %zu",
		     malloc_usable_size(p));
	q = reallocf(p, 300);
	zassert_not_null(q);
	zassert_true(in_heap(q));
	free(q);
	zassert_equal(malloc_usable_size(NULL), 0);

	/* The newlib heap gets no memory. */
	errno = 0;
	zassert_equal_ptr(sbrk(16), (void *)-1);
	zassert_equal(errno, ENOMEM);
}
#endif /* CONFIG_NEWLIB_LIBC */

#endif /* CONFIG_SILABS_SISDK_MEMORY_MANAGER_LIBC */
