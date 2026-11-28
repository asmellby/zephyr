/*
 * Copyright (c) 2026 Silicon Laboratories Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Zephyr interface of the SiSDK Memory Manager heap.
 */

#ifndef SL_MEMORY_MANAGER_ZEPHYR_H
#define SL_MEMORY_MANAGER_ZEPHYR_H

#include <stddef.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/sys_heap.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(CONFIG_SILABS_SISDK_MEMORY_MANAGER_LIBC)

#if defined(CONFIG_USERSPACE)
/**
 * Memory partition that holds the Memory Manager heap. Add it to the memory
 * domain of each user thread that calls malloc().
 */
extern struct k_mem_partition sl_memory_heap_partition;
#endif

/* System calls behind the libc malloc family. */
__syscall void *z_sl_memory_libc_alloc(size_t align, size_t size);
__syscall void *z_sl_memory_libc_realloc(void *ptr, size_t size);
__syscall void z_sl_memory_libc_free(void *ptr);
__syscall int z_sl_memory_libc_stats(struct sys_memory_stats *stats);
__syscall size_t z_sl_memory_libc_usable_size(void *ptr);

#include <zephyr/syscalls/sl_memory_manager_zephyr.h>

#endif /* CONFIG_SILABS_SISDK_MEMORY_MANAGER_LIBC */

#ifdef __cplusplus
}
#endif

#endif /* SL_MEMORY_MANAGER_ZEPHYR_H */
