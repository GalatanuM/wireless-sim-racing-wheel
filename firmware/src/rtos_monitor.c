/*
 * Copyright (c) 2026 Galatanu Marco-Ionut
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "rtos_monitor.h"

#include "display.h"

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/mem_stats.h>
#include <zephyr/sys/sys_heap.h>
#include <zephyr/sys/util.h>

#define RTOS_MONITOR_THREAD_STACK_SIZE 1536
#define RTOS_MONITOR_THREAD_PRIORITY 14

#define DISPLAY_THREAD_STACK_SIZE_BYTES 3072
#define GAMEPAD_INPUT_THREAD_STACK_SIZE_BYTES 2048
#define HOG_THREAD_STACK_SIZE_BYTES 2048
#define TELEMETRY_THREAD_STACK_SIZE_BYTES 1024

extern const k_tid_t display_thread_id;
extern const k_tid_t gamepad_input_thread_id;
extern const k_tid_t hog_thread_id;
extern const k_tid_t telemetry_thread_id;

struct monitored_thread {
	const char *tag;
	const k_tid_t *thread_id;
	uint16_t stack_size;
};

static bool monitor_thread_started;
static atomic_t max_latency_ms;
static atomic_t deadline_misses[RTOS_MONITOR_DEADLINE_COUNT];
static atomic_t deadline_max_ms[RTOS_MONITOR_DEADLINE_COUNT];

K_HEAP_DEFINE(rtos_monitor_heap, CONFIG_RTOS_MONITOR_HEAP_SIZE);

static void rtos_monitor_thread(void *unused1, void *unused2, void *unused3);

K_THREAD_DEFINE(rtos_monitor_thread_id, RTOS_MONITOR_THREAD_STACK_SIZE,
		rtos_monitor_thread, NULL, NULL, NULL,
		RTOS_MONITOR_THREAD_PRIORITY, 0, SYS_FOREVER_MS);

static const struct monitored_thread monitored_threads[DISPLAY_RTOS_STACK_COUNT] = {
	{ "DSP", &display_thread_id, DISPLAY_THREAD_STACK_SIZE_BYTES },
	{ "INP", &gamepad_input_thread_id, GAMEPAD_INPUT_THREAD_STACK_SIZE_BYTES },
	{ "HID", &hog_thread_id, HOG_THREAD_STACK_SIZE_BYTES },
	{ "TEL", &telemetry_thread_id, TELEMETRY_THREAD_STACK_SIZE_BYTES },
	{ "MON", &rtos_monitor_thread_id, RTOS_MONITOR_THREAD_STACK_SIZE },
};

void rtos_monitor_start(void)
{
	if (monitor_thread_started) {
		return;
	}

	monitor_thread_started = true;
	display_rtos_log_line("MONITOR START");
	k_thread_start(rtos_monitor_thread_id);
}

static void atomic_set_max_value(atomic_t *target, atomic_val_t value)
{
	atomic_val_t old = atomic_get(target);

	while ((value > old) && !atomic_cas(target, old, value)) {
		old = atomic_get(target);
	}
}

void rtos_monitor_report_deadline(enum rtos_monitor_deadline_id id,
				  int64_t elapsed_ms, int64_t deadline_ms)
{
	if ((id < 0) || (id >= RTOS_MONITOR_DEADLINE_COUNT) ||
	    (elapsed_ms < 0) || (deadline_ms < 0)) {
		return;
	}

	if (elapsed_ms > INT_MAX) {
		elapsed_ms = INT_MAX;
	}

	atomic_set_max_value(&deadline_max_ms[id], (atomic_val_t)elapsed_ms);

	if (elapsed_ms > deadline_ms) {
		atomic_inc(&deadline_misses[id]);
	}
}

void rtos_monitor_log(const char *line)
{
	display_rtos_log_line(line);
}

static uint16_t clamp_u16(size_t value)
{
	if (value > UINT16_MAX) {
		return UINT16_MAX;
	}

	return (uint16_t)value;
}

static uint8_t stack_used_percent(uint16_t used, uint16_t total)
{
	if (total == 0U) {
		return 0U;
	}

	return (uint8_t)CLAMP(((uint32_t)used * 100U + (total / 2U)) / total,
			      0U, 100U);
}

static void fill_stack_usage(struct display_rtos_stack_usage *usage,
			     const struct monitored_thread *thread)
{
	size_t unused = 0U;
	uint16_t used = 0U;
	int err;

	usage->tag[0] = thread->tag[0];
	usage->tag[1] = thread->tag[1];
	usage->tag[2] = thread->tag[2];
	usage->tag[3] = '\0';
	usage->total_bytes = thread->stack_size;

	err = k_thread_stack_space_get(*thread->thread_id, &unused);
	if (err == 0) {
		if (unused < thread->stack_size) {
			used = thread->stack_size - (uint16_t)unused;
		}
	}

	usage->used_bytes = used;
	usage->used_percent = stack_used_percent(used, thread->stack_size);
}

static void sample_heap(struct sys_memory_stats *stats, uint32_t cycle)
{
	const size_t probe_size = 32U + ((cycle % 4U) * 32U);
	void *probe = k_heap_alloc(&rtos_monitor_heap, probe_size, K_NO_WAIT);

	if (sys_heap_runtime_stats_get(&rtos_monitor_heap.heap, stats) != 0) {
		*stats = (struct sys_memory_stats){ 0 };
	}

	if (probe != NULL) {
		k_heap_free(&rtos_monitor_heap, probe);
	}
}

static uint32_t total_deadline_misses(void)
{
	uint32_t total = 0U;

	for (uint8_t idx = 0; idx < RTOS_MONITOR_DEADLINE_COUNT; idx++) {
		total += (uint32_t)MAX(atomic_get(&deadline_misses[idx]), 0);
	}

	return total;
}

static void build_snapshot(struct display_rtos_monitor_snapshot *snapshot,
			   uint16_t latency_ms, uint32_t cycle)
{
	struct sys_memory_stats heap_stats;

	*snapshot = (struct display_rtos_monitor_snapshot){ 0 };
	snapshot->uptime_s = (uint32_t)(k_uptime_get() / 1000LL);
	snapshot->latency_ms = latency_ms;
	snapshot->max_latency_ms = (uint16_t)CLAMP(atomic_get(&max_latency_ms),
						   0, UINT16_MAX);
	snapshot->deadline_misses = total_deadline_misses();
	snapshot->stack_count = ARRAY_SIZE(monitored_threads);

	for (uint8_t idx = 0; idx < ARRAY_SIZE(monitored_threads); idx++) {
		fill_stack_usage(&snapshot->stacks[idx], &monitored_threads[idx]);
	}

	sample_heap(&heap_stats, cycle);
	snapshot->heap_used_bytes = clamp_u16(heap_stats.allocated_bytes);
	snapshot->heap_free_bytes = clamp_u16(heap_stats.free_bytes);
	snapshot->heap_max_used_bytes = clamp_u16(heap_stats.max_allocated_bytes);
}

static void rtos_monitor_thread(void *unused1, void *unused2, void *unused3)
{
	uint32_t cycle = 0U;

	ARG_UNUSED(unused1);
	ARG_UNUSED(unused2);
	ARG_UNUSED(unused3);

	for (;;) {
		struct display_rtos_monitor_snapshot snapshot;
		const int64_t sleep_start_ms = k_uptime_get();
		int64_t latency_ms;

		k_sleep(K_MSEC(CONFIG_RTOS_MONITOR_PERIOD_MS));

		latency_ms = k_uptime_get() - sleep_start_ms -
			     CONFIG_RTOS_MONITOR_PERIOD_MS;
		if (latency_ms < 0) {
			latency_ms = 0;
		}
		if (latency_ms > UINT16_MAX) {
			latency_ms = UINT16_MAX;
		}

		atomic_set_max_value(&max_latency_ms, (atomic_val_t)latency_ms);
		build_snapshot(&snapshot, (uint16_t)latency_ms, cycle);

		display_show_rtos_monitor(&snapshot);

		cycle++;
	}
}
