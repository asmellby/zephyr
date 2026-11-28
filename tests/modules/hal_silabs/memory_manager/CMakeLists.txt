# Copyright (c) 2026 Silicon Laboratories Inc.
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(silabs_memory_manager)

target_sources(app PRIVATE src/main.c src/api.c)
target_sources_ifdef(CONFIG_SILABS_SISDK_MEMORY_MANAGER_FULL app PRIVATE
  src/full.c
  src/libc.c
  src/latency.c
)
target_sources_ifdef(CONFIG_SILABS_SISDK_MEMORY_MANAGER_RETENTION app PRIVATE src/retention.c)
target_sources_ifdef(CONFIG_USERSPACE app PRIVATE src/user.c)
target_sources_ifdef(CONFIG_PM app PRIVATE src/em2.c)
target_sources_ifdef(CONFIG_TEST_MM_NO_RETENTION app PRIVATE src/no_retention.c)

# The bookkeeping tests read the block metadata of the heap.
target_include_directories(app PRIVATE
  ${ZEPHYR_HAL_SILABS_MODULE_DIR}/simplicity_sdk/platform/service/memory_manager/config
  ${ZEPHYR_HAL_SILABS_MODULE_DIR}/simplicity_sdk/platform/service/memory_manager/src
)
