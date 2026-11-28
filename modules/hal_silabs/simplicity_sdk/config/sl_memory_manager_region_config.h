/*
 * Copyright (c) 2026 Silicon Laboratories Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef SL_MEMORY_MANAGER_REGION_CONFIG_H
#define SL_MEMORY_MANAGER_REGION_CONFIG_H

/* Zephyr owns the stacks. The Memory Manager reports the interrupt stack. */
#define SL_STACK_SIZE CONFIG_ISR_STACK_SIZE

#endif /* SL_MEMORY_MANAGER_REGION_CONFIG_H */
