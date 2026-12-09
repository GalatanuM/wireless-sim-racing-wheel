/*
 * Copyright (c) 2026 Galatanu Marco-Ionut
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef GAMEPAD_REPORT_H_
#define GAMEPAD_REPORT_H_

#include <stdint.h>
#include <string.h>

#include <zephyr/sys/util.h>

#define GAMEPAD_BUTTON_COUNT 8
#define GAMEPAD_AXIS_COUNT 6
#define GAMEPAD_BUTTON_MASK ((uint8_t)(BIT(GAMEPAD_BUTTON_COUNT) - 1U))

#define GAMEPAD_REPORT_BUTTON_INDEX 0
#define GAMEPAD_REPORT_AXIS_INDEX(axis) (1 + (axis))
#define GAMEPAD_REPORT_DPAD_INDEX (1 + GAMEPAD_AXIS_COUNT)
#define GAMEPAD_REPORT_SIZE (GAMEPAD_REPORT_DPAD_INDEX + 1)

#define GAMEPAD_AXIS_MIN (-127)
#define GAMEPAD_AXIS_MAX 127
#define GAMEPAD_AXIS_STEP 16

enum gamepad_axis {
	GAMEPAD_AXIS_X = 0,
	GAMEPAD_AXIS_Y,
	GAMEPAD_AXIS_Z,
	GAMEPAD_AXIS_RX,
	GAMEPAD_AXIS_RY,
	GAMEPAD_AXIS_RZ,
};

enum gamepad_dpad_direction {
	GAMEPAD_DPAD_UP = 0,
	GAMEPAD_DPAD_UP_RIGHT,
	GAMEPAD_DPAD_RIGHT,
	GAMEPAD_DPAD_DOWN_RIGHT,
	GAMEPAD_DPAD_DOWN,
	GAMEPAD_DPAD_DOWN_LEFT,
	GAMEPAD_DPAD_LEFT,
	GAMEPAD_DPAD_UP_LEFT,
	GAMEPAD_DPAD_NEUTRAL = 8,
};

static inline void gamepad_report_clear(uint8_t report[GAMEPAD_REPORT_SIZE])
{
	memset(report, 0, GAMEPAD_REPORT_SIZE);
	report[GAMEPAD_REPORT_DPAD_INDEX] = GAMEPAD_DPAD_NEUTRAL;
}

#endif /* GAMEPAD_REPORT_H_ */
