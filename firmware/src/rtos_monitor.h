/*
 * Copyright (c) 2026 Galatanu Marco-Ionut
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef RTOS_MONITOR_H_
#define RTOS_MONITOR_H_

#include <stdint.h>

#include <zephyr/sys/util.h>

enum rtos_monitor_deadline_id {
	RTOS_MONITOR_DEADLINE_INPUT = 0,
	RTOS_MONITOR_DEADLINE_DISPLAY,
	RTOS_MONITOR_DEADLINE_HID,
	RTOS_MONITOR_DEADLINE_TELEMETRY,
	RTOS_MONITOR_DEADLINE_COUNT,
};

#ifdef CONFIG_RTOS_MONITOR
void rtos_monitor_start(void);
void rtos_monitor_report_deadline(enum rtos_monitor_deadline_id id,
				  int64_t elapsed_ms, int64_t deadline_ms);
void rtos_monitor_log(const char *line);
#else
static inline void rtos_monitor_start(void)
{
}

static inline void rtos_monitor_report_deadline(enum rtos_monitor_deadline_id id,
						int64_t elapsed_ms,
						int64_t deadline_ms)
{
	ARG_UNUSED(id);
	ARG_UNUSED(elapsed_ms);
	ARG_UNUSED(deadline_ms);
}

static inline void rtos_monitor_log(const char *line)
{
	ARG_UNUSED(line);
}
#endif

#endif /* RTOS_MONITOR_H_ */
