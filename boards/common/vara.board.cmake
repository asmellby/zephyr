# Copyright The Zephyr Project Contributors
# SPDX-License-Identifier: Apache-2.0

# Board support for the vara SoC emulator.
#
# The vara board is resolved in this order, first match wins:
# - VARA_BOARD, given as a vara board name or a path to a board .toml file
# - <app>/boards/<board target>.vara.toml or <app>/boards/<board>.vara.toml
# - <board dir>/support/<board target>.vara.toml or <board dir>/support/<board>.vara.toml
# - the Zephyr board name, which selects a board built into vara
#
# The board is put in the vara harness VARA_HARNESS, a harness of one board
# such as xg24_rb4186c_loopback (the wires the driver tests expect between
# pins of the expansion header) or a path to a harness .toml file. Without
# VARA_HARNESS, the harness is <board>_loopback when vara has one. Set
# VARA_HARNESS to "none" for the board alone.

list(APPEND SUPPORTED_EMU_PLATFORMS vara)

zephyr_get(VARA_BOARD)
if(NOT VARA_BOARD)
  foreach(dir ${APPLICATION_SOURCE_DIR}/boards ${BOARD_DIR}/support)
    foreach(name ${NORMALIZED_BOARD_TARGET} ${BOARD})
      if(EXISTS ${dir}/${name}.vara.toml)
        set(VARA_BOARD ${dir}/${name}.vara.toml)
        break()
      endif()
    endforeach()
    if(VARA_BOARD)
      break()
    endif()
  endforeach()
endif()
if(NOT VARA_BOARD)
  set(VARA_BOARD ${BOARD})
endif()
message(STATUS "vara board: ${VARA_BOARD}")

zephyr_get(VARA_HARNESS)
if(NOT VARA_HARNESS)
  find_program(VARA vara)
  if(NOT VARA STREQUAL VARA-NOTFOUND)
    execute_process(COMMAND ${VARA} boards
      OUTPUT_VARIABLE vara_boards_out ERROR_QUIET RESULT_VARIABLE vara_boards_result
      )
    string(REGEX REPLACE ".*harnesses \\(--harness\\):\n" "" vara_harnesses "${vara_boards_out}")
    string(REPLACE "\n" ";" vara_harnesses "${vara_harnesses}")
    if(vara_boards_result EQUAL 0 AND "${BOARD}_loopback" IN_LIST vara_harnesses)
      set(VARA_HARNESS ${BOARD}_loopback)
    endif()
  endif()
endif()
if(VARA_HARNESS STREQUAL "none")
  set(VARA_HARNESS)
endif()
if(VARA_HARNESS)
  message(STATUS "vara harness: ${VARA_HARNESS}")
  board_runner_args(vara "--vara-harness=${VARA_HARNESS}")
endif()

board_set_sim_runner_ifnset(vara)
board_runner_args(vara "--vara-board=${VARA_BOARD}")
board_finalize_runner_args(vara)
