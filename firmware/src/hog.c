/** @file
 *  @brief HID over GATT service and report notifications.
 */

/*
 * Copyright (c) 2016 Intel Corporation
 * Copyright (c) 2026 Galatanu Marco-Ionut
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "hog.h"

#include "gamepad_input.h"
#include "gamepad_report.h"
#include "rtos_monitor.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

enum {
	HIDS_REMOTE_WAKE = BIT(0),
	HIDS_NORMALLY_CONNECTABLE = BIT(1),
};

struct hids_info {
	uint16_t version; /* version number of base USB HID Specification */
	uint8_t code; /* country HID Device hardware is localized for. */
	uint8_t flags;
} __packed;

struct hids_report {
	uint8_t id; /* report id */
	uint8_t type; /* report type */
} __packed;

enum {
	HIDS_INPUT = 0x01,
	HIDS_OUTPUT = 0x02,
	HIDS_FEATURE = 0x03,
};

#define HOG_REPORT_POLL_INTERVAL_MS 20
#define HOG_THREAD_STACK_SIZE 2048
#define HOG_THREAD_PRIORITY 13

static struct hids_info info = {
	.version = 0x0000,
	.code = 0x00,
	.flags = HIDS_NORMALLY_CONNECTABLE,
};

static struct hids_report input = {
	.id = 0x01,
	.type = HIDS_INPUT,
};

static uint8_t input_report[GAMEPAD_REPORT_SIZE];
static uint8_t simulate_input;
static uint8_t ctrl_point;
static bool hog_thread_started;

static void hog_thread(void *unused1, void *unused2, void *unused3);

K_THREAD_DEFINE(hog_thread_id, HOG_THREAD_STACK_SIZE,
		hog_thread, NULL, NULL, NULL,
		HOG_THREAD_PRIORITY, 0, SYS_FOREVER_MS);

static uint8_t report_map[] = {
	0x05, 0x01, /* Usage Page (Generic Desktop Ctrls) */
	0x09, 0x05, /* Usage (Game Pad) */
	0xA1, 0x01, /* Collection (Application) */
	0x85, 0x01, /*   Report Id (1) */

	0x05, 0x09, /*   Usage Page (Button) */
	0x19, 0x01, /*   Usage Minimum (Button 1) */
	0x29, GAMEPAD_BUTTON_COUNT, /* Usage Maximum (Button 8) */
	0x15, 0x00, /*   Logical Minimum (0) */
	0x25, 0x01, /*   Logical Maximum (1) */
	0x75, 0x01, /*   Report Size (1) */
	0x95, GAMEPAD_BUTTON_COUNT, /* Report Count (8) */
	0x81, 0x02, /*   Input (Data,Var,Abs) */

	0x05, 0x01, /*   Usage Page (Generic Desktop Ctrls) */
	0x09, 0x30, /*   Usage (X) */
	0x09, 0x31, /*   Usage (Y) */
	0x09, 0x32, /*   Usage (Z) */
	0x09, 0x33, /*   Usage (Rx) */
	0x09, 0x34, /*   Usage (Ry) */
	0x09, 0x35, /*   Usage (Rz) */
	0x15, 0x81, /*   Logical Minimum (-127) */
	0x25, 0x7F, /*   Logical Maximum (127) */
	0x75, 0x08, /*   Report Size (8) */
	0x95, GAMEPAD_AXIS_COUNT, /* Report Count (6) */
	0x81, 0x02, /*   Input (Data,Var,Abs) */

	0x09, 0x39, /*   Usage (Hat switch) */
	0x15, 0x00, /*   Logical Minimum (0) */
	0x25, 0x07, /*   Logical Maximum (7) */
	0x35, 0x00, /*   Physical Minimum (0) */
	0x46, 0x3B, 0x01, /* Physical Maximum (315) */
	0x65, 0x14, /*   Unit (Eng Rot:Angular Pos) */
	0x75, 0x04, /*   Report Size (4) */
	0x95, 0x01, /*   Report Count (1) */
	0x81, 0x42, /*   Input (Data,Var,Abs,Null State) */
	0x65, 0x00, /*   Unit (None) */
	0x75, 0x04, /*   Report Size (4) */
	0x95, 0x01, /*   Report Count (1) */
	0x81, 0x03, /*   Input (Const,Var,Abs) */

	0xC0,       /* End Collection */
};

static ssize_t read_info(struct bt_conn *conn,
			 const struct bt_gatt_attr *attr, void *buf,
			 uint16_t len, uint16_t offset)
{
	return bt_gatt_attr_read(conn, attr, buf, len, offset, attr->user_data,
				 sizeof(struct hids_info));
}

static ssize_t read_report_map(struct bt_conn *conn,
			       const struct bt_gatt_attr *attr, void *buf,
			       uint16_t len, uint16_t offset)
{
	return bt_gatt_attr_read(conn, attr, buf, len, offset, report_map,
				 sizeof(report_map));
}

static ssize_t read_report(struct bt_conn *conn,
			   const struct bt_gatt_attr *attr, void *buf,
			   uint16_t len, uint16_t offset)
{
	return bt_gatt_attr_read(conn, attr, buf, len, offset, attr->user_data,
				 sizeof(struct hids_report));
}

static void input_ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
	ARG_UNUSED(attr);

	simulate_input = (value == BT_GATT_CCC_NOTIFY) ? 1 : 0;
}

static ssize_t read_input_report(struct bt_conn *conn,
				 const struct bt_gatt_attr *attr, void *buf,
				 uint16_t len, uint16_t offset)
{
	ARG_UNUSED(attr);

	return bt_gatt_attr_read(conn, attr, buf, len, offset, input_report,
				 sizeof(input_report));
}

static ssize_t write_ctrl_point(struct bt_conn *conn,
				const struct bt_gatt_attr *attr,
				const void *buf, uint16_t len, uint16_t offset,
				uint8_t flags)
{
	uint8_t *value = attr->user_data;

	ARG_UNUSED(conn);
	ARG_UNUSED(flags);

	if (offset + len > sizeof(ctrl_point)) {
		return BT_GATT_ERR(BT_ATT_ERR_INVALID_OFFSET);
	}

	memcpy(value + offset, buf, len);

	return len;
}

#if CONFIG_SAMPLE_BT_USE_AUTHENTICATION
/* Require encryption using authenticated link-key. */
#define SAMPLE_BT_PERM_READ BT_GATT_PERM_READ_AUTHEN
#define SAMPLE_BT_PERM_WRITE BT_GATT_PERM_WRITE_AUTHEN
#else
/* Require encryption. */
#define SAMPLE_BT_PERM_READ BT_GATT_PERM_READ_ENCRYPT
#define SAMPLE_BT_PERM_WRITE BT_GATT_PERM_WRITE_ENCRYPT
#endif

BT_GATT_SERVICE_DEFINE(hog_svc,
	BT_GATT_PRIMARY_SERVICE(BT_UUID_HIDS),
	BT_GATT_CHARACTERISTIC(BT_UUID_HIDS_INFO, BT_GATT_CHRC_READ,
			       BT_GATT_PERM_READ, read_info, NULL, &info),
	BT_GATT_CHARACTERISTIC(BT_UUID_HIDS_REPORT_MAP, BT_GATT_CHRC_READ,
			       BT_GATT_PERM_READ, read_report_map, NULL, NULL),
	BT_GATT_CHARACTERISTIC(BT_UUID_HIDS_REPORT,
			       BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
			       SAMPLE_BT_PERM_READ,
			       read_input_report, NULL, NULL),
	BT_GATT_CCC(input_ccc_changed,
		    SAMPLE_BT_PERM_READ | SAMPLE_BT_PERM_WRITE),
	BT_GATT_DESCRIPTOR(BT_UUID_HIDS_REPORT_REF, BT_GATT_PERM_READ,
			   read_report, NULL, &input),
	BT_GATT_CHARACTERISTIC(BT_UUID_HIDS_CTRL_POINT,
			       BT_GATT_CHRC_WRITE_WITHOUT_RESP,
			       BT_GATT_PERM_WRITE,
			       NULL, write_ctrl_point, &ctrl_point),
);

void hog_init(void)
{
	(void)gamepad_input_init();
}

void hog_start(void)
{
	gamepad_input_start();

	if (hog_thread_started) {
		return;
	}

	hog_thread_started = true;
	k_thread_start(hog_thread_id);
}

static void notify_input_report(void)
{
	if (simulate_input) {
		bt_gatt_notify(NULL, &hog_svc.attrs[5],
			       input_report, sizeof(input_report));
	}
}

static bool send_test_report(uint32_t hold_ms)
{
	if (!simulate_input) {
		return false;
	}

	notify_input_report();
	k_sleep(K_MSEC(hold_ms));

	return true;
}

static bool send_neutral_report(uint32_t hold_ms)
{
	gamepad_report_clear(input_report);

	return send_test_report(hold_ms);
}

static bool press_test_button(uint8_t button, uint32_t hold_ms)
{
	gamepad_report_clear(input_report);
	input_report[GAMEPAD_REPORT_BUTTON_INDEX] = BIT(button);

	return send_test_report(hold_ms);
}

static bool set_test_axis(uint8_t axis, int8_t value, uint32_t hold_ms)
{
	gamepad_report_clear(input_report);
	input_report[GAMEPAD_REPORT_AXIS_INDEX(axis)] = (uint8_t)value;

	return send_test_report(hold_ms);
}

static bool set_test_dpad(uint8_t direction, uint32_t hold_ms)
{
	gamepad_report_clear(input_report);
	input_report[GAMEPAD_REPORT_DPAD_INDEX] = direction;

	return send_test_report(hold_ms);
}

static void run_gamepad_self_test(void)
{
	if (!send_neutral_report(200)) {
		return;
	}

	for (uint8_t button = 0; button < GAMEPAD_BUTTON_COUNT; button++) {
		if (!press_test_button(button, 250)) {
			return;
		}
		if (!send_neutral_report(80)) {
			return;
		}
	}

	gamepad_report_clear(input_report);
	input_report[GAMEPAD_REPORT_BUTTON_INDEX] = GAMEPAD_BUTTON_MASK;
	if (!send_test_report(500)) {
		return;
	}
	if (!send_neutral_report(300)) {
		return;
	}

	for (uint8_t axis = 0; axis < GAMEPAD_AXIS_COUNT; axis++) {
		if (!set_test_axis(axis, GAMEPAD_AXIS_MIN, 250)) {
			return;
		}

		for (int value = GAMEPAD_AXIS_MIN + GAMEPAD_AXIS_STEP;
		     value < GAMEPAD_AXIS_MAX; value += GAMEPAD_AXIS_STEP) {
			if (!set_test_axis(axis, (int8_t)value, 35)) {
				return;
			}
		}

		if (!set_test_axis(axis, GAMEPAD_AXIS_MAX, 300)) {
			return;
		}
		if (!send_neutral_report(250)) {
			return;
		}
	}

	for (uint8_t direction = GAMEPAD_DPAD_UP;
	     direction <= GAMEPAD_DPAD_UP_LEFT; direction++) {
		if (!set_test_dpad(direction, 180)) {
			return;
		}
	}

	send_neutral_report(0);
}

static void hog_thread(void *unused1, void *unused2, void *unused3)
{
	ARG_UNUSED(unused1);
	ARG_UNUSED(unused2);
	ARG_UNUSED(unused3);

	for (;;) {
		if (simulate_input) {
			if (gamepad_input_self_test_triggered()) {
				run_gamepad_self_test();
				gamepad_input_drop_reports();
			}
		}

		if (gamepad_input_get_report(input_report,
					     K_MSEC(HOG_REPORT_POLL_INTERVAL_MS)) == 0) {
			const int64_t notify_start_ms = k_uptime_get();

			notify_input_report();
			rtos_monitor_report_deadline(RTOS_MONITOR_DEADLINE_HID,
						     k_uptime_get() - notify_start_ms,
						     HOG_REPORT_POLL_INTERVAL_MS);
		}
	}
}
