/*
 * Copyright (c) 2026 Silicon Laboratories Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TEST_MEMORY_MANAGER_COMMON_H
#define TEST_MEMORY_MANAGER_COMMON_H

#include <stdbool.h>
#include <stdint.h>
#include <zephyr/devicetree.h>
#include <sl_memory_manager.h>

#define SRAM_NODE      DT_NODELABEL(sram0)
#define SRAM_BASE_ADDR DT_REG_ADDR(SRAM_NODE)
#define SRAM_END       (SRAM_BASE_ADDR + DT_REG_SIZE(SRAM_NODE))

#if DT_NODE_HAS_PROP(SRAM_NODE, sram_banks)
#define BANK_SIZE DT_PROP_BY_IDX(SRAM_NODE, sram_banks, 1)
#endif

#if defined(CONFIG_SILABS_SISDK_MEMORY_MANAGER_FULL)
static inline bool in_heap(const void *ptr)
{
	sl_memory_region_t heap = sl_memory_get_heap_region();

	return ((uintptr_t)ptr >= (uintptr_t)heap.addr) &&
	       ((uintptr_t)ptr < ((uintptr_t)heap.addr + heap.size));
}

#if defined(BANK_SIZE)
/* Start of the bank where the next short-term block goes. */
static inline uintptr_t short_term_bank(void)
{
	void *probe = NULL;
	uintptr_t bank;

	(void)sl_memory_alloc(8, BLOCK_TYPE_SHORT_TERM, &probe);
	bank = (uintptr_t)probe & ~((uintptr_t)BANK_SIZE - 1);
	(void)sl_memory_free(probe);

	return bank;
}
#endif
#endif

#endif /* TEST_MEMORY_MANAGER_COMMON_H */
