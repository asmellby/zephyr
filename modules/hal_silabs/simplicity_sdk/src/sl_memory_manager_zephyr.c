/*
 * Copyright (c) 2026 Silicon Laboratories Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Zephyr integration of the SiSDK Memory Manager: heap region, stack region
 * and initialization.
 */

#include <zephyr/kernel.h>
#include <zephyr/init.h>
#include <zephyr/devicetree.h>
#include <zephyr/linker/linker-defs.h>
#include <zephyr/sys/util.h>

#include <sl_memory_manager.h>
#include <sli_memory_manager.h>

#if defined(CONFIG_COMMON_LIBC_MALLOC_SINGLE)
BUILD_ASSERT(CONFIG_COMMON_LIBC_MALLOC_ARENA_SIZE >= 0,
	     "The libc malloc arena and the Memory Manager heap both use the RAM above _end");
#endif
BUILD_ASSERT(!IS_ENABLED(CONFIG_NEWLIB_LIBC),
	     "The newlib heap and the Memory Manager heap both use the RAM above _end");

#if defined(CONFIG_USERSPACE)
#define SL_MM_HEAP_ALIGN MAX(SLI_WORD_SIZE_64, CONFIG_ARM_MPU_REGION_MIN_ALIGN_AND_SIZE)
#else
#define SL_MM_HEAP_ALIGN SLI_WORD_SIZE_64
#endif

#define SL_MM_SRAM_END (DT_REG_ADDR(DT_CHOSEN(zephyr_sram)) + DT_REG_SIZE(DT_CHOSEN(zephyr_sram)))

K_KERNEL_STACK_ARRAY_DECLARE(z_interrupt_stacks, CONFIG_MP_MAX_NUM_CPUS, CONFIG_ISR_STACK_SIZE);

static sl_memory_region_t heap_region;

void sli_memory_initialize_heap_region(void)
{
	uintptr_t start = ROUND_UP((uintptr_t)_end, SL_MM_HEAP_ALIGN);
	uintptr_t end = SL_MM_SRAM_END;

	if (CONFIG_SILABS_SISDK_MEMORY_MANAGER_HEAP_SIZE >= 0) {
		end = MIN(end, start + CONFIG_SILABS_SISDK_MEMORY_MANAGER_HEAP_SIZE);
	}
	end = ROUND_DOWN(end, SL_MM_HEAP_ALIGN);

	heap_region.addr = (void *)start;
	heap_region.size = (end > start) ? (end - start) : 0;
}

sl_memory_region_t sl_memory_get_heap_region(void)
{
	return heap_region;
}

sl_memory_region_t sl_memory_get_stack_region(void)
{
	sl_memory_region_t region = {
		.addr = K_KERNEL_STACK_BUFFER(z_interrupt_stacks[0]),
		.size = K_KERNEL_STACK_SIZEOF(z_interrupt_stacks[0]),
	};

	return region;
}

void sli_memory_manager_zephyr_libc_init(void);

static int sl_memory_manager_zephyr_init(void)
{
	if (sl_memory_init() != SL_STATUS_OK) {
		return -ENOMEM;
	}

#if defined(CONFIG_COMMON_LIBC_MALLOC_SISDK)
	sli_memory_manager_zephyr_libc_init();
#endif

	return 0;
}

SYS_INIT(sl_memory_manager_zephyr_init, PRE_KERNEL_1,
	 CONFIG_SILABS_SISDK_MEMORY_MANAGER_INIT_PRIORITY);
