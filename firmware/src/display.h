/*
 * Copyright (c) 2026 Galatanu Marco-Ionut
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef DISPLAY_H_
#define DISPLAY_H_

#include <stdbool.h>
#include <stdint.h>

#include <zephyr/sys/util.h>

#ifdef CONFIG_RTOS_MONITOR
#define DISPLAY_RTOS_STACK_COUNT 5
#define DISPLAY_RTOS_STACK_TAG_LEN 4
#define DISPLAY_RTOS_LOG_LINES 6
#define DISPLAY_RTOS_LOG_LINE_LEN 32

struct display_rtos_stack_usage {
	char tag[DISPLAY_RTOS_STACK_TAG_LEN];
	uint16_t used_bytes;
	uint16_t total_bytes;
	uint8_t used_percent;
};

struct display_rtos_monitor_snapshot {
	uint32_t uptime_s;
	uint16_t heap_used_bytes;
	uint16_t heap_free_bytes;
	uint16_t heap_max_used_bytes;
	uint16_t latency_ms;
	uint16_t max_latency_ms;
	uint32_t deadline_misses;
	uint8_t stack_count;
	struct display_rtos_stack_usage stacks[DISPLAY_RTOS_STACK_COUNT];
};
#endif

int display_init(void);

void display_show_ready(void);
void display_show_passkey(unsigned int passkey);
void display_show_paired(void);
void display_show_pairing_failed(void);
void display_show_pairing_cancelled(void);
void display_show_input_mode(bool dpad_enabled);
void display_show_bite_point(uint8_t percent);
void display_show_dashboard(uint16_t rpm, uint16_t speed, int8_t gear,
			    uint16_t max_rpm, uint16_t redline_rpm);

#ifdef CONFIG_RTOS_MONITOR
void display_show_rtos_monitor(const struct display_rtos_monitor_snapshot *snapshot);
void display_show_rtos_log_page(void);
void display_rtos_log_line(const char *line);
#else
static inline void display_show_rtos_log_page(void)
{
}

static inline void display_rtos_log_line(const char *line)
{
	ARG_UNUSED(line);
}
#endif

#endif /* DISPLAY_H_ */
