/*
 * Copyright (c) 2026 Galatanu Marco-Ionut
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "display.h"

#include "rtos_monitor.h"

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/display.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>
#include <string.h>

enum display_screen {
	DISPLAY_SCREEN_READY,
	DISPLAY_SCREEN_PASSKEY,
	DISPLAY_SCREEN_PAIRED,
	DISPLAY_SCREEN_PAIRING_FAILED,
	DISPLAY_SCREEN_PAIRING_CANCELLED,
	DISPLAY_SCREEN_DASHBOARD,
#ifdef CONFIG_RTOS_MONITOR
	DISPLAY_SCREEN_RTOS_MONITOR,
#endif
};

#if DT_HAS_CHOSEN(zephyr_display)

#define DISPLAY_NODE DT_CHOSEN(zephyr_display)
#define DISPLAY_WIDTH DT_PROP(DISPLAY_NODE, width)
#define DISPLAY_HEIGHT DT_PROP(DISPLAY_NODE, height)
#define DISPLAY_REFRESH_INTERVAL_MS 33
#define DISPLAY_THREAD_STACK_SIZE 3072
#define DISPLAY_THREAD_PRIORITY 14
#define DASHBOARD_DEFAULT_MAX_RPM 9000U
#define DASHBOARD_DEFAULT_REDLINE_RPM 8200U
#define DASHBOARD_RPM_BLOCKS 18

#define DASHBOARD_RPM_STRIP_Y 4

#define DASHBOARD_GEAR_PANEL_X 6
#define DASHBOARD_GEAR_PANEL_Y 18
#define DASHBOARD_GEAR_PANEL_W 54
#define DASHBOARD_GEAR_PANEL_H 51
#define DASHBOARD_GEAR_LABEL_X 21
#define DASHBOARD_GEAR_LABEL_Y 23
#define DASHBOARD_GEAR_VALUE_X 25
#define DASHBOARD_GEAR_VALUE_Y 42

#define DASHBOARD_SPEED_LABEL_X 97
#define DASHBOARD_SPEED_LABEL_Y 18
#define DASHBOARD_SPEED_VALUE_X 70
#define DASHBOARD_SPEED_VALUE_Y 27
#define DASHBOARD_SPEED_UNIT_X 162
#define DASHBOARD_SPEED_UNIT_Y 61

#define DASHBOARD_RPM_PANEL_X 202
#define DASHBOARD_RPM_PANEL_Y 18
#define DASHBOARD_RPM_PANEL_W 76
#define DASHBOARD_RPM_PANEL_H 44
#define DASHBOARD_RPM_LABEL_X 231
#define DASHBOARD_RPM_LABEL_Y 23
#define DASHBOARD_RPM_VALUE_X 206
#define DASHBOARD_RPM_VALUE_Y 40

#define RGB565(r, g, b) ((((r) & 0xf8) << 8) | (((g) & 0xfc) << 3) | ((b) >> 3))
#define DASHBOARD_BG_COLOR 0x0000U
#define DASHBOARD_PANEL_COLOR DASHBOARD_BG_COLOR
#define DASHBOARD_PANEL_BORDER_COLOR 0xF800U
#define DASHBOARD_VALUE_COLOR 0xFFFFU
#define DASHBOARD_LABEL_COLOR DASHBOARD_VALUE_COLOR
#define DASHBOARD_RED_COLOR 0xF800U
/* The panel renders the RPM strip's green lane as blue, so these produce visual green/yellow. */
#define DASHBOARD_YELLOW_COLOR 0xF81FU
#define DASHBOARD_GREEN_COLOR 0x001FU
#define DASHBOARD_RPM_EMPTY_BORDER_COLOR 0x4208U
#ifdef CONFIG_RTOS_MONITOR
#define RTOS_MONITOR_WINDOW_W ((DISPLAY_WIDTH * 3) / 5)
#define RTOS_LOG_WINDOW_X RTOS_MONITOR_WINDOW_W
#define RTOS_LOG_WINDOW_W (DISPLAY_WIDTH - RTOS_LOG_WINDOW_X)
#define RTOS_WINDOW_MARGIN 4
#define RTOS_LINE_HEIGHT 9
#define RTOS_LOG_MAX_CHARS 18
#endif

static const struct device *const display_dev = DEVICE_DT_GET(DISPLAY_NODE);
static uint16_t framebuffer[DISPLAY_WIDTH * DISPLAY_HEIGHT];
static uint16_t previous_framebuffer[DISPLAY_WIDTH * DISPLAY_HEIGHT];
static uint16_t flush_buffer[DISPLAY_WIDTH * DISPLAY_HEIGHT];
static bool display_ready;
static bool previous_framebuffer_valid;

static atomic_t requested_screen = ATOMIC_INIT(DISPLAY_SCREEN_READY);
static atomic_t requested_passkey;
static atomic_t requested_dpad_enabled;
static atomic_t requested_rpm;
static atomic_t requested_speed;
static atomic_t requested_gear;
static atomic_t requested_bite_point_percent = ATOMIC_INIT(50);
static atomic_t requested_max_rpm = ATOMIC_INIT(DASHBOARD_DEFAULT_MAX_RPM);
static atomic_t requested_redline_rpm = ATOMIC_INIT(DASHBOARD_DEFAULT_REDLINE_RPM);
static atomic_t display_dirty = ATOMIC_INIT(1);
K_SEM_DEFINE(display_update_sem, 0, 1);

#ifdef CONFIG_RTOS_MONITOR
static struct display_rtos_monitor_snapshot requested_rtos_snapshot;
static char rtos_log_lines[DISPLAY_RTOS_LOG_LINES][DISPLAY_RTOS_LOG_LINE_LEN];
static uint8_t rtos_log_next;
static uint8_t rtos_log_count;
K_MUTEX_DEFINE(display_rtos_mutex);
#endif

static void display_thread(void *unused1, void *unused2, void *unused3);
static void draw_segment_char_colored(char c, int x, int y, int width, int height,
				      int thick, uint16_t active, uint16_t inactive);
K_THREAD_DEFINE(display_thread_id, DISPLAY_THREAD_STACK_SIZE,
		display_thread, NULL, NULL, NULL,
		DISPLAY_THREAD_PRIORITY, 0, 0);

struct dirty_rect {
	int x;
	int y;
	int width;
	int height;
};

static void fill_screen(uint16_t color)
{
	for (size_t idx = 0; idx < ARRAY_SIZE(framebuffer); idx++) {
		framebuffer[idx] = color;
	}
}

static void fill_rect(int x, int y, int width, int height, uint16_t color)
{
	int x_end = x + width;
	int y_end = y + height;

	if (x < 0) {
		x = 0;
	}
	if (y < 0) {
		y = 0;
	}
	if (x_end > DISPLAY_WIDTH) {
		x_end = DISPLAY_WIDTH;
	}
	if (y_end > DISPLAY_HEIGHT) {
		y_end = DISPLAY_HEIGHT;
	}
	if (x >= x_end || y >= y_end) {
		return;
	}

	for (int row = y; row < y_end; row++) {
		for (int col = x; col < x_end; col++) {
			framebuffer[(row * DISPLAY_WIDTH) + col] = color;
		}
	}
}

static void draw_rect_outline(int x, int y, int width, int height, uint16_t color)
{
	fill_rect(x, y, width, 1, color);
	fill_rect(x, y + height - 1, width, 1, color);
	fill_rect(x, y, 1, height, color);
	fill_rect(x + width - 1, y, 1, height, color);
}

static void draw_panel(int x, int y, int width, int height,
		       uint16_t border_color, uint16_t fill_color)
{
	fill_rect(x, y, width, height, fill_color);
	draw_rect_outline(x, y, width, height, border_color);
}

static bool find_dirty_rect(struct dirty_rect *rect)
{
	int min_x = DISPLAY_WIDTH;
	int min_y = DISPLAY_HEIGHT;
	int max_x = -1;
	int max_y = -1;

	if (!previous_framebuffer_valid) {
		rect->x = 0;
		rect->y = 0;
		rect->width = DISPLAY_WIDTH;
		rect->height = DISPLAY_HEIGHT;
		return true;
	}

	for (int y = 0; y < DISPLAY_HEIGHT; y++) {
		const int row_offset = y * DISPLAY_WIDTH;

		for (int x = 0; x < DISPLAY_WIDTH; x++) {
			const int idx = row_offset + x;

			if (framebuffer[idx] == previous_framebuffer[idx]) {
				continue;
			}

			if (x < min_x) {
				min_x = x;
			}
			if (x > max_x) {
				max_x = x;
			}
			if (y < min_y) {
				min_y = y;
			}
			if (y > max_y) {
				max_y = y;
			}
		}
	}

	if (max_x < min_x || max_y < min_y) {
		return false;
	}

	rect->x = min_x;
	rect->y = min_y;
	rect->width = max_x - min_x + 1;
	rect->height = max_y - min_y + 1;
	return true;
}

static void copy_dirty_rect_to_flush_buffer(const struct dirty_rect *rect)
{
	for (int row = 0; row < rect->height; row++) {
		const int src_offset = ((rect->y + row) * DISPLAY_WIDTH) + rect->x;
		const int dst_offset = row * rect->width;

		memcpy(&flush_buffer[dst_offset], &framebuffer[src_offset],
		       rect->width * sizeof(framebuffer[0]));
	}
}

static void remember_dirty_rect(const struct dirty_rect *rect)
{
	for (int row = 0; row < rect->height; row++) {
		const int offset = ((rect->y + row) * DISPLAY_WIDTH) + rect->x;

		memcpy(&previous_framebuffer[offset], &framebuffer[offset],
		       rect->width * sizeof(framebuffer[0]));
	}

	previous_framebuffer_valid = true;
}

static int flush_framebuffer(void)
{
	struct dirty_rect rect;
	int err;

	if (!find_dirty_rect(&rect)) {
		return 0;
	}

	copy_dirty_rect_to_flush_buffer(&rect);

	const struct display_buffer_descriptor desc = {
		.buf_size = rect.width * rect.height * sizeof(flush_buffer[0]),
		.width = rect.width,
		.height = rect.height,
		.pitch = rect.width,
	};

	err = display_write(display_dev, rect.x, rect.y, &desc, flush_buffer);
	if (err) {
		return err;
	}

	remember_dirty_rect(&rect);

	return 0;
}

static const uint8_t *small_glyph(char c)
{
	static const uint8_t digit_glyphs[10][7] = {
		{0x0e, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0e}, /* 0 */
		{0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x0e}, /* 1 */
		{0x0e, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1f}, /* 2 */
		{0x1e, 0x01, 0x01, 0x0e, 0x01, 0x01, 0x1e}, /* 3 */
		{0x02, 0x06, 0x0a, 0x12, 0x1f, 0x02, 0x02}, /* 4 */
		{0x1f, 0x10, 0x10, 0x1e, 0x01, 0x01, 0x1e}, /* 5 */
		{0x0e, 0x10, 0x10, 0x1e, 0x11, 0x11, 0x0e}, /* 6 */
		{0x1f, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}, /* 7 */
		{0x0e, 0x11, 0x11, 0x0e, 0x11, 0x11, 0x0e}, /* 8 */
		{0x0e, 0x11, 0x11, 0x0f, 0x01, 0x01, 0x0e}, /* 9 */
	};
	static const uint8_t glyphs[26][7] = {
		{0x0e, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11}, /* A */
		{0x1e, 0x11, 0x11, 0x1e, 0x11, 0x11, 0x1e}, /* B */
		{0x0e, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0e}, /* C */
		{0x1e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1e}, /* D */
		{0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x1f}, /* E */
		{0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x10}, /* F */
		{0x0e, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0e}, /* G */
		{0x11, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11}, /* H */
		{0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x1f}, /* I */
		{0x01, 0x01, 0x01, 0x01, 0x11, 0x11, 0x0e}, /* J */
		{0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, /* K */
		{0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1f}, /* L */
		{0x11, 0x1b, 0x15, 0x15, 0x11, 0x11, 0x11}, /* M */
		{0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}, /* N */
		{0x0e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e}, /* O */
		{0x1e, 0x11, 0x11, 0x1e, 0x10, 0x10, 0x10}, /* P */
		{0x0e, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0d}, /* Q */
		{0x1e, 0x11, 0x11, 0x1e, 0x14, 0x12, 0x11}, /* R */
		{0x0f, 0x10, 0x10, 0x0e, 0x01, 0x01, 0x1e}, /* S */
		{0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, /* T */
		{0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e}, /* U */
		{0x11, 0x11, 0x11, 0x11, 0x0a, 0x0a, 0x04}, /* V */
		{0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0a}, /* W */
		{0x11, 0x11, 0x0a, 0x04, 0x0a, 0x11, 0x11}, /* X */
		{0x11, 0x11, 0x0a, 0x04, 0x04, 0x04, 0x04}, /* Y */
		{0x1f, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1f}, /* Z */
	};
	static const uint8_t glyph_blank[7] = {0};
	static const uint8_t glyph_percent[7] = {
		0x19, 0x19, 0x02, 0x04, 0x08, 0x13, 0x13,
	};
	static const uint8_t glyph_dash[7] = {
		0x00, 0x00, 0x00, 0x1f, 0x00, 0x00, 0x00,
	};

	if (c >= 'a' && c <= 'z') {
		c -= 'a' - 'A';
	}

	if (c >= '0' && c <= '9') {
		return digit_glyphs[c - '0'];
	}

	if (c == '%') {
		return glyph_percent;
	}
	if (c == '-') {
		return glyph_dash;
	}

	if (c < 'A' || c > 'Z') {
		return glyph_blank;
	}

	return glyphs[c - 'A'];
}

static int small_text_width(const char *text, int scale)
{
	if (text[0] == '\0') {
		return 0;
	}

	return ((int)strlen(text) * 6 * scale) - scale;
}

static void draw_small_char(char c, int x, int y, int scale, uint16_t color)
{
	const uint8_t *glyph = small_glyph(c);

	for (int row = 0; row < 7; row++) {
		for (int col = 0; col < 5; col++) {
			if ((glyph[row] & BIT(4 - col)) != 0) {
				fill_rect(x + (col * scale), y + (row * scale),
					  scale, scale, color);
			}
		}
	}
}

static void draw_small_text(const char *text, int x, int y, int scale, uint16_t color)
{
	for (size_t idx = 0; text[idx] != '\0'; idx++) {
		draw_small_char(text[idx], x + (idx * 6 * scale), y, scale, color);
	}
}

static void draw_centered_small_text(const char *text, int y, int scale, uint16_t color)
{
	const int x = (DISPLAY_WIDTH - small_text_width(text, scale)) / 2;

	draw_small_text(text, x, y, scale, color);
}

static char gear_to_char(int8_t gear)
{
	if (gear < 0) {
		return 'R';
	}
	if (gear == 0) {
		return 'N';
	}
	if (gear <= 9) {
		return '0' + gear;
	}

	return '9';
}

static void normalize_rpm_limits(uint16_t *max_rpm, uint16_t *redline_rpm)
{
	if (*max_rpm < 1000U) {
		*max_rpm = DASHBOARD_DEFAULT_MAX_RPM;
	}

	if ((*redline_rpm < 1000U) || (*redline_rpm > *max_rpm)) {
		*redline_rpm = (*max_rpm * 9U) / 10U;
	}
}

static uint8_t rpm_redline_block(uint16_t max_rpm, uint16_t redline_rpm)
{
	uint32_t block = ((uint32_t)redline_rpm * DASHBOARD_RPM_BLOCKS +
			  (max_rpm - 1U)) / max_rpm;

	if (block == 0U) {
		block = 1U;
	}
	if (block >= DASHBOARD_RPM_BLOCKS) {
		block = DASHBOARD_RPM_BLOCKS - 1U;
	}

	return (uint8_t)block;
}

static uint16_t rpm_block_color(uint8_t block_idx, uint8_t redline_block)
{
	if (block_idx >= redline_block) {
		return DASHBOARD_RED_COLOR;
	}
	if ((block_idx + 3U) >= redline_block) {
		return DASHBOARD_YELLOW_COLOR;
	}

	return DASHBOARD_GREEN_COLOR;
}

static void draw_rpm_strip(uint16_t rpm, uint16_t max_rpm, uint16_t redline_rpm)
{
	const int gap = 2;
	const int block_h = 8;
	const int block_w = (DISPLAY_WIDTH - 12 - ((DASHBOARD_RPM_BLOCKS - 1) * gap)) /
			    DASHBOARD_RPM_BLOCKS;
	const int strip_w = (DASHBOARD_RPM_BLOCKS * block_w) +
			    ((DASHBOARD_RPM_BLOCKS - 1) * gap);
	const int start_x = (DISPLAY_WIDTH - strip_w) / 2;
	const int y = DASHBOARD_RPM_STRIP_Y;
	const uint8_t redline_block = rpm_redline_block(max_rpm, redline_rpm);
	const int redline_x = start_x + (redline_block * (block_w + gap)) - gap;
	uint32_t lit_blocks = ((uint32_t)rpm * DASHBOARD_RPM_BLOCKS +
			       (max_rpm - 1U)) / max_rpm;

	if (lit_blocks > DASHBOARD_RPM_BLOCKS) {
		lit_blocks = DASHBOARD_RPM_BLOCKS;
	}

	for (uint8_t idx = 0; idx < DASHBOARD_RPM_BLOCKS; idx++) {
		const int x = start_x + (idx * (block_w + gap));

		if (idx < lit_blocks) {
			fill_rect(x, y, block_w, block_h,
				  rpm_block_color(idx, redline_block));
		} else {
			draw_rect_outline(x, y, block_w, block_h,
					  DASHBOARD_RPM_EMPTY_BORDER_COLOR);
		}
	}

	fill_rect(redline_x, y + block_h + 1, 2, 2, DASHBOARD_RED_COLOR);

	if (rpm >= redline_rpm) {
		fill_rect(start_x, y + block_h + 1, strip_w, 2, DASHBOARD_RED_COLOR);
	}
}

static void draw_gear_panel(int8_t gear)
{
	const int scale = 3;
	const char text[2] = {gear_to_char(gear), '\0'};
	const uint16_t label_color = DASHBOARD_LABEL_COLOR;
	const uint16_t gear_color = DASHBOARD_VALUE_COLOR;

	draw_panel(DASHBOARD_GEAR_PANEL_X, DASHBOARD_GEAR_PANEL_Y,
		   DASHBOARD_GEAR_PANEL_W, DASHBOARD_GEAR_PANEL_H,
		   DASHBOARD_PANEL_BORDER_COLOR, DASHBOARD_PANEL_COLOR);
	draw_small_text("GEAR", DASHBOARD_GEAR_LABEL_X, DASHBOARD_GEAR_LABEL_Y,
			1, label_color);
	draw_small_text(text, DASHBOARD_GEAR_VALUE_X, DASHBOARD_GEAR_VALUE_Y,
			scale, gear_color);
}

static void draw_speed_readout(uint16_t speed)
{
	char text[4];
	const int digit_w = 24;
	const int digit_h = 42;
	const int digit_t = 4;
	const int gap = 6;
	const uint16_t active = DASHBOARD_VALUE_COLOR;
	const uint16_t inactive = DASHBOARD_BG_COLOR;
	const uint16_t label = DASHBOARD_LABEL_COLOR;

	if (speed > 999U) {
		speed = 999U;
	}

	if (speed >= 100U) {
		snprintk(text, sizeof(text), "%03u", speed);
	} else if (speed >= 10U) {
		snprintk(text, sizeof(text), " %02u", speed);
	} else {
		snprintk(text, sizeof(text), "  %u", speed);
	}

	draw_small_text("SPEED", DASHBOARD_SPEED_LABEL_X, DASHBOARD_SPEED_LABEL_Y,
			1, label);

	for (uint8_t idx = 0; idx < 3; idx++) {
		draw_segment_char_colored(text[idx],
					  DASHBOARD_SPEED_VALUE_X +
					  (idx * (digit_w + gap)),
					  DASHBOARD_SPEED_VALUE_Y, digit_w,
					  digit_h, digit_t, active, inactive);
	}

	draw_small_text("KMH", DASHBOARD_SPEED_UNIT_X, DASHBOARD_SPEED_UNIT_Y,
			1, label);
}

static void draw_rpm_panel(uint16_t rpm, uint16_t redline_rpm)
{
	char text[6];
	const uint16_t label_color = DASHBOARD_LABEL_COLOR;
	const uint16_t value_color = (rpm >= redline_rpm) ? DASHBOARD_RED_COLOR :
				     DASHBOARD_VALUE_COLOR;

	draw_panel(DASHBOARD_RPM_PANEL_X, DASHBOARD_RPM_PANEL_Y,
		   DASHBOARD_RPM_PANEL_W, DASHBOARD_RPM_PANEL_H,
		   DASHBOARD_PANEL_BORDER_COLOR, DASHBOARD_PANEL_COLOR);
	draw_small_text("RPM", DASHBOARD_RPM_LABEL_X, DASHBOARD_RPM_LABEL_Y,
			1, label_color);

	snprintk(text, sizeof(text), "%5u", rpm);
	draw_small_text(text, DASHBOARD_RPM_VALUE_X, DASHBOARD_RPM_VALUE_Y,
			2, value_color);
}

static void draw_dashboard(uint16_t rpm, uint16_t speed, int8_t gear,
			   uint16_t max_rpm, uint16_t redline_rpm)
{
	normalize_rpm_limits(&max_rpm, &redline_rpm);

	fill_screen(DASHBOARD_BG_COLOR);
	draw_rect_outline(0, 0, DISPLAY_WIDTH, DISPLAY_HEIGHT, DASHBOARD_PANEL_BORDER_COLOR);
	draw_rpm_strip(rpm, max_rpm, redline_rpm);
	draw_gear_panel(gear);
	draw_speed_readout(speed);
	draw_rpm_panel(rpm, redline_rpm);
}

static void draw_input_mode_badge(void)
{
	const bool dpad_enabled = atomic_get(&requested_dpad_enabled) != 0;
	char text[10];
	const uint8_t bite_percent =
		(uint8_t)CLAMP(atomic_get(&requested_bite_point_percent), 0, 100);
	const uint16_t color = dpad_enabled ? RGB565(0x00, 0xe5, 0xff) :
					      RGB565(0x40, 0xff, 0x70);
	const int scale = 1;
	const int margin = 3;
	int width;
	const int height = 7 * scale;
	int x;
	const int y = DISPLAY_HEIGHT - height - margin;

	snprintk(text, sizeof(text), "%s %u%%", dpad_enabled ? "DPAD" : "JOY",
		 bite_percent);
	width = small_text_width(text, scale);
	x = DISPLAY_WIDTH - width - margin;

	fill_rect(x - 2, y - 2, width + 4, height + 4, RGB565(0x00, 0x00, 0x00));
	draw_small_text(text, x, y, scale, color);
}

#ifdef CONFIG_RTOS_MONITOR

static char rtos_log_sanitize_char(char c)
{
	if (c >= 'a' && c <= 'z') {
		c -= 'a' - 'A';
	}

	if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
	    c == ' ' || c == '%' || c == '-') {
		return c;
	}

	return ' ';
}

static void draw_rtos_line(uint8_t row, const char *text, uint16_t color)
{
	draw_small_text(text, RTOS_WINDOW_MARGIN,
			RTOS_WINDOW_MARGIN + (row * RTOS_LINE_HEIGHT), 1, color);
}

static void draw_rtos_limited_line(int x, uint8_t row, const char *text,
				   uint8_t max_chars, uint16_t color)
{
	char line[RTOS_LOG_MAX_CHARS + 1U];
	uint8_t idx;

	for (idx = 0; (idx < max_chars) && (idx < RTOS_LOG_MAX_CHARS) &&
	     (text[idx] != '\0'); idx++) {
		line[idx] = text[idx];
	}
	line[idx] = '\0';

	draw_small_text(line, x, RTOS_WINDOW_MARGIN + (row * RTOS_LINE_HEIGHT),
			1, color);
}

static uint16_t rtos_stack_color(uint8_t percent)
{
	if (percent >= 85U) {
		return RGB565(0xff, 0x40, 0x40);
	}
	if (percent >= 70U) {
		return RGB565(0xff, 0xc0, 0x30);
	}

	return RGB565(0x40, 0xff, 0x70);
}

static void draw_stack_usage(uint8_t row, const struct display_rtos_stack_usage *stacks,
			     uint8_t first, uint8_t count)
{
	char line[48];
	size_t pos = 0;

	pos += snprintk(&line[pos], sizeof(line) - pos, "STK");

	for (uint8_t idx = 0; idx < count; idx++) {
		const struct display_rtos_stack_usage *stack = &stacks[first + idx];

		if (pos >= sizeof(line)) {
			break;
		}

		pos += snprintk(&line[pos], sizeof(line) - pos, " %s %03u",
				stack->tag, stack->used_percent);
	}

	line[sizeof(line) - 1] = '\0';
	draw_rtos_line(row, line, DASHBOARD_VALUE_COLOR);

	for (uint8_t idx = 0; idx < count; idx++) {
		const struct display_rtos_stack_usage *stack = &stacks[first + idx];
		char percent[5];
		const int x = 4 + ((8 + (idx * 8)) * 6);

		snprintk(percent, sizeof(percent), "%03u", stack->used_percent);
		draw_small_text(percent, x, 4 + (row * 9), 1,
				rtos_stack_color(stack->used_percent));
	}
}

static void draw_rtos_monitor(void)
{
	struct display_rtos_monitor_snapshot snapshot;
	char log_lines[DISPLAY_RTOS_LOG_LINES][DISPLAY_RTOS_LOG_LINE_LEN];
	char line[48];
	uint32_t deadline_misses;
	uint16_t latency_color;
	uint8_t log_count;
	uint8_t log_start;

	k_mutex_lock(&display_rtos_mutex, K_FOREVER);
	snapshot = requested_rtos_snapshot;
	log_count = rtos_log_count;
	log_start = (rtos_log_next + DISPLAY_RTOS_LOG_LINES - log_count) %
		    DISPLAY_RTOS_LOG_LINES;

	for (uint8_t idx = 0; idx < log_count; idx++) {
		const uint8_t line_idx = (log_start + idx) % DISPLAY_RTOS_LOG_LINES;

		memcpy(log_lines[idx], rtos_log_lines[line_idx],
		       sizeof(log_lines[idx]));
	}
	k_mutex_unlock(&display_rtos_mutex);

	deadline_misses = snapshot.deadline_misses;
	latency_color = snapshot.latency_ms > 10U ? RGB565(0xff, 0xc0, 0x30) :
						     DASHBOARD_VALUE_COLOR;

	fill_screen(DASHBOARD_BG_COLOR);
	draw_rect_outline(0, 0, RTOS_MONITOR_WINDOW_W, DISPLAY_HEIGHT,
			  DASHBOARD_PANEL_BORDER_COLOR);
	draw_rect_outline(RTOS_LOG_WINDOW_X, 0, RTOS_LOG_WINDOW_W,
			  DISPLAY_HEIGHT, DASHBOARD_PANEL_BORDER_COLOR);

	snprintk(line, sizeof(line), "RTOS MON %05uS", snapshot.uptime_s);
	draw_rtos_line(0, line, RGB565(0x00, 0xe5, 0xff));

	if (snapshot.stack_count >= 3U) {
		draw_stack_usage(1, snapshot.stacks, 0, 3);
	}
	if (snapshot.stack_count > 3U) {
		draw_stack_usage(2, snapshot.stacks, 3, snapshot.stack_count - 3U);
	}

	snprintk(line, sizeof(line), "HEAP U%03u F%03u M%03u",
		 snapshot.heap_used_bytes, snapshot.heap_free_bytes,
		 snapshot.heap_max_used_bytes);
	draw_rtos_line(3, line, DASHBOARD_VALUE_COLOR);

	snprintk(line, sizeof(line), "LAT %03u MAX %03u",
		 snapshot.latency_ms, snapshot.max_latency_ms);
	draw_rtos_line(4, line, latency_color);

	snprintk(line, sizeof(line), "MISS %06u",
		 (uint32_t)CLAMP(deadline_misses, 0U, 999999U));
	draw_rtos_line(5, line, deadline_misses > 0U ? DASHBOARD_RED_COLOR :
						    DASHBOARD_VALUE_COLOR);
	draw_rtos_line(6, "DEMO SYNC INV DEAD", RGB565(0x40, 0xff, 0x70));

	draw_rtos_limited_line(RTOS_LOG_WINDOW_X + RTOS_WINDOW_MARGIN, 0,
			       "RTOS LOG", RTOS_LOG_MAX_CHARS,
			       RGB565(0x00, 0xe5, 0xff));
	if (log_count == 0U) {
		draw_rtos_limited_line(RTOS_LOG_WINDOW_X + RTOS_WINDOW_MARGIN, 2,
				       "WAITING FOR EVENTS", RTOS_LOG_MAX_CHARS,
				       DASHBOARD_VALUE_COLOR);
		return;
	}

	for (uint8_t idx = 0; idx < log_count; idx++) {
		draw_rtos_limited_line(RTOS_LOG_WINDOW_X + RTOS_WINDOW_MARGIN,
				       idx + 1U, log_lines[idx],
				       RTOS_LOG_MAX_CHARS,
				       DASHBOARD_VALUE_COLOR);
	}
}

#endif

enum digit_segment {
	SEG_A,
	SEG_B,
	SEG_C,
	SEG_D,
	SEG_E,
	SEG_F,
	SEG_G,
	SEG_DP,
};

static const uint8_t digit_segments[10] = {
	BIT(SEG_A) | BIT(SEG_B) | BIT(SEG_C) | BIT(SEG_D) | BIT(SEG_E) | BIT(SEG_F),
	BIT(SEG_B) | BIT(SEG_C),
	BIT(SEG_A) | BIT(SEG_B) | BIT(SEG_D) | BIT(SEG_E) | BIT(SEG_G),
	BIT(SEG_A) | BIT(SEG_B) | BIT(SEG_C) | BIT(SEG_D) | BIT(SEG_G),
	BIT(SEG_B) | BIT(SEG_C) | BIT(SEG_F) | BIT(SEG_G),
	BIT(SEG_A) | BIT(SEG_C) | BIT(SEG_D) | BIT(SEG_F) | BIT(SEG_G),
	BIT(SEG_A) | BIT(SEG_C) | BIT(SEG_D) | BIT(SEG_E) | BIT(SEG_F) | BIT(SEG_G),
	BIT(SEG_A) | BIT(SEG_B) | BIT(SEG_C),
	BIT(SEG_A) | BIT(SEG_B) | BIT(SEG_C) | BIT(SEG_D) | BIT(SEG_E) | BIT(SEG_F) |
		BIT(SEG_G),
	BIT(SEG_A) | BIT(SEG_B) | BIT(SEG_C) | BIT(SEG_D) | BIT(SEG_F) | BIT(SEG_G),
};

static uint8_t segment_char_mask(char c)
{
	if (c >= '0' && c <= '9') {
		return digit_segments[c - '0'];
	}

	if (c >= 'a' && c <= 'z') {
		c -= 'a' - 'A';
	}

	switch (c) {
	case 'A':
		return BIT(SEG_A) | BIT(SEG_B) | BIT(SEG_C) | BIT(SEG_E) | BIT(SEG_F) |
		       BIT(SEG_G);
	case 'B':
		return BIT(SEG_C) | BIT(SEG_D) | BIT(SEG_E) | BIT(SEG_F) | BIT(SEG_G);
	case 'C':
		return BIT(SEG_A) | BIT(SEG_D) | BIT(SEG_E) | BIT(SEG_F);
	case 'D':
		return BIT(SEG_B) | BIT(SEG_C) | BIT(SEG_D) | BIT(SEG_E) | BIT(SEG_G);
	case 'E':
		return BIT(SEG_A) | BIT(SEG_D) | BIT(SEG_E) | BIT(SEG_F) | BIT(SEG_G);
	case 'F':
		return BIT(SEG_A) | BIT(SEG_E) | BIT(SEG_F) | BIT(SEG_G);
	case 'G':
		return BIT(SEG_A) | BIT(SEG_C) | BIT(SEG_D) | BIT(SEG_E) | BIT(SEG_F);
	case 'H':
		return BIT(SEG_B) | BIT(SEG_C) | BIT(SEG_E) | BIT(SEG_F) | BIT(SEG_G);
	case 'I':
		return BIT(SEG_B) | BIT(SEG_C);
	case 'J':
		return BIT(SEG_B) | BIT(SEG_C) | BIT(SEG_D) | BIT(SEG_E);
	case 'K':
		return BIT(SEG_E) | BIT(SEG_F) | BIT(SEG_G);
	case 'L':
		return BIT(SEG_D) | BIT(SEG_E) | BIT(SEG_F);
	case 'M':
	case 'N':
		return BIT(SEG_C) | BIT(SEG_E) | BIT(SEG_G);
	case 'O':
		return BIT(SEG_A) | BIT(SEG_B) | BIT(SEG_C) | BIT(SEG_D) | BIT(SEG_E) |
		       BIT(SEG_F);
	case 'P':
		return BIT(SEG_A) | BIT(SEG_B) | BIT(SEG_E) | BIT(SEG_F) | BIT(SEG_G);
	case 'Q':
		return BIT(SEG_A) | BIT(SEG_B) | BIT(SEG_C) | BIT(SEG_F) | BIT(SEG_G);
	case 'R':
		return BIT(SEG_E) | BIT(SEG_G);
	case 'S':
		return BIT(SEG_A) | BIT(SEG_C) | BIT(SEG_D) | BIT(SEG_F) | BIT(SEG_G);
	case 'T':
		return BIT(SEG_D) | BIT(SEG_E) | BIT(SEG_F) | BIT(SEG_G);
	case 'U':
		return BIT(SEG_B) | BIT(SEG_C) | BIT(SEG_D) | BIT(SEG_E) | BIT(SEG_F);
	case 'V':
		return BIT(SEG_C) | BIT(SEG_D) | BIT(SEG_E);
	case 'W':
		return BIT(SEG_B) | BIT(SEG_D) | BIT(SEG_F);
	case 'X':
		return BIT(SEG_B) | BIT(SEG_C) | BIT(SEG_E) | BIT(SEG_F) | BIT(SEG_G);
	case 'Y':
		return BIT(SEG_B) | BIT(SEG_C) | BIT(SEG_D) | BIT(SEG_F) | BIT(SEG_G);
	case 'Z':
		return BIT(SEG_A) | BIT(SEG_B) | BIT(SEG_D) | BIT(SEG_E) | BIT(SEG_G);
	case '.':
		return BIT(SEG_DP);
	default:
		return 0;
	}
}

static void draw_segment_char_colored(char c, int x, int y, int width, int height,
				      int thick, uint16_t active, uint16_t inactive)
{
	const uint8_t segments = segment_char_mask(c);
	const int h_len = width - (2 * thick);
	const int mid_y = (height / 2) - (thick / 2);
	const int lower_y = (height / 2) + (thick / 2);
	const int upper_h = mid_y - thick;
	const int lower_h = height - thick - lower_y;

	fill_rect(x + thick, y, h_len, thick,
		  (segments & BIT(SEG_A)) != 0 ? active : inactive);
	fill_rect(x + width - thick, y + thick, thick, upper_h,
		  (segments & BIT(SEG_B)) != 0 ? active : inactive);
	fill_rect(x + width - thick, y + lower_y, thick, lower_h,
		  (segments & BIT(SEG_C)) != 0 ? active : inactive);
	fill_rect(x + thick, y + height - thick, h_len, thick,
		  (segments & BIT(SEG_D)) != 0 ? active : inactive);
	fill_rect(x, y + lower_y, thick, lower_h,
		  (segments & BIT(SEG_E)) != 0 ? active : inactive);
	fill_rect(x, y + thick, thick, upper_h,
		  (segments & BIT(SEG_F)) != 0 ? active : inactive);
	fill_rect(x + thick, y + mid_y, h_len, thick,
		  (segments & BIT(SEG_G)) != 0 ? active : inactive);
	fill_rect(x + width - thick, y + height - thick, thick, thick,
		  (segments & BIT(SEG_DP)) != 0 ? active : inactive);
}

static void draw_segment_char(char c, int x, int y, int width, int height, int thick)
{
	draw_segment_char_colored(c, x, y, width, height, thick,
				  RGB565(0x00, 0xe5, 0xff), RGB565(0x00, 0x00, 0x00));
}

static void draw_passkey(unsigned int passkey)
{
	char text[7];
	int digit_gap = 6;
	int digit_h = DISPLAY_HEIGHT - 28;
	int digit_w;
	int digit_t;
	int total_w;
	int start_x;
	int start_y;

	passkey %= 1000000U;
	for (int idx = 5; idx >= 0; idx--) {
		text[idx] = '0' + (passkey % 10U);
		passkey /= 10U;
	}
	text[6] = '\0';

	fill_screen(RGB565(0x00, 0x00, 0x00));
	draw_centered_small_text("BT PIN", 4, 2, RGB565(0xf0, 0xf0, 0xf0));

	if (digit_h > 48) {
		digit_h = 48;
	}
	if (digit_h < 24) {
		digit_h = DISPLAY_HEIGHT - 6;
	}

	digit_w = (digit_h * 7) / 12;
	total_w = (6 * digit_w) + (5 * digit_gap);
	if (total_w > DISPLAY_WIDTH - 4) {
		digit_w = (DISPLAY_WIDTH - 4 - (5 * digit_gap)) / 6;
		total_w = (6 * digit_w) + (5 * digit_gap);
	}

	digit_t = digit_w / 5;
	if (digit_t < 3) {
		digit_t = 3;
	}

	start_x = (DISPLAY_WIDTH - total_w) / 2;
	start_y = DISPLAY_HEIGHT - digit_h - 4;

	for (int idx = 0; idx < 6; idx++) {
		draw_segment_char(text[idx], start_x + (idx * (digit_w + digit_gap)),
				  start_y, digit_w, digit_h, digit_t);
	}
}

static void draw_message(enum display_screen screen)
{
	const char *message = "BT READY";
	uint16_t color = RGB565(0x00, 0xe5, 0xff);

	switch (screen) {
	case DISPLAY_SCREEN_PAIRED:
		message = "PAIRED";
		color = RGB565(0x40, 0xff, 0x70);
		break;
	case DISPLAY_SCREEN_PAIRING_FAILED:
		message = "FAILED";
		color = RGB565(0xff, 0x40, 0x40);
		break;
	case DISPLAY_SCREEN_PAIRING_CANCELLED:
		message = "CANCEL";
		color = RGB565(0xff, 0xc0, 0x30);
		break;
	case DISPLAY_SCREEN_READY:
	default:
		break;
	}

	fill_screen(RGB565(0x00, 0x00, 0x00));
	draw_centered_small_text(message, (DISPLAY_HEIGHT - (7 * 3)) / 2, 3, color);
}

static int render_screen(enum display_screen screen, unsigned int passkey)
{
	if (screen == DISPLAY_SCREEN_PASSKEY) {
		draw_passkey(passkey);
	} else if (screen == DISPLAY_SCREEN_DASHBOARD) {
		draw_dashboard((uint16_t)atomic_get(&requested_rpm),
			       (uint16_t)atomic_get(&requested_speed),
			       (int8_t)atomic_get(&requested_gear),
			       (uint16_t)atomic_get(&requested_max_rpm),
			       (uint16_t)atomic_get(&requested_redline_rpm));
		draw_input_mode_badge();
#ifdef CONFIG_RTOS_MONITOR
	} else if (screen == DISPLAY_SCREEN_RTOS_MONITOR) {
		draw_rtos_monitor();
#endif
	} else {
		draw_message(screen);
	}

	return flush_framebuffer();
}

static void mark_display_dirty(void)
{
	atomic_set(&display_dirty, 1);
	k_sem_give(&display_update_sem);
}

static void request_screen(enum display_screen screen)
{
	atomic_set(&requested_screen, screen);
	mark_display_dirty();
}

static void display_thread(void *unused1, void *unused2, void *unused3)
{
	ARG_UNUSED(unused1);
	ARG_UNUSED(unused2);
	ARG_UNUSED(unused3);

	for (;;) {
		k_sem_take(&display_update_sem, K_FOREVER);
		k_sleep(K_MSEC(DISPLAY_REFRESH_INTERVAL_MS));
		if (!display_ready) {
			continue;
		}
		if (!atomic_cas(&display_dirty, 1, 0)) {
			continue;
		}

		const int64_t render_start_ms = k_uptime_get();

		(void)render_screen((enum display_screen)atomic_get(&requested_screen),
				    (unsigned int)atomic_get(&requested_passkey));
		rtos_monitor_report_deadline(RTOS_MONITOR_DEADLINE_DISPLAY,
					     k_uptime_get() - render_start_ms,
					     DISPLAY_REFRESH_INTERVAL_MS);
	}
}

int display_init(void)
{
	struct display_capabilities capabilities;
	int err;

	if (!device_is_ready(display_dev)) {
		return -ENODEV;
	}

	display_get_capabilities(display_dev, &capabilities);
	if (capabilities.current_pixel_format != PIXEL_FORMAT_RGB_565) {
		return -ENOTSUP;
	}

	err = render_screen(DISPLAY_SCREEN_READY, 0);
	if (err) {
		return err;
	}

	err = display_blanking_off(display_dev);
	if (err && err != -ENOSYS) {
		return err;
	}

	display_ready = true;
	mark_display_dirty();

	return 0;
}

void display_show_ready(void)
{
	request_screen(DISPLAY_SCREEN_READY);
}

void display_show_passkey(unsigned int passkey)
{
	atomic_set(&requested_passkey, passkey % 1000000U);
	request_screen(DISPLAY_SCREEN_PASSKEY);
}

void display_show_paired(void)
{
	request_screen(DISPLAY_SCREEN_PAIRED);
}

void display_show_pairing_failed(void)
{
	request_screen(DISPLAY_SCREEN_PAIRING_FAILED);
}

void display_show_pairing_cancelled(void)
{
	request_screen(DISPLAY_SCREEN_PAIRING_CANCELLED);
}

void display_show_input_mode(bool dpad_enabled)
{
	atomic_set(&requested_dpad_enabled, dpad_enabled ? 1 : 0);

	if (atomic_get(&requested_screen) == DISPLAY_SCREEN_DASHBOARD) {
		mark_display_dirty();
	}
}

void display_show_bite_point(uint8_t percent)
{
	percent = CLAMP(percent, 0, 100);

	if (atomic_get(&requested_bite_point_percent) == percent) {
		return;
	}

	atomic_set(&requested_bite_point_percent, percent);

	if (atomic_get(&requested_screen) == DISPLAY_SCREEN_DASHBOARD) {
		mark_display_dirty();
	}
}

void display_show_dashboard(uint16_t rpm, uint16_t speed, int8_t gear,
			    uint16_t max_rpm, uint16_t redline_rpm)
{
	if ((atomic_get(&requested_screen) == DISPLAY_SCREEN_DASHBOARD) &&
	    (atomic_get(&requested_rpm) == rpm) &&
	    (atomic_get(&requested_speed) == speed) &&
	    (atomic_get(&requested_gear) == gear) &&
	    (atomic_get(&requested_max_rpm) == max_rpm) &&
	    (atomic_get(&requested_redline_rpm) == redline_rpm)) {
		return;
	}

	atomic_set(&requested_rpm, rpm);
	atomic_set(&requested_speed, speed);
	atomic_set(&requested_gear, gear);
	atomic_set(&requested_max_rpm, max_rpm);
	atomic_set(&requested_redline_rpm, redline_rpm);
	atomic_set(&requested_screen, DISPLAY_SCREEN_DASHBOARD);
	mark_display_dirty();
}

#ifdef CONFIG_RTOS_MONITOR

void display_show_rtos_monitor(const struct display_rtos_monitor_snapshot *snapshot)
{
	k_mutex_lock(&display_rtos_mutex, K_FOREVER);
	requested_rtos_snapshot = *snapshot;
	k_mutex_unlock(&display_rtos_mutex);

	request_screen(DISPLAY_SCREEN_RTOS_MONITOR);
}

void display_show_rtos_log_page(void)
{
	request_screen(DISPLAY_SCREEN_RTOS_MONITOR);
}

void display_rtos_log_line(const char *line)
{
	k_mutex_lock(&display_rtos_mutex, K_FOREVER);

	for (size_t idx = 0; idx < DISPLAY_RTOS_LOG_LINE_LEN - 1U; idx++) {
		if (line[idx] == '\0') {
			rtos_log_lines[rtos_log_next][idx] = '\0';
			break;
		}

		rtos_log_lines[rtos_log_next][idx] =
			rtos_log_sanitize_char(line[idx]);
		rtos_log_lines[rtos_log_next][idx + 1U] = '\0';
	}

	rtos_log_next = (rtos_log_next + 1U) % DISPLAY_RTOS_LOG_LINES;
	if (rtos_log_count < DISPLAY_RTOS_LOG_LINES) {
		rtos_log_count++;
	}

	k_mutex_unlock(&display_rtos_mutex);

	if (atomic_get(&requested_screen) == DISPLAY_SCREEN_RTOS_MONITOR) {
		mark_display_dirty();
	}
}

#endif

#else

int display_init(void)
{
	return -ENODEV;
}

void display_show_ready(void)
{
}

void display_show_passkey(unsigned int passkey)
{
	ARG_UNUSED(passkey);
}

void display_show_paired(void)
{
}

void display_show_pairing_failed(void)
{
}

void display_show_pairing_cancelled(void)
{
}

void display_show_input_mode(bool dpad_enabled)
{
	ARG_UNUSED(dpad_enabled);
}

void display_show_bite_point(uint8_t percent)
{
	ARG_UNUSED(percent);
}

void display_show_dashboard(uint16_t rpm, uint16_t speed, int8_t gear,
			    uint16_t max_rpm, uint16_t redline_rpm)
{
	ARG_UNUSED(rpm);
	ARG_UNUSED(speed);
	ARG_UNUSED(gear);
	ARG_UNUSED(max_rpm);
	ARG_UNUSED(redline_rpm);
}

#ifdef CONFIG_RTOS_MONITOR

void display_show_rtos_monitor(const struct display_rtos_monitor_snapshot *snapshot)
{
	ARG_UNUSED(snapshot);
}

void display_show_rtos_log_page(void)
{
}

void display_rtos_log_line(const char *line)
{
	ARG_UNUSED(line);
}

#endif

#endif
