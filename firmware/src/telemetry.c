/*
 * Copyright (c) 2026 Galatanu Marco-Ionut
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define TELEMETRY_PRIVATE_DECLARATIONS
#include "telemetry.h"

#include "display.h"
#include "rtos_monitor.h"

#include <stdbool.h>
#include <zephyr/bluetooth/att.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/util.h>

#define TELEMETRY_SERVICE_UUID_VAL \
	BT_UUID_128_ENCODE(0x7f1c0000, 0x7d5a, 0x4f2f, 0x9b80, 0x4b772f0aef00)
#define TELEMETRY_DASHBOARD_UUID_VAL \
	BT_UUID_128_ENCODE(0x7f1c0003, 0x7d5a, 0x4f2f, 0x9b80, 0x4b772f0aef00)
#define TELEMETRY_DASHBOARD_LEGACY_LEN 5U
#define TELEMETRY_THREAD_STACK_SIZE 1024
#define TELEMETRY_THREAD_PRIORITY 14
#define TELEMETRY_DASHBOARD_QUEUE_LEN 2

struct telemetry_dashboard_sample {
	uint16_t rpm;
	uint16_t speed;
	int8_t gear;
	uint16_t max_rpm;
	uint16_t redline_rpm;
} __packed;

static struct bt_uuid_128 telemetry_service_uuid =
	BT_UUID_INIT_128(TELEMETRY_SERVICE_UUID_VAL);
static struct bt_uuid_128 telemetry_dashboard_uuid =
	BT_UUID_INIT_128(TELEMETRY_DASHBOARD_UUID_VAL);

static bool telemetry_thread_started;
static atomic_t telemetry_connected = ATOMIC_INIT(0);

K_MSGQ_DEFINE(telemetry_dashboard_msgq,
	      sizeof(struct telemetry_dashboard_sample),
	      TELEMETRY_DASHBOARD_QUEUE_LEN, 4);

K_THREAD_DEFINE(telemetry_thread_id, TELEMETRY_THREAD_STACK_SIZE,
		telemetry_thread, NULL, NULL, NULL,
		TELEMETRY_THREAD_PRIORITY, 0, SYS_FOREVER_MS);

void telemetry_start(void)
{
	if (telemetry_thread_started) {
		return;
	}

	telemetry_thread_started = true;
	k_thread_start(telemetry_thread_id);
}

bool telemetry_is_connected(void)
{
	return atomic_get(&telemetry_connected) != 0;
}

void telemetry_clear_connected(void)
{
	atomic_clear(&telemetry_connected);
}

static void telemetry_thread(void *unused1, void *unused2, void *unused3)
{
	struct telemetry_dashboard_sample sample;

	ARG_UNUSED(unused1);
	ARG_UNUSED(unused2);
	ARG_UNUSED(unused3);

	for (;;) {
		if (k_msgq_get(&telemetry_dashboard_msgq, &sample, K_FOREVER) != 0) {
			continue;
		}

		const int64_t update_start_ms = k_uptime_get();

		display_show_dashboard(sample.rpm, sample.speed, sample.gear,
				       sample.max_rpm, sample.redline_rpm);
		rtos_monitor_report_deadline(RTOS_MONITOR_DEADLINE_TELEMETRY,
					     k_uptime_get() - update_start_ms,
					     10);
	}
}

static ssize_t write_dashboard(struct bt_conn *conn,
			       const struct bt_gatt_attr *attr,
			       const void *buf, uint16_t len, uint16_t offset,
			       uint8_t flags)
{
	const uint8_t *bytes = buf;
	struct telemetry_dashboard_sample sample;

	ARG_UNUSED(conn);
	ARG_UNUSED(attr);
	ARG_UNUSED(flags);

	if (offset != 0) {
		return BT_GATT_ERR(BT_ATT_ERR_INVALID_OFFSET);
	}
	if ((len != TELEMETRY_DASHBOARD_LEGACY_LEN) && (len != sizeof(sample))) {
		return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
	}

	atomic_set(&telemetry_connected, 1);

	sample.rpm = sys_get_le16(&bytes[0]);
	sample.speed = sys_get_le16(&bytes[2]);
	sample.gear = (int8_t)bytes[4];
	if (len == sizeof(sample)) {
		sample.max_rpm = sys_get_le16(&bytes[5]);
		sample.redline_rpm = sys_get_le16(&bytes[7]);
	} else {
		sample.max_rpm = 0U;
		sample.redline_rpm = 0U;
	}

	queue_dashboard_sample(&sample);

	return len;
}

static void queue_dashboard_sample(const struct telemetry_dashboard_sample *sample)
{
	if (k_msgq_put(&telemetry_dashboard_msgq, sample, K_NO_WAIT) == 0) {
		return;
	}

	k_msgq_purge(&telemetry_dashboard_msgq);
	(void)k_msgq_put(&telemetry_dashboard_msgq, sample, K_NO_WAIT);
}

BT_GATT_SERVICE_DEFINE(telemetry_svc,
	BT_GATT_PRIMARY_SERVICE(&telemetry_service_uuid.uuid),
	BT_GATT_CHARACTERISTIC(&telemetry_dashboard_uuid.uuid,
			       BT_GATT_CHRC_WRITE | BT_GATT_CHRC_WRITE_WITHOUT_RESP,
			       BT_GATT_PERM_WRITE, NULL, write_dashboard, NULL),
);
