/*
 * Copyright (c) 2026 Silicon Laboratories Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * RAM bank retention over EM2 through the Zephyr idle path.
 */

#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <em_device.h>
#include <sl_memory_manager.h>

#include "common.h"

#define WORDS(size) ((size) / sizeof(uint32_t))

static uint32_t pattern(const volatile uint32_t *addr, uint32_t seed)
{
	return ((uint32_t)(uintptr_t)addr * 2654435761U) ^ seed;
}

static void fill(volatile uint32_t *p, size_t words, uint32_t seed)
{
	for (size_t i = 0; i < words; i++) {
		p[i] = pattern(&p[i], seed);
	}
}

static size_t count_lost(const volatile uint32_t *p, size_t words, uint32_t seed)
{
	size_t lost = 0;

	for (size_t i = 0; i < words; i++) {
		if (p[i] != pattern(&p[i], seed)) {
			lost++;
		}
	}

	return lost;
}

static bool bank_retained(uintptr_t bank_start)
{
	uint32_t bit = (bank_start - SRAM_BASE_ADDR) / BANK_SIZE - 1;

	return (SYSCFG->DMEM0RETNCTRL & BIT(bit)) == 0;
}

ZTEST(silabs_memory_manager, test_em2_retention)
{
	uintptr_t top = short_term_bank();
	uintptr_t free_bank = top - 2 * BANK_SIZE;
	volatile uint32_t *lt = NULL;
	volatile uint32_t *st = NULL;
	volatile uint32_t *raw = (volatile uint32_t *)free_bank;
	size_t lost_lt;
	size_t lost_st;
	size_t lost_raw;
	uint32_t status;

	/* A debugger request for EM2 debug keeps the domains powered. */
	EMU->CTRL_CLR = EMU_CTRL_EM2DBGEN;

	zassert_ok(sl_memory_alloc(4096, BLOCK_TYPE_LONG_TERM, (void **)&lt));
	zassert_ok(sl_memory_alloc(1024, BLOCK_TYPE_SHORT_TERM, (void **)&st));
	zassert_true((uintptr_t)st >= top, "short-term block not in the top bank");
	zassert_true(bank_retained(ROUND_DOWN((uintptr_t)lt, BANK_SIZE)) ||
			     ROUND_DOWN((uintptr_t)lt, BANK_SIZE) <
				     ROUND_UP((uintptr_t)sl_memory_get_heap_region().addr,
					      BANK_SIZE),
		     "long-term bank lost retention");
	zassert_true(bank_retained(top), "bank with a short-term block lost retention");
	zassert_false(bank_retained(free_bank), "free bank kept retention");

	fill(lt, WORDS(4096), 0x11111111);
	fill(st, WORDS(1024), 0x22222222);
	fill(raw, WORDS(BANK_SIZE), 0x33333333);
	zassert_equal(count_lost(raw, WORDS(BANK_SIZE), 0x33333333), 0);

	TC_PRINT("RAMRETNCTRL 0x%04x, EMU_STATUS 0x%08x before sleep\n",
		 SYSCFG->DMEM0RETNCTRL, EMU->STATUS);
	k_sleep(K_MSEC(500));
	status = EMU->STATUS;

	lost_lt = count_lost(lt, WORDS(4096), 0x11111111);
	lost_st = count_lost(st, WORDS(1024), 0x22222222);
	lost_raw = count_lost(raw, WORDS(BANK_SIZE), 0x33333333);
	TC_PRINT("EMU_STATUS 0x%08x after sleep\n", status);
	TC_PRINT("words changed: long-term %zu/%zu, short-term %zu/%zu, free bank %zu/%zu\n",
		 lost_lt, WORDS(4096), lost_st, WORDS(1024), lost_raw, WORDS(BANK_SIZE));

	zassert_not_equal(status & EMU_STATUS_EM2ENTERED, 0, "the device did not enter EM2");
	zassert_equal(lost_lt, 0, "retained long-term block lost data");
	zassert_equal(lost_st, 0, "live short-term block lost data");
	zassert_true(lost_raw > 0, "free bank kept its data over EM2");

	zassert_ok(sl_memory_free((void *)st));
	zassert_ok(sl_memory_free((void *)lt));
}
