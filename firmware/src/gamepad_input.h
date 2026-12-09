/*
 * Copyright (c) 2026 Galatanu Marco-Ionut
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef GAMEPAD_INPUT_H_
#define GAMEPAD_INPUT_H_

#include <stdbool.h>
#include <stdint.h>

#include <zephyr/kernel.h>

#include "gamepad_report.h"

int gamepad_input_init(void);
void gamepad_input_start(void);
void gamepad_input_read_report(uint8_t report[GAMEPAD_REPORT_SIZE]);
int gamepad_input_get_report(uint8_t report[GAMEPAD_REPORT_SIZE],
			     k_timeout_t timeout);
void gamepad_input_drop_reports(void);
bool gamepad_input_self_test_triggered(void);

#ifdef GAMEPAD_INPUT_PRIVATE_DECLARATIONS
static void gamepad_input_thread(void *unused1, void *unused2, void *unused3);
static uint8_t buttons_after_dpad_toggle(uint8_t buttons);
static uint8_t axes_to_dpad(int8_t x, int8_t y);
static void queue_latest_report(const uint8_t report[GAMEPAD_REPORT_SIZE]);
#endif

#endif /* GAMEPAD_INPUT_H_ */
