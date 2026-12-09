/*
 * Copyright (c) 2026 Galatanu Marco-Ionut
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef TELEMETRY_H_
#define TELEMETRY_H_

#include <stdbool.h>

#ifdef TELEMETRY_PRIVATE_DECLARATIONS
#include <stdint.h>
#include <zephyr/types.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>

struct telemetry_dashboard_sample;
#endif

void telemetry_start(void);
bool telemetry_is_connected(void);
void telemetry_clear_connected(void);

#ifdef TELEMETRY_PRIVATE_DECLARATIONS
static void telemetry_thread(void *unused1, void *unused2, void *unused3);
static ssize_t write_dashboard(struct bt_conn *conn,
			       const struct bt_gatt_attr *attr,
			       const void *buf, uint16_t len, uint16_t offset,
			       uint8_t flags);
static void queue_dashboard_sample(const struct telemetry_dashboard_sample *sample);
#endif

#endif /* TELEMETRY_H_ */
