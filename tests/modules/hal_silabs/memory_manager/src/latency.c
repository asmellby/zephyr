/*
 * Copyright (c) 2026 Silicon Laboratories Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Cycle count of Memory Manager calls with many blocks in the heap. The
 * Memory Manager keeps interrupts masked for most of each call, so the call
 * time is an upper bound of the interrupt-masked time.
 */

#include <zephyr/kernel.h>
#include <zephyr/ztest.h>
#include <cmsis_core.h>

#include <sl_memory_manager.h>

#define BLOCKS_PER_END 150
#define SMALL_SIZE     32
#define LARGE_SIZE     64

static void *lt_blocks[BLOCKS_PER_END];
static void *st_blocks[BLOCKS_PER_END];

static void cyccnt_start(void)
{
	DCB->DEMCR |= DCB_DEMCR_TRCENA_Msk;
	DWT->CYCCNT = 0;
	DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

#define MEASURE(max, expr)                                                                         \
	do {                                                                                       \
		unsigned int key = irq_lock();                                                     \
		uint32_t t0 = DWT->CYCCNT;                                                         \
		expr;                                                                              \
		uint32_t dt = DWT->CYCCNT - t0;                                                    \
		irq_unlock(key);                                                                   \
		(max) = MAX((max), dt);                                                            \
	} while (0)

static void report(const char *name, uint32_t cycles)
{
	TC_PRINT("%-34s %6u cycles (%u us at %u Hz)\n", name, cycles,
		 (uint32_t)(((uint64_t)cycles * 1000000U) / SystemCoreClock), SystemCoreClock);
}

ZTEST(silabs_memory_manager, test_irq_masked_time)
{
	uint32_t lt_alloc = 0;
	uint32_t st_alloc = 0;
	uint32_t lt_free = 0;
	uint32_t st_free = 0;
	uint32_t small_alloc = 0;
	sl_memory_heap_info_t info;
	void *p = NULL;
	void *q = NULL;

	size_t used_blocks;

	zassert_ok(sl_memory_get_heap_info(&info));
	used_blocks = info.used_block_count;

	cyccnt_start();
	k_busy_wait(10);
	zassert_not_equal(DWT->CYCCNT, 0, "CYCCNT does not count");

	for (size_t i = 0; i < BLOCKS_PER_END; i++) {
		zassert_ok(sl_memory_alloc(SMALL_SIZE, BLOCK_TYPE_LONG_TERM, &lt_blocks[i]));
		zassert_ok(sl_memory_alloc(SMALL_SIZE, BLOCK_TYPE_SHORT_TERM, &st_blocks[i]));
	}

	/* Free every second block: each end of the heap then has many small holes. */
	for (size_t i = 0; i < BLOCKS_PER_END; i += 2) {
		MEASURE(lt_free, sl_memory_free(lt_blocks[i]));
		MEASURE(st_free, sl_memory_free(st_blocks[i]));
		lt_blocks[i] = NULL;
		st_blocks[i] = NULL;
	}

	zassert_ok(sl_memory_get_heap_info(&info));
	TC_PRINT("heap: %zu used blocks, %zu free blocks\n", info.used_block_count,
		 info.free_block_count);
	zassert_true(info.used_block_count + info.free_block_count >= 2 * BLOCKS_PER_END);

	/* A block larger than every hole walks past all holes of its end. */
	MEASURE(lt_alloc, zassert_ok(sl_memory_alloc(LARGE_SIZE, BLOCK_TYPE_LONG_TERM, &p)));
	MEASURE(st_alloc, zassert_ok(sl_memory_alloc(LARGE_SIZE, BLOCK_TYPE_SHORT_TERM, &q)));
	/* A small block fits in the first hole. */
	void *r = NULL;

	MEASURE(small_alloc, zassert_ok(sl_memory_alloc(SMALL_SIZE, BLOCK_TYPE_LONG_TERM, &r)));

	/* Free with a free neighbour on each side merges three blocks. */
	for (size_t i = 1; i < BLOCKS_PER_END; i += 2) {
		MEASURE(lt_free, sl_memory_free(lt_blocks[i]));
		MEASURE(st_free, sl_memory_free(st_blocks[i]));
	}
	MEASURE(lt_free, sl_memory_free(p));
	MEASURE(st_free, sl_memory_free(q));
	MEASURE(lt_free, sl_memory_free(r));

	report("long-term alloc past all holes", lt_alloc);
	report("short-term alloc past all holes", st_alloc);
	report("long-term alloc in first hole", small_alloc);
	report("long-term free, worst", lt_free);
	report("short-term free, worst", st_free);

	zassert_ok(sl_memory_get_heap_info(&info));
	zassert_equal(info.used_block_count, used_blocks, "%zu blocks left",
		      info.used_block_count - used_blocks);
}
