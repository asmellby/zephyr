/*
 * Copyright (c) 2026 Silicon Laboratories Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * RAM bank retention control for the SiSDK Memory Manager on Series 2. A bank
 * that holds no block in the heap loses retention in EM2.
 */

#include <zephyr/devicetree.h>
#include <zephyr/sys/util.h>
#include <zephyr/toolchain.h>

#include <em_device.h>
#include <sl_memory_manager.h>
#include <sli_memory_manager.h>
#include <sli_memory_manager_retention_control.h>

#define SRAM_NODE DT_NODELABEL(sram0)

#define SL_MM_SRAM_BASE      DT_REG_ADDR(SRAM_NODE)
#define SL_MM_SRAM_SIZE      DT_REG_SIZE(SRAM_NODE)
#define SL_MM_BANK_SIZE      DT_PROP_BY_IDX(SRAM_NODE, sram_banks, 1)
#define SL_MM_BANK_COUNT     (SL_MM_SRAM_SIZE / SL_MM_BANK_SIZE)
#define SL_MM_BANK_CELLS     3
#define SL_MM_BANK_LIST_LEN  DT_PROP_LEN(SRAM_NODE, sram_banks)
#define SL_MM_BANK_UNMANAGED (-1)

BUILD_ASSERT((SL_MM_BANK_LIST_LEN % SL_MM_BANK_CELLS) == 0,
	     "sram-banks must have three cells per bank");
BUILD_ASSERT((SL_MM_SRAM_SIZE % SL_MM_BANK_SIZE) == 0,
	     "The SRAM size must be a multiple of the bank size");

static const uint32_t sram_banks[] = DT_PROP(SRAM_NODE, sram_banks);

static uint16_t banks_counter[SL_MM_BANK_COUNT];

/* RAMRETNCTRL bit of each bank, or SL_MM_BANK_UNMANAGED. */
static int8_t bank_bit[SL_MM_BANK_COUNT];

static uint32_t mm_get_bank_id(void *addr)
{
	return ((uintptr_t)addr - SL_MM_SRAM_BASE) / SL_MM_BANK_SIZE;
}

static uintptr_t mm_get_bank_start_address_by_id(uint32_t bank_id)
{
	return SL_MM_SRAM_BASE + ((uintptr_t)bank_id * SL_MM_BANK_SIZE);
}

static void mm_enable_retention(uint32_t bank_id)
{
	if (bank_bit[bank_id] != SL_MM_BANK_UNMANAGED) {
		SYSCFG->DMEM0RETNCTRL_CLR = BIT(bank_bit[bank_id]);
	}
}

static void mm_disable_retention(uint32_t bank_id)
{
	if (bank_bit[bank_id] != SL_MM_BANK_UNMANAGED) {
		SYSCFG->DMEM0RETNCTRL_SET = BIT(bank_bit[bank_id]);
	}
}

static sli_bank_coverage_t mm_get_block_bank_coverage(void *start_addr, uint32_t block_size)
{
	sli_bank_coverage_t coverage = {
		.start = mm_get_bank_id(start_addr),
		.end = mm_get_bank_id((uint8_t *)start_addr + block_size - 1),
	};

	return coverage;
}

static sli_retention_control_t retention_control = {
	.bank_size = SL_MM_BANK_SIZE,
	.banks_counter = banks_counter,
	.get_bank_id = mm_get_bank_id,
	.get_bank_start_address_by_id = mm_get_bank_start_address_by_id,
	.enable_retention = mm_enable_retention,
	.disable_retention = mm_disable_retention,
	.get_block_bank_coverage = mm_get_block_bank_coverage,
};

void sli_memory_manager_hal_init(void)
{
	sl_memory_region_t heap = sl_memory_get_heap_region();
	uintptr_t heap_start = (uintptr_t)heap.addr;
	uintptr_t heap_end = heap_start + heap.size;

#if defined(_CMU_CLKEN0_SYSCFG_MASK)
	CMU->CLKEN0_SET = CMU_CLKEN0_SYSCFG;
#endif

	for (size_t i = 0; i < ARRAY_SIZE(bank_bit); i++) {
		bank_bit[i] = SL_MM_BANK_UNMANAGED;
	}

	/* Only a bank that is fully inside the heap can lose retention. */
	for (size_t i = 0; i < ARRAY_SIZE(sram_banks); i += SL_MM_BANK_CELLS) {
		uintptr_t start = sram_banks[i];
		uintptr_t end = start + sram_banks[i + 1];

		if ((start < heap_start) || (end > heap_end)) {
			continue;
		}

		bank_bit[mm_get_bank_id((void *)start)] = (int8_t)sram_banks[i + 2];
		SYSCFG->DMEM0RETNCTRL_SET = BIT(sram_banks[i + 2]);
	}
}

void sli_memory_manager_hal_heap_init(sl_memory_heap_t *heap)
{
	heap->retention_control = &retention_control;
}

uint32_t sli_memory_manager_get_bank_id_by_addr(const sl_memory_heap_t *heap, void *addr)
{
	const sli_retention_control_t *control = heap->retention_control;

	return control->get_bank_id(addr);
}

uintptr_t sli_memory_manager_get_bank_start_address_by_id(const sl_memory_heap_t *heap,
							  uint32_t bank_id)
{
	const sli_retention_control_t *control = heap->retention_control;

	return control->get_bank_start_address_by_id(bank_id);
}

void sli_memory_manager_increment_bank_counter(sl_memory_heap_t *heap, uint32_t start_id,
					       uint32_t end_id)
{
	sli_retention_control_t *control = heap->retention_control;

	for (uint32_t id = start_id; id <= end_id; id++) {
		if (control->banks_counter[id]++ == 0U) {
			control->enable_retention(id);
		}
	}
}

void sli_memory_manager_decrement_bank_counter(sl_memory_heap_t *heap, uint32_t start_id,
					       uint32_t end_id)
{
	sli_retention_control_t *control = heap->retention_control;

	for (uint32_t id = start_id; id <= end_id; id++) {
		if (--control->banks_counter[id] == 0U) {
			control->disable_retention(id);
		}
	}
}

void sli_memory_manager_retention_add_size(sl_memory_heap_t *heap, size_t size_bytes)
{
	ARG_UNUSED(heap);
	ARG_UNUSED(size_bytes);
}

void sli_memory_manager_retention_subtract_size(sl_memory_heap_t *heap, size_t size_bytes)
{
	ARG_UNUSED(heap);
	ARG_UNUSED(size_bytes);
}

void sli_memory_manager_retention_update_high_watermark(const sl_memory_heap_t *heap)
{
	ARG_UNUSED(heap);
}
