/*
 * Copyright (c) 2026 Silicon Laboratories Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Tests of the sl_memory_manager API that the shim and the SiSDK Memory
 * Manager both implement.
 */

#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <sl_memory_manager.h>

ZTEST(silabs_memory_manager, test_api_malloc_family)
{
	uint8_t *p = sl_malloc(64);
	uint8_t *q;

	zassert_not_null(p);
	memset(p, 0x3c, 64);

	q = sl_realloc(p, 256);
	zassert_not_null(q);
	for (size_t i = 0; i < 64; i++) {
		zassert_equal(q[i], 0x3c, "byte %zu lost in sl_realloc", i);
	}
	sl_free(q);

	p = sl_calloc(16, 8);
	zassert_not_null(p);
	for (size_t i = 0; i < 128; i++) {
		zassert_equal(p[i], 0, "sl_calloc byte %zu not zero", i);
	}
	sl_free(p);

	sl_free(NULL);
}

ZTEST(silabs_memory_manager, test_api_pool)
{
	static sl_memory_pool_t pool;
	void *blocks[4];
	void *extra = NULL;

	memset(&pool, 0, sizeof(pool));
	zassert_ok(sl_memory_create_pool(48, ARRAY_SIZE(blocks), &pool));
	for (size_t i = 0; i < ARRAY_SIZE(blocks); i++) {
		zassert_ok(sl_memory_pool_alloc(&pool, &blocks[i]));
		zassert_not_null(blocks[i]);
		memset(blocks[i], (int)i, 48);
	}
	zassert_not_ok(sl_memory_pool_alloc(&pool, &extra), "pool did not run out");

	zassert_ok(sl_memory_pool_free(&pool, blocks[1]));
	zassert_ok(sl_memory_pool_alloc(&pool, &extra));
	zassert_equal_ptr(extra, blocks[1], "freed pool block not reused");
	blocks[1] = extra;

	for (size_t i = 0; i < ARRAY_SIZE(blocks); i++) {
		zassert_ok(sl_memory_pool_free(&pool, blocks[i]));
	}
	zassert_ok(sl_memory_delete_pool(&pool));
}
