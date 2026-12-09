/*
 * Copyright (c) 2026 Galatanu Marco-Ionut
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define GAMEPAD_INPUT_PRIVATE_DECLARATIONS
#include "gamepad_input.h"

#include "adc.h"
#include "buttons.h"
#include "display.h"
#include "rtos_monitor.h"

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#define DPAD_TOGGLE_BUTTON_A 3
#define DPAD_TOGGLE_BUTTON_B 5
#define DPAD_TOGGLE_BUTTON_MASK (BIT(DPAD_TOGGLE_BUTTON_A) | \
				 BIT(DPAD_TOGGLE_BUTTON_B))
#define DPAD_TOGGLE_HOLD_MS 3000
#define GAMEPAD_INPUT_SAMPLE_INTERVAL_MS 20
#define GAMEPAD_INPUT_THREAD_STACK_SIZE 2048
#define GAMEPAD_INPUT_THREAD_PRIORITY 12
#define GAMEPAD_REPORT_QUEUE_LEN 2

/* Change these two definitions to drive the D-pad from Rx/Ry instead. */
#define DPAD_SOURCE_X_AXIS GAMEPAD_AXIS_X
#define DPAD_SOURCE_Y_AXIS GAMEPAD_AXIS_Y
#define DPAD_AXIS_THRESHOLD 50

static bool self_test_button_was_pressed;
static bool dpad_mode_enabled;
static bool dpad_toggle_latched;
static bool input_thread_started;
static int64_t dpad_toggle_start_ms = -1;

K_MSGQ_DEFINE(gamepad_report_msgq, GAMEPAD_REPORT_SIZE, GAMEPAD_REPORT_QUEUE_LEN, 4);

K_THREAD_DEFINE(gamepad_input_thread_id, GAMEPAD_INPUT_THREAD_STACK_SIZE,
		gamepad_input_thread, NULL, NULL, NULL,
		GAMEPAD_INPUT_THREAD_PRIORITY, 0, SYS_FOREVER_MS);

int gamepad_input_init(void)
{
	int first_error = 0;
	int err;

	err = gamepad_adc_init();
	if (err < 0) {
		first_error = err;
	}

	err = gamepad_buttons_init();
	if ((err < 0) && (first_error == 0)) {
		first_error = err;
	}

	err = gamepad_self_test_button_init();
	if ((err < 0) && (err != -ENODEV) && (first_error == 0)) {
		first_error = err;
	}

	display_show_input_mode(dpad_mode_enabled);

	return first_error;
}

void gamepad_input_start(void)
{
	if (input_thread_started) {
		return;
	}

	input_thread_started = true;
	k_thread_start(gamepad_input_thread_id);
}

void gamepad_input_read_report(uint8_t report[GAMEPAD_REPORT_SIZE])
{
	int8_t axes[GAMEPAD_AXIS_COUNT];

	gamepad_report_clear(report);

	report[GAMEPAD_REPORT_BUTTON_INDEX] =
		buttons_after_dpad_toggle(gamepad_buttons_read());
	gamepad_adc_read_axes(axes);

	if (dpad_mode_enabled) {
		report[GAMEPAD_REPORT_DPAD_INDEX] =
			axes_to_dpad(axes[DPAD_SOURCE_X_AXIS],
				     axes[DPAD_SOURCE_Y_AXIS]);
		axes[DPAD_SOURCE_X_AXIS] = 0;
		axes[DPAD_SOURCE_Y_AXIS] = 0;
	}

	for (size_t axis = 0; axis < GAMEPAD_AXIS_COUNT; axis++) {
		report[GAMEPAD_REPORT_AXIS_INDEX(axis)] = (uint8_t)axes[axis];
	}
}

int gamepad_input_get_report(uint8_t report[GAMEPAD_REPORT_SIZE],
			     k_timeout_t timeout)
{
	return k_msgq_get(&gamepad_report_msgq, report, timeout);
}

void gamepad_input_drop_reports(void)
{
	k_msgq_purge(&gamepad_report_msgq);
}

bool gamepad_input_self_test_triggered(void)
{
	bool pressed = gamepad_self_test_button_pressed();
	bool triggered = pressed && !self_test_button_was_pressed;

	self_test_button_was_pressed = pressed;

	return triggered;
}

static void gamepad_input_thread(void *unused1, void *unused2, void *unused3)
{
	uint8_t report[GAMEPAD_REPORT_SIZE];

	ARG_UNUSED(unused1);
	ARG_UNUSED(unused2);
	ARG_UNUSED(unused3);

	for (;;) {
		const int64_t sample_start_ms = k_uptime_get();

		(void)gamepad_buttons_wait_for_change(
			K_MSEC(GAMEPAD_INPUT_SAMPLE_INTERVAL_MS));

		gamepad_input_read_report(report);
		queue_latest_report(report);
		rtos_monitor_report_deadline(RTOS_MONITOR_DEADLINE_INPUT,
					     k_uptime_get() - sample_start_ms,
					     GAMEPAD_INPUT_SAMPLE_INTERVAL_MS + 5);
	}
}

static uint8_t buttons_after_dpad_toggle(uint8_t buttons)
{
	bool toggle_combo_pressed =
		(buttons & DPAD_TOGGLE_BUTTON_MASK) == DPAD_TOGGLE_BUTTON_MASK;

	if (!toggle_combo_pressed) {
		dpad_toggle_start_ms = -1;
		dpad_toggle_latched = false;
		return buttons;
	}

	if (dpad_toggle_start_ms < 0) {
		dpad_toggle_start_ms = k_uptime_get();
	}

	if (!dpad_toggle_latched &&
	    (k_uptime_get() - dpad_toggle_start_ms >= DPAD_TOGGLE_HOLD_MS)) {
		dpad_mode_enabled = !dpad_mode_enabled;
		dpad_toggle_latched = true;
		display_show_input_mode(dpad_mode_enabled);
	}

	return buttons & ~DPAD_TOGGLE_BUTTON_MASK;
}

static uint8_t axes_to_dpad(int8_t x, int8_t y)
{
	bool left = x <= -DPAD_AXIS_THRESHOLD;
	bool right = x >= DPAD_AXIS_THRESHOLD;
	bool up = y <= -DPAD_AXIS_THRESHOLD;
	bool down = y >= DPAD_AXIS_THRESHOLD;

	if (up && right) {
		return GAMEPAD_DPAD_UP_RIGHT;
	}
	if (right && down) {
		return GAMEPAD_DPAD_DOWN_RIGHT;
	}
	if (down && left) {
		return GAMEPAD_DPAD_DOWN_LEFT;
	}
	if (left && up) {
		return GAMEPAD_DPAD_UP_LEFT;
	}
	if (up) {
		return GAMEPAD_DPAD_UP;
	}
	if (right) {
		return GAMEPAD_DPAD_RIGHT;
	}
	if (down) {
		return GAMEPAD_DPAD_DOWN;
	}
	if (left) {
		return GAMEPAD_DPAD_LEFT;
	}

	return GAMEPAD_DPAD_NEUTRAL;
}

static void queue_latest_report(const uint8_t report[GAMEPAD_REPORT_SIZE])
{
	if (k_msgq_put(&gamepad_report_msgq, report, K_NO_WAIT) == 0) {
		return;
	}

	k_msgq_purge(&gamepad_report_msgq);
	(void)k_msgq_put(&gamepad_report_msgq, report, K_NO_WAIT);
}
