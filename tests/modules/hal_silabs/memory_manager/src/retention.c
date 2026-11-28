/*
 * Copyright (c) 2026 Silicon Laboratories Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Tests of the RAM bank retention bookkeeping. The expected
 * SYSCFG_DMEM0RETNCTRL value comes from a walk of the heap blocks.
 */

#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <em_device.h>
#include <sl_memory_manager.h>
#include <sli_memory_manager.h>

#include "common.h"

#define BANK_COUNT (DT_REG_SIZE(SRAM_NODE) / BANK_SIZE)
#define RETNCTRL_MASK _SYSCFG_DMEM0RETNCTRL_RAMRETNCTRL_MASK

static const uint32_t sram_banks[] = DT_PROP(SRAM_NODE, sram_banks);

struct range {
	uintptr_t start;
	uintptr_t end;
};

static uint32_t bank_of(uintptr_t addr)
{
	return (addr - SRAM_BASE_ADDR) / BANK_SIZE;
}

static void mark(bool *used, uintptr_t start, uintptr_t end)
{
	for (uint32_t b = bank_of(start); b <= bank_of(end - 1); b++) {
		used[b] = true;
	}
}

/*
 * Expected RAMRETNCTRL: a bit is set for each bank in sram-banks that is fully
 * inside the heap and holds no used block, no free-block header and no range
 * in "retained".
 */
static uint32_t expected_retnctrl(const struct range *retained, size_t count)
{
	sl_memory_region_t heap = sl_memory_get_heap_region();
	uintptr_t heap_start = (uintptr_t)heap.addr;
	uintptr_t heap_end = heap_start + heap.size;
	bool used[BANK_COUNT] = {false};
	const sli_block_metadata_t *meta = heap.addr;
	uint32_t mask = 0;

	while (true) {
		uintptr_t m = (uintptr_t)meta;

		if (meta->block_in_use) {
			mark(used, m, m + sizeof(*meta) + meta->length * 8U);
		} else {
			mark(used, m, m + sizeof(*meta));
		}
		if (meta->offset_neighbour_next == 0) {
			break;
		}
		meta = (const sli_block_metadata_t *)(m + meta->offset_neighbour_next * 8U);
	}

	for (size_t i = 0; i < count; i++) {
		mark(used, retained[i].start, retained[i].end);
	}

	for (size_t i = 0; i < ARRAY_SIZE(sram_banks); i += 3) {
		uintptr_t start = sram_banks[i];
		uintptr_t end = start + sram_banks[i + 1];

		if ((start >= heap_start) && (end <= heap_end) && (end <= SRAM_END) &&
		    !used[bank_of(start)]) {
			mask |= BIT(sram_banks[i + 2]);
		}
	}

	return mask;
}

static uint32_t retnctrl(void)
{
	return SYSCFG->DMEM0RETNCTRL & RETNCTRL_MASK;
}

#define CHECK_MASK(retained, count)                                                                \
	do {                                                                                       \
		uint32_t exp = expected_retnctrl((retained), (count));                             \
		zassert_equal(retnctrl(), exp, "RAMRETNCTRL 0x%04x, expected 0x%04x",              \
			      retnctrl(), exp);                                                    \
	} while (0)

static uint32_t bit_of_bank(uintptr_t bank_start)
{
	return BIT(bank_of(bank_start) - 1);
}

ZTEST(silabs_memory_manager, test_retention_layout)
{
	sl_memory_region_t heap = sl_memory_get_heap_region();
	uintptr_t first_bank = ROUND_DOWN((uintptr_t)heap.addr, BANK_SIZE);

	CHECK_MASK(NULL, 0);

	/* Bank 0 has no bit, and the bank that holds _end keeps retention. */
	zassert_true(first_bank >= SRAM_BASE_ADDR);
	if (first_bank > SRAM_BASE_ADDR) {
		zassert_equal(retnctrl() & bit_of_bank(first_bank), 0,
			      "bank below _end lost retention");
	}
	for (uint32_t b = 1; b < bank_of(first_bank); b++) {
		zassert_equal(retnctrl() & BIT(b - 1), 0, "bank %u below the heap lost retention",
			      b);
	}
	zassert_equal(retnctrl() & ~RETNCTRL_MASK, 0);
}

ZTEST(silabs_memory_manager, test_retention_counts)
{
	uintptr_t top = short_term_bank();
	void *a = NULL;
	void *b = NULL;

	/* Two blocks in one bank: the bank keeps retention until both are freed. */
	zassert_ok(sl_memory_alloc(500, BLOCK_TYPE_SHORT_TERM, &a));
	zassert_ok(sl_memory_alloc(500, BLOCK_TYPE_SHORT_TERM, &b));
	zassert_true((uintptr_t)a >= top && (uintptr_t)b >= top);
	CHECK_MASK(NULL, 0);
	zassert_equal(retnctrl() & bit_of_bank(top), 0);

	zassert_ok(sl_memory_free(a));
	CHECK_MASK(NULL, 0);
	zassert_equal(retnctrl() & bit_of_bank(top), 0, "bank lost retention with one block left");

	zassert_ok(sl_memory_free(b));
	CHECK_MASK(NULL, 0);
	zassert_not_equal(retnctrl() & bit_of_bank(top), 0);
}

ZTEST(silabs_memory_manager, test_retention_free_header)
{
	uintptr_t base;
	uintptr_t bank;
	void *probe = NULL;
	void *low = NULL;
	void *mid = NULL;
	void *high = NULL;

	/* The header of the lowest free block is 8 bytes below a fresh allocation. */
	zassert_ok(sl_memory_alloc(8, BLOCK_TYPE_LONG_TERM, &probe));
	base = (uintptr_t)probe - 8;
	zassert_ok(sl_memory_free(probe));
	bank = ROUND_UP(base + 1, BANK_SIZE) + BANK_SIZE;

	/*
	 * low ends at "bank", so the header of mid is the first word of "bank".
	 * mid covers "bank" and the next bank, and the header of high is the
	 * first word of the bank after them.
	 */
	zassert_ok(sl_memory_alloc(bank - base - 8, BLOCK_TYPE_LONG_TERM, &low));
	zassert_ok(sl_memory_alloc(2 * BANK_SIZE - 8, BLOCK_TYPE_LONG_TERM, &mid));
	zassert_ok(sl_memory_alloc(64, BLOCK_TYPE_LONG_TERM, &high));
	zassert_equal((uintptr_t)mid - 8, bank, "mid header at %p, expected 0x%lx",
		      (uint8_t *)mid - 8, bank);
	zassert_equal((uintptr_t)high - 8, bank + 2 * BANK_SIZE);
	CHECK_MASK(NULL, 0);

	/* Freed mid is a free block with its header in "bank": the bank keeps retention. */
	zassert_ok(sl_memory_free(mid));
	CHECK_MASK(NULL, 0);
	zassert_equal(retnctrl() & bit_of_bank(bank), 0, "free-block header lost retention");
	zassert_not_equal(retnctrl() & bit_of_bank(bank + BANK_SIZE), 0,
			  "bank with free payload only kept retention");

	/* Freeing low merges mid into it: "bank" holds no header any more. */
	zassert_ok(sl_memory_free(low));
	CHECK_MASK(NULL, 0);
	zassert_not_equal(retnctrl() & bit_of_bank(bank), 0, "merged bank kept retention");

	zassert_ok(sl_memory_free(high));
	CHECK_MASK(NULL, 0);
}

ZTEST(silabs_memory_manager, test_retention_reservation)
{
	uintptr_t top = short_term_bank();
	sl_memory_reservation_t handle = {0};
	void *block = NULL;

	zassert_ok(sl_memory_reserve_block(3 * BANK_SIZE / 2, 8, &handle, &block));
	struct range r = {(uintptr_t)block, (uintptr_t)block + handle.block_size};

	zassert_true((uintptr_t)block < top);
	CHECK_MASK(NULL, 0);
	zassert_ok(sl_memory_reservation_add_retention(&handle));
	CHECK_MASK(&r, 1);
	zassert_equal(retnctrl() & bit_of_bank(top), 0);
	zassert_ok(sl_memory_reservation_remove_retention(&handle));
	CHECK_MASK(NULL, 0);
	zassert_ok(sl_memory_release_block(&handle));
	CHECK_MASK(NULL, 0);
}

ZTEST(silabs_memory_manager, test_retention_short_term_and_long_term)
{
	sl_memory_region_t heap = sl_memory_get_heap_region();
	uintptr_t first = ROUND_UP((uintptr_t)heap.addr + 1, BANK_SIZE);
	uintptr_t top = short_term_bank();
	void *block = NULL;

	zassert_ok(sl_memory_alloc(1000, BLOCK_TYPE_SHORT_TERM, &block));
	zassert_true((uintptr_t)block >= top);
	CHECK_MASK(NULL, 0);
	zassert_ok(sl_memory_free(block));
	CHECK_MASK(NULL, 0);

	zassert_ok(sl_memory_alloc(first + 2 * BANK_SIZE - (uintptr_t)heap.addr,
				   BLOCK_TYPE_LONG_TERM, &block));
	CHECK_MASK(NULL, 0);
	zassert_equal(retnctrl() & (bit_of_bank(first) | bit_of_bank(first + BANK_SIZE)), 0);
	zassert_ok(sl_memory_free(block));
	CHECK_MASK(NULL, 0);
}
