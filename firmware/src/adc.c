/*
 * Copyright (c) 2026 Galatanu Marco-Ionut
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define GAMEPAD_ADC_PRIVATE_DECLARATIONS
#include "adc.h"

#include "display.h"

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>

#include <zephyr/devicetree.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/sys/util.h>

#define GAMEPAD_ADC_NODE DT_PATH(zephyr_user)
#define GAMEPAD_ADC_FILTER_DIVISOR 4
#define GAMEPAD_AXIS_DEADBAND 2
#define GAMEPAD_AXIS_CENTER_DEADZONE 5
#define DUAL_CLUTCH_SCALE 255
#define DUAL_CLUTCH_PADDLES_INVERTED true
#define GAMEPAD_ADC_NO_AXIS UINT8_MAX

#if !DT_NODE_EXISTS(GAMEPAD_ADC_NODE) || \
	!DT_NODE_HAS_PROP(GAMEPAD_ADC_NODE, io_channels)
#error "Gamepad ADC channels must be defined in /zephyr,user io-channels"
#endif

enum gamepad_adc_input {
	GAMEPAD_ADC_INPUT_X = 0,
	GAMEPAD_ADC_INPUT_Y,
	GAMEPAD_ADC_INPUT_BITE,
	GAMEPAD_ADC_INPUT_RX,
	GAMEPAD_ADC_INPUT_RY,
	GAMEPAD_ADC_INPUT_RZ,
	GAMEPAD_ADC_INPUT_CLUTCH_A,
	GAMEPAD_ADC_INPUT_CLUTCH_B,
	GAMEPAD_ADC_INPUT_COUNT,
};

static bool adc_ready;
static bool adc_filter_initialized[GAMEPAD_ADC_INPUT_COUNT];
static int32_t adc_filtered_raw[GAMEPAD_ADC_INPUT_COUNT];
static int8_t axis_output_values[GAMEPAD_AXIS_COUNT];

static const struct adc_dt_spec gamepad_adc_channels[GAMEPAD_ADC_INPUT_COUNT] = {
	ADC_DT_SPEC_GET_BY_NAME(GAMEPAD_ADC_NODE, x),
	ADC_DT_SPEC_GET_BY_NAME(GAMEPAD_ADC_NODE, y),
	ADC_DT_SPEC_GET_BY_NAME(GAMEPAD_ADC_NODE, bite),
	ADC_DT_SPEC_GET_BY_NAME(GAMEPAD_ADC_NODE, rx),
	ADC_DT_SPEC_GET_BY_NAME(GAMEPAD_ADC_NODE, ry),
	ADC_DT_SPEC_GET_BY_NAME(GAMEPAD_ADC_NODE, rz),
	ADC_DT_SPEC_GET_BY_NAME(GAMEPAD_ADC_NODE, clutch_a),
	ADC_DT_SPEC_GET_BY_NAME(GAMEPAD_ADC_NODE, clutch_b),
};

static const uint8_t gamepad_adc_axes[GAMEPAD_ADC_INPUT_COUNT] = {
	GAMEPAD_AXIS_X,
	GAMEPAD_AXIS_Y,
	GAMEPAD_ADC_NO_AXIS,
	GAMEPAD_AXIS_RX,
	GAMEPAD_AXIS_RY,
	GAMEPAD_AXIS_RZ,
	GAMEPAD_ADC_NO_AXIS,
	GAMEPAD_ADC_NO_AXIS,
};

int gamepad_adc_init(void)
{
	adc_ready = false;

	for (size_t i = 0; i < ARRAY_SIZE(gamepad_adc_channels); i++) {
		const struct adc_dt_spec *channel = &gamepad_adc_channels[i];
		int err;

		if (!adc_is_ready_dt(channel)) {
			return -ENODEV;
		}

		err = adc_channel_setup_dt(channel);
		if (err < 0) {
			return err;
		}
	}

	adc_ready = true;

	return 0;
}

void gamepad_adc_read_axes(int8_t axes[GAMEPAD_AXIS_COUNT])
{
	uint8_t bite = DUAL_CLUTCH_SCALE / 2;
	uint8_t clutch_a = 0U;
	uint8_t clutch_b = 0U;

	for (size_t i = 0; i < GAMEPAD_AXIS_COUNT; i++) {
		axes[i] = 0;
	}

	if (!adc_ready) {
		return;
	}

	for (size_t i = 0; i < ARRAY_SIZE(gamepad_adc_channels); i++) {
		const struct adc_dt_spec *channel = &gamepad_adc_channels[i];
		const uint8_t axis = gamepad_adc_axes[i];
		int32_t raw;
		int err;
		int8_t axis_value;

		err = read_adc_filtered_raw(i, &raw);
		if (err < 0) {
			continue;
		}

		if (i == GAMEPAD_ADC_INPUT_BITE) {
			bite = adc_raw_to_bite_value(channel, raw);
			display_show_bite_point(bite_value_to_percent(bite));
			continue;
		}

		if (i == GAMEPAD_ADC_INPUT_CLUTCH_A) {
			clutch_a = adc_raw_to_clutch_value(channel, raw);
			continue;
		}

		if (i == GAMEPAD_ADC_INPUT_CLUTCH_B) {
			clutch_b = adc_raw_to_clutch_value(channel, raw);
			continue;
		}

		if (axis == GAMEPAD_ADC_NO_AXIS) {
			continue;
		}

		axis_value = adc_raw_to_hid_axis(channel, raw);

		if (axis_is_inverted(axis)) {
			axis_value = -axis_value;
		}
		axis_value = apply_axis_center_deadzone(axis, axis_value);
		axis_value = apply_axis_deadband(axis, axis_value);

		axes[axis] = axis_value;
	}

	axes[GAMEPAD_AXIS_Z] =
		apply_axis_deadband(GAMEPAD_AXIS_Z,
				    dual_clutch_to_hid_axis(clutch_a, clutch_b,
							    bite));
}

static uint8_t adc_raw_to_u8(const struct adc_dt_spec *spec, int32_t raw)
{
	const int32_t max_raw = BIT(spec->resolution) - 1;
	int32_t value;

	if (max_raw <= 0) {
		return 0U;
	}

	raw = CLAMP(raw, 0, max_raw);
	value = (raw * DUAL_CLUTCH_SCALE + (max_raw / 2)) / max_raw;

	return (uint8_t)CLAMP(value, 0, DUAL_CLUTCH_SCALE);
}

static int8_t u8_to_hid_axis(uint8_t value)
{
	const int32_t axis_range = GAMEPAD_AXIS_MAX - GAMEPAD_AXIS_MIN;
	int32_t axis = GAMEPAD_AXIS_MIN +
		       ((value * axis_range + (DUAL_CLUTCH_SCALE / 2)) /
			DUAL_CLUTCH_SCALE);

	return (int8_t)CLAMP(axis, GAMEPAD_AXIS_MIN, GAMEPAD_AXIS_MAX);
}

static int8_t adc_raw_to_hid_axis(const struct adc_dt_spec *spec, int32_t raw)
{
	return u8_to_hid_axis(adc_raw_to_u8(spec, raw));
}

static int32_t filter_adc_raw(size_t index, int32_t raw)
{
	if (!adc_filter_initialized[index]) {
		adc_filtered_raw[index] = raw;
		adc_filter_initialized[index] = true;
		return raw;
	}

	adc_filtered_raw[index] +=
		(raw - adc_filtered_raw[index]) / GAMEPAD_ADC_FILTER_DIVISOR;

	return adc_filtered_raw[index];
}

static int8_t apply_axis_deadband(size_t index, int8_t value)
{
	int diff = value - axis_output_values[index];

	if (diff < 0) {
		diff = -diff;
	}

	if (diff < GAMEPAD_AXIS_DEADBAND) {
		return axis_output_values[index];
	}

	axis_output_values[index] = value;
	return value;
}

static bool axis_has_center_deadzone(uint8_t axis)
{
	return axis == GAMEPAD_AXIS_X || axis == GAMEPAD_AXIS_Y ||
	       axis == GAMEPAD_AXIS_RX || axis == GAMEPAD_AXIS_RY;
}

static int8_t apply_axis_center_deadzone(uint8_t axis, int8_t value)
{
	if (!axis_has_center_deadzone(axis)) {
		return value;
	}

	if ((value >= -GAMEPAD_AXIS_CENTER_DEADZONE) &&
	    (value <= GAMEPAD_AXIS_CENTER_DEADZONE)) {
		return 0;
	}

	return value;
}

static bool axis_is_inverted(uint8_t axis)
{
	return axis == GAMEPAD_AXIS_RX || axis == GAMEPAD_AXIS_RZ;
}

static int read_adc_filtered_raw(size_t input, int32_t *filtered_raw)
{
	const struct adc_dt_spec *channel = &gamepad_adc_channels[input];
	int16_t raw = 0;
	struct adc_sequence sequence = {
		.buffer = &raw,
		.buffer_size = sizeof(raw),
	};
	int err;

	err = adc_sequence_init_dt(channel, &sequence);
	if (err < 0) {
		return err;
	}

	err = adc_read_dt(channel, &sequence);
	if (err < 0) {
		return err;
	}

	*filtered_raw = filter_adc_raw(input, raw);
	return 0;
}

static uint8_t adc_raw_to_clutch_value(const struct adc_dt_spec *spec,
				       int32_t raw)
{
	uint8_t value = adc_raw_to_u8(spec, raw);

	if (DUAL_CLUTCH_PADDLES_INVERTED) {
		value = DUAL_CLUTCH_SCALE - value;
	}

	return value;
}

static uint8_t adc_raw_to_bite_value(const struct adc_dt_spec *spec,
				     int32_t raw)
{
	return DUAL_CLUTCH_SCALE - adc_raw_to_u8(spec, raw);
}

static uint8_t bite_value_to_percent(uint8_t bite)
{
	return (uint8_t)(((uint32_t)bite * 100U + (DUAL_CLUTCH_SCALE / 2)) /
			 DUAL_CLUTCH_SCALE);
}

static int8_t dual_clutch_to_hid_axis(uint8_t clutch_a, uint8_t clutch_b,
				      uint8_t bite)
{
	const int32_t combined =
		(clutch_a * bite +
		 clutch_b * (DUAL_CLUTCH_SCALE - bite) +
		 (DUAL_CLUTCH_SCALE / 2)) /
		DUAL_CLUTCH_SCALE;

	return u8_to_hid_axis((uint8_t)CLAMP(combined, 0, DUAL_CLUTCH_SCALE));
}
