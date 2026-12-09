/*
 * Copyright (c) 2026 Galatanu Marco-Ionut
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef GAMEPAD_ADC_H_
#define GAMEPAD_ADC_H_

#ifdef GAMEPAD_ADC_PRIVATE_DECLARATIONS
#include <stdbool.h>
#include <stddef.h>
#include <zephyr/drivers/adc.h>
#endif

#include <stdint.h>

#include "gamepad_report.h"

int gamepad_adc_init(void);
void gamepad_adc_read_axes(int8_t axes[GAMEPAD_AXIS_COUNT]);

#ifdef GAMEPAD_ADC_PRIVATE_DECLARATIONS
static uint8_t adc_raw_to_u8(const struct adc_dt_spec *spec, int32_t raw);
static int8_t u8_to_hid_axis(uint8_t value);
static int8_t adc_raw_to_hid_axis(const struct adc_dt_spec *spec, int32_t raw);
static int32_t filter_adc_raw(size_t index, int32_t raw);
static int8_t apply_axis_deadband(size_t index, int8_t value);
static bool axis_has_center_deadzone(uint8_t axis);
static int8_t apply_axis_center_deadzone(uint8_t axis, int8_t value);
static bool axis_is_inverted(uint8_t axis);
static int read_adc_filtered_raw(size_t input, int32_t *filtered_raw);
static uint8_t adc_raw_to_clutch_value(const struct adc_dt_spec *spec,
				       int32_t raw);
static uint8_t adc_raw_to_bite_value(const struct adc_dt_spec *spec,
				     int32_t raw);
static uint8_t bite_value_to_percent(uint8_t bite);
static int8_t dual_clutch_to_hid_axis(uint8_t clutch_a, uint8_t clutch_b,
				      uint8_t bite);
#endif

#endif /* GAMEPAD_ADC_H_ */
