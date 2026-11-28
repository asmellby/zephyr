/*
 * Copyright (c) 2026 Silicon Laboratories Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * sl_memory_reserve_no_retention() must come before every other allocation,
 * so an init function right after the Memory Manager init makes it.
 */

#include <zephyr/kernel.h>
#include <zephyr/init.h>
#include <zephyr/ztest.h>

#include <em_device.h>
#include <sl_memory_manager.h>

#include "common.h"

#define NO_RETENTION_SIZE (2 * BANK_SIZE)

BUILD_ASSERT(CONFIG_SILABS_SISDK_MEMORY_MANAGER_INIT_PRIORITY < 1);

static void *no_retention_block;
static sl_status_t no_retention_status = SL_STATUS_FAIL;

static int reserve_no_retention(void)
{
	no_retention_status = sl_memory_reserve_no_retention(NO_RETENTION_SIZE, BANK_SIZE,
							     &no_retention_block);
	return 0;
}

SYS_INIT(reserve_no_retention, PRE_KERNEL_1, 1);

ZTEST(silabs_memory_manager, test_no_retention_reservation)
{
	uintptr_t block = (uintptr_t)no_retention_block;
	void *st = NULL;

	zassert_ok(no_retention_status);
	zassert_true(in_heap(no_retention_block));
	zassert_equal(block % BANK_SIZE, 0);
	zassert_equal(block + NO_RETENTION_SIZE, SRAM_END, "block is not at the top of the heap");

	/* The two banks never get retention. */
	for (uintptr_t bank = block; bank < SRAM_END; bank += BANK_SIZE) {
		uint32_t bit = (bank - SRAM_BASE_ADDR) / BANK_SIZE - 1;

		zassert_not_equal(SYSCFG->DMEM0RETNCTRL & BIT(bit), 0,
				  "no-retention bank 0x%lx is retained", bank);
	}

	/* Short-term blocks go below the reservation. */
	zassert_ok(sl_memory_alloc(64, BLOCK_TYPE_SHORT_TERM, &st));
	zassert_true((uintptr_t)st < block);
	zassert_ok(sl_memory_free(st));

	/* The block is usable memory. */
	memset(no_retention_block, 0x5a, NO_RETENTION_SIZE);
}
