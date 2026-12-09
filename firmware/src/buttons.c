/*
 * Copyright (c) 2026 Galatanu Marco-Ionut
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define GAMEPAD_BUTTONS_PRIVATE_DECLARATIONS
#include "buttons.h"

#include "gamepad_report.h"

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>

#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#define WHEEL_BUTTONS_NODE DT_NODELABEL(wheel_buttons)
#define SELF_TEST_BUTTON_NODE DT_ALIAS(sw0)

#if !DT_NODE_EXISTS(WHEEL_BUTTONS_NODE)
#error "Wheel button GPIOs must be defined in devicetree"
#endif

static bool buttons_ready;
static struct gpio_callback gamepad_button_callbacks[GAMEPAD_BUTTON_COUNT];
K_EVENT_DEFINE(gamepad_button_events);

static const struct gpio_dt_spec gamepad_button_gpios[GAMEPAD_BUTTON_COUNT] = {
	GPIO_DT_SPEC_GET(DT_NODELABEL(wheel_button_0), gpios),
	GPIO_DT_SPEC_GET(DT_NODELABEL(wheel_button_1), gpios),
	GPIO_DT_SPEC_GET(DT_NODELABEL(wheel_button_2), gpios),
	GPIO_DT_SPEC_GET(DT_NODELABEL(wheel_button_3), gpios),
	GPIO_DT_SPEC_GET(DT_NODELABEL(wheel_button_4), gpios),
	GPIO_DT_SPEC_GET(DT_NODELABEL(wheel_button_5), gpios),
	GPIO_DT_SPEC_GET(DT_NODELABEL(wheel_button_6), gpios),
	GPIO_DT_SPEC_GET(DT_NODELABEL(wheel_button_7), gpios),
};

#if DT_NODE_HAS_STATUS_OKAY(SELF_TEST_BUTTON_NODE)
static const struct gpio_dt_spec self_test_button =
	GPIO_DT_SPEC_GET(SELF_TEST_BUTTON_NODE, gpios);
static bool self_test_button_ready;
#endif

int gamepad_buttons_init(void)
{
	buttons_ready = false;

	for (size_t i = 0; i < ARRAY_SIZE(gamepad_button_gpios); i++) {
		const struct gpio_dt_spec *button = &gamepad_button_gpios[i];
		int err;

		if (!gpio_is_ready_dt(button)) {
			return -ENODEV;
		}

		err = gpio_pin_configure_dt(button, GPIO_INPUT);
		if (err < 0) {
			return err;
		}

		gpio_init_callback(&gamepad_button_callbacks[i],
				   gamepad_button_isr, BIT(button->pin));

		err = gpio_add_callback(button->port,
					&gamepad_button_callbacks[i]);
		if (err < 0) {
			return err;
		}

		err = gpio_pin_interrupt_configure_dt(button, GPIO_INT_EDGE_BOTH);
		if (err < 0) {
			return err;
		}
	}

	buttons_ready = true;

	return 0;
}

uint32_t gamepad_buttons_wait_for_change(k_timeout_t timeout)
{
	return k_event_wait(&gamepad_button_events, GAMEPAD_BUTTON_EVENT_CHANGED,
			    true, timeout);
}

uint8_t gamepad_buttons_read(void)
{
	uint8_t buttons = 0;

	if (!buttons_ready) {
		return 0;
	}

	for (size_t i = 0; i < ARRAY_SIZE(gamepad_button_gpios); i++) {
		int pressed = gpio_pin_get_dt(&gamepad_button_gpios[i]);

		if (pressed > 0) {
			buttons |= BIT(i);
		}
	}

	return buttons;
}

#if DT_NODE_HAS_STATUS_OKAY(SELF_TEST_BUTTON_NODE)

int gamepad_self_test_button_init(void)
{
	int err;

	self_test_button_ready = false;

	if (!gpio_is_ready_dt(&self_test_button)) {
		return -ENODEV;
	}

	err = gpio_pin_configure_dt(&self_test_button, GPIO_INPUT);
	if (err < 0) {
		return err;
	}

	self_test_button_ready = true;

	return 0;
}

bool gamepad_self_test_button_pressed(void)
{
	int pressed;

	if (!self_test_button_ready) {
		return false;
	}

	pressed = gpio_pin_get_dt(&self_test_button);
	if (pressed < 0) {
		return false;
	}

	return pressed > 0;
}

#else

int gamepad_self_test_button_init(void)
{
	return -ENODEV;
}

bool gamepad_self_test_button_pressed(void)
{
	return false;
}

#endif

static void gamepad_button_isr(const struct device *port,
			       struct gpio_callback *callback, uint32_t pins)
{
	ARG_UNUSED(port);
	ARG_UNUSED(callback);
	ARG_UNUSED(pins);

	k_event_post(&gamepad_button_events, GAMEPAD_BUTTON_EVENT_CHANGED);
}
