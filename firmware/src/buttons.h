/*
 * Copyright (c) 2026 Galatanu Marco-Ionut
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef GAMEPAD_BUTTONS_H_
#define GAMEPAD_BUTTONS_H_

#include <stdbool.h>
#include <stdint.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#define GAMEPAD_BUTTON_EVENT_CHANGED BIT(0)

#ifdef GAMEPAD_BUTTONS_PRIVATE_DECLARATIONS
struct device;
struct gpio_callback;
#endif

int gamepad_buttons_init(void);
uint32_t gamepad_buttons_wait_for_change(k_timeout_t timeout);
uint8_t gamepad_buttons_read(void);

int gamepad_self_test_button_init(void);
bool gamepad_self_test_button_pressed(void);

#ifdef GAMEPAD_BUTTONS_PRIVATE_DECLARATIONS
static void gamepad_button_isr(const struct device *port,
			       struct gpio_callback *callback, uint32_t pins);
#endif

#endif /* GAMEPAD_BUTTONS_H_ */
