/*
 * Copyright (c) 2026 Silicon Laboratories Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * C library malloc family on the SiSDK Memory Manager heap, for the common
 * libc and for newlib. The Memory Manager runs in privileged mode only, so
 * user threads reach it through system calls.
 */

#include <errno.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/internal/syscall_handler.h>
#include <zephyr/sys/math_extras.h>
#include <zephyr/sys/util.h>
#if defined(CONFIG_COMMON_LIBC_MALLOC_SISDK)
#include <sys_malloc.h>
#endif

#include <sl_memory_manager.h>
#include <sli_memory_manager.h>
#include <sl_memory_manager_zephyr.h>

#define SL_MM_LIBC_ALIGN_MAX SL_MEMORY_BLOCK_ALIGN_512_BYTES

#if defined(CONFIG_USERSPACE)
struct k_mem_partition sl_memory_heap_partition;
#endif

void *z_impl_z_sl_memory_libc_alloc(size_t align, size_t size)
{
	void *block = NULL;

	if ((size == 0) || (align > SL_MM_LIBC_ALIGN_MAX) || !IS_POWER_OF_TWO(align)) {
		return NULL;
	}

	if (sl_memory_alloc_advanced(size, align, BLOCK_TYPE_LONG_TERM, &block) != SL_STATUS_OK) {
		return NULL;
	}

	return block;
}

void *z_impl_z_sl_memory_libc_realloc(void *ptr, size_t size)
{
	void *block = NULL;

	if (sl_memory_realloc(ptr, size, &block) != SL_STATUS_OK) {
		return NULL;
	}

	return block;
}

void z_impl_z_sl_memory_libc_free(void *ptr)
{
	if (ptr != NULL) {
		(void)sl_memory_free(ptr);
	}
}

int z_impl_z_sl_memory_libc_stats(struct sys_memory_stats *stats)
{
	sl_memory_heap_info_t info;

	if (stats == NULL) {
		return -EINVAL;
	}

	if (sl_memory_get_heap_info(&info) != SL_STATUS_OK) {
		return -EIO;
	}

	stats->free_bytes = info.free_size;
	stats->allocated_bytes = info.used_size;
	stats->max_allocated_bytes = sl_memory_get_heap_high_watermark();

	return 0;
}

size_t z_impl_z_sl_memory_libc_usable_size(void *ptr)
{
	return (ptr != NULL) ? sli_memory_get_block_length(ptr) : 0;
}

#if defined(CONFIG_USERSPACE)
static bool sl_mm_libc_ptr_valid(const void *ptr)
{
	sl_memory_region_t heap = sl_memory_get_heap_region();
	uintptr_t addr = (uintptr_t)ptr;
	uintptr_t start = (uintptr_t)heap.addr;

	return (ptr == NULL) || ((addr >= start) && (addr < (start + heap.size)));
}

static inline void *z_vrfy_z_sl_memory_libc_alloc(size_t align, size_t size)
{
	return z_impl_z_sl_memory_libc_alloc(align, size);
}
#include <zephyr/syscalls/z_sl_memory_libc_alloc_mrsh.c>

static inline void *z_vrfy_z_sl_memory_libc_realloc(void *ptr, size_t size)
{
	K_OOPS(K_SYSCALL_VERIFY_MSG(sl_mm_libc_ptr_valid(ptr), "pointer outside the heap"));
	return z_impl_z_sl_memory_libc_realloc(ptr, size);
}
#include <zephyr/syscalls/z_sl_memory_libc_realloc_mrsh.c>

static inline void z_vrfy_z_sl_memory_libc_free(void *ptr)
{
	K_OOPS(K_SYSCALL_VERIFY_MSG(sl_mm_libc_ptr_valid(ptr), "pointer outside the heap"));
	z_impl_z_sl_memory_libc_free(ptr);
}
#include <zephyr/syscalls/z_sl_memory_libc_free_mrsh.c>

static inline int z_vrfy_z_sl_memory_libc_stats(struct sys_memory_stats *stats)
{
	K_OOPS(K_SYSCALL_MEMORY_WRITE(stats, sizeof(*stats)));
	return z_impl_z_sl_memory_libc_stats(stats);
}
#include <zephyr/syscalls/z_sl_memory_libc_stats_mrsh.c>

static inline size_t z_vrfy_z_sl_memory_libc_usable_size(void *ptr)
{
	K_OOPS(K_SYSCALL_VERIFY_MSG(sl_mm_libc_ptr_valid(ptr), "pointer outside the heap"));
	return z_impl_z_sl_memory_libc_usable_size(ptr);
}
#include <zephyr/syscalls/z_sl_memory_libc_usable_size_mrsh.c>

#endif /* CONFIG_USERSPACE */

void sli_memory_manager_zephyr_libc_init(void)
{
#if defined(CONFIG_USERSPACE)
	sl_memory_region_t heap = sl_memory_get_heap_region();

	sl_memory_heap_partition.start = (uintptr_t)heap.addr;
	sl_memory_heap_partition.size = heap.size;
	sl_memory_heap_partition.attr = K_MEM_PARTITION_P_RW_U_RW;
#endif
}

#if defined(CONFIG_COMMON_LIBC_MALLOC_SISDK)

void *aligned_alloc(size_t align, size_t size)
{
	void *ret = z_sl_memory_libc_alloc(align, size);

	if ((ret == NULL) && (size != 0)) {
		errno = ENOMEM;
	}

	return ret;
}

void *malloc(size_t size)
{
	return aligned_alloc(__alignof__(z_max_align_t), size);
}

void *realloc(void *ptr, size_t size)
{
	void *ret = z_sl_memory_libc_realloc(ptr, size);

	if ((ret == NULL) && (size != 0)) {
		errno = ENOMEM;
	}

	return ret;
}

void free(void *ptr)
{
	z_sl_memory_libc_free(ptr);
}

int malloc_runtime_stats_get(struct sys_memory_stats *stats)
{
	return z_sl_memory_libc_stats(stats);
}

#endif /* CONFIG_COMMON_LIBC_MALLOC_SISDK */

#if defined(CONFIG_SILABS_SISDK_MEMORY_MANAGER_NEWLIB)
/*
 * newlib: the link wraps the reentrant allocator functions. Each other newlib
 * allocator function (malloc, aligned_alloc, memalign, valloc, reallocf and
 * others) calls one of these, so none reaches the newlib allocator.
 */
#include <reent.h>

/* errno is the Zephyr errno of the thread (__errno() in libc-hooks.c). */
static void set_enomem(struct _reent *r)
{
	r->_errno = ENOMEM;
	errno = ENOMEM;
}

void *__wrap__malloc_r(struct _reent *r, size_t size)
{
	void *ret = z_sl_memory_libc_alloc(__alignof__(max_align_t), size);

	if ((ret == NULL) && (size != 0)) {
		set_enomem(r);
	}

	return ret;
}

void *__wrap__memalign_r(struct _reent *r, size_t align, size_t size)
{
	void *ret = z_sl_memory_libc_alloc(align, size);

	if ((ret == NULL) && (size != 0)) {
		set_enomem(r);
	}

	return ret;
}

void *__wrap__calloc_r(struct _reent *r, size_t count, size_t size)
{
	size_t total;
	void *ret;

	if (size_mul_overflow(count, size, &total)) {
		set_enomem(r);
		return NULL;
	}

	ret = __wrap__malloc_r(r, total);
	if (ret != NULL) {
		memset(ret, 0, total);
	}

	return ret;
}

void *__wrap__realloc_r(struct _reent *r, void *ptr, size_t size)
{
	void *ret = z_sl_memory_libc_realloc(ptr, size);

	if ((ret == NULL) && (size != 0)) {
		set_enomem(r);
	}

	return ret;
}

void __wrap__free_r(struct _reent *r, void *ptr)
{
	ARG_UNUSED(r);
	z_sl_memory_libc_free(ptr);
}

size_t __wrap__malloc_usable_size_r(struct _reent *r, void *ptr)
{
	ARG_UNUSED(r);
	return z_sl_memory_libc_usable_size(ptr);
}

/* The newlib heap gets no memory: all memory is in the Memory Manager heap. */
void *_sbrk(intptr_t count)
{
	ARG_UNUSED(count);
	errno = ENOMEM;
	return (void *)-1;
}
#endif /* CONFIG_SILABS_SISDK_MEMORY_MANAGER_NEWLIB */
