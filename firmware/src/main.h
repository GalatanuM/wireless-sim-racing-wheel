/*
 * Copyright (c) 2026 Galatanu Marco-Ionut
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef APPLICATION_MAIN_H_
#define APPLICATION_MAIN_H_

#ifdef APPLICATION_MAIN_PRIVATE_DECLARATIONS
#include <stdint.h>

#include <zephyr/bluetooth/conn.h>
#endif

int main(void);

#ifdef APPLICATION_MAIN_PRIVATE_DECLARATIONS
static void bt_ready(int err);
static void start_advertising(void);
static void connected(struct bt_conn *conn, uint8_t err);
static void disconnected(struct bt_conn *conn, uint8_t reason);
static void security_changed(struct bt_conn *conn, bt_security_t level,
			     enum bt_security_err err);
static void auth_passkey_display(struct bt_conn *conn, unsigned int passkey);
static void auth_cancel(struct bt_conn *conn);
#endif

#endif /* APPLICATION_MAIN_H_ */
