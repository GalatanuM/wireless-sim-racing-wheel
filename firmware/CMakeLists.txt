# Copyright (c) 2026 Galatanu Marco-Ionut
#
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(wireless_sim_racing_wheel)

target_sources(app PRIVATE
  src/main.c
  src/hog.c
  src/display.c
  src/adc.c
  src/buttons.c
  src/gamepad_input.c
  src/telemetry.c
  )

target_sources_ifdef(CONFIG_RTOS_MONITOR app PRIVATE
  src/rtos_monitor.c
  )

target_sources_ifdef(CONFIG_RTOS_DEMO app PRIVATE
  src/rtos_demo.c
  )
