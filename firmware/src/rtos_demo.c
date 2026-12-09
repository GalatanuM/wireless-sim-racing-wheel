/*
 * Copyright (c) 2026 Galatanu Marco-Ionut
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "rtos_demo.h"

#include "rtos_monitor.h"

#include <stdbool.h>
#include <stdint.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#define RTOS_DEMO_STACK_SIZE 768
#define RTOS_DEMO_SYNC_PRIORITY 13
#define RTOS_DEMO_INTERLEAVE_PRIORITY 13
#define RTOS_DEMO_HIGH_PRIORITY 9
#define RTOS_DEMO_MEDIUM_PRIORITY 10
#define RTOS_DEMO_LOW_PRIORITY 11
#define RTOS_DEMO_DEADLOCK_PRIORITY 13

#define RTOS_DEMO_DEADLOCK_TIMEOUT_MS 200
#define RTOS_DEMO_BUSY_SLICE_US 1000

struct demo_sample {
	uint32_t sequence;
	uint32_t timestamp_ms;
};

static bool demo_started;
static atomic_t interleave_counter;

K_MSGQ_DEFINE(demo_sync_msgq, sizeof(struct demo_sample), 2, 4);
K_SEM_DEFINE(demo_sync_sem, 0, 2);

K_MUTEX_DEFINE(demo_inversion_mutex);
K_SEM_DEFINE(demo_inversion_high_sem, 0, 1);
K_SEM_DEFINE(demo_inversion_medium_sem, 0, 1);

K_MUTEX_DEFINE(demo_deadlock_mutex_a);
K_MUTEX_DEFINE(demo_deadlock_mutex_b);
K_SEM_DEFINE(demo_deadlock_start_a, 0, 1);
K_SEM_DEFINE(demo_deadlock_start_b, 0, 1);

static void demo_sync_producer_thread(void *unused1, void *unused2, void *unused3);
static void demo_sync_consumer_thread(void *unused1, void *unused2, void *unused3);
static void demo_interleave_a_thread(void *unused1, void *unused2, void *unused3);
static void demo_interleave_b_thread(void *unused1, void *unused2, void *unused3);
static void demo_inversion_low_thread(void *unused1, void *unused2, void *unused3);
static void demo_inversion_medium_thread(void *unused1, void *unused2, void *unused3);
static void demo_inversion_high_thread(void *unused1, void *unused2, void *unused3);
static void demo_deadlock_a_thread(void *unused1, void *unused2, void *unused3);
static void demo_deadlock_b_thread(void *unused1, void *unused2, void *unused3);

K_THREAD_DEFINE(demo_sync_producer_thread_id, RTOS_DEMO_STACK_SIZE,
		demo_sync_producer_thread, NULL, NULL, NULL,
		RTOS_DEMO_SYNC_PRIORITY, 0, SYS_FOREVER_MS);
K_THREAD_DEFINE(demo_sync_consumer_thread_id, RTOS_DEMO_STACK_SIZE,
		demo_sync_consumer_thread, NULL, NULL, NULL,
		RTOS_DEMO_SYNC_PRIORITY, 0, SYS_FOREVER_MS);
K_THREAD_DEFINE(demo_interleave_a_thread_id, RTOS_DEMO_STACK_SIZE,
		demo_interleave_a_thread, NULL, NULL, NULL,
		RTOS_DEMO_INTERLEAVE_PRIORITY, 0, SYS_FOREVER_MS);
K_THREAD_DEFINE(demo_interleave_b_thread_id, RTOS_DEMO_STACK_SIZE,
		demo_interleave_b_thread, NULL, NULL, NULL,
		RTOS_DEMO_INTERLEAVE_PRIORITY, 0, SYS_FOREVER_MS);
K_THREAD_DEFINE(demo_inversion_low_thread_id, RTOS_DEMO_STACK_SIZE,
		demo_inversion_low_thread, NULL, NULL, NULL,
		RTOS_DEMO_LOW_PRIORITY, 0, SYS_FOREVER_MS);
K_THREAD_DEFINE(demo_inversion_medium_thread_id, RTOS_DEMO_STACK_SIZE,
		demo_inversion_medium_thread, NULL, NULL, NULL,
		RTOS_DEMO_MEDIUM_PRIORITY, 0, SYS_FOREVER_MS);
K_THREAD_DEFINE(demo_inversion_high_thread_id, RTOS_DEMO_STACK_SIZE,
		demo_inversion_high_thread, NULL, NULL, NULL,
		RTOS_DEMO_HIGH_PRIORITY, 0, SYS_FOREVER_MS);
K_THREAD_DEFINE(demo_deadlock_a_thread_id, RTOS_DEMO_STACK_SIZE,
		demo_deadlock_a_thread, NULL, NULL, NULL,
		RTOS_DEMO_DEADLOCK_PRIORITY, 0, SYS_FOREVER_MS);
K_THREAD_DEFINE(demo_deadlock_b_thread_id, RTOS_DEMO_STACK_SIZE,
		demo_deadlock_b_thread, NULL, NULL, NULL,
		RTOS_DEMO_DEADLOCK_PRIORITY, 0, SYS_FOREVER_MS);

void rtos_demo_start(void)
{
	if (demo_started) {
		return;
	}

	demo_started = true;
	rtos_monitor_log("DEMO START");
	rtos_monitor_log("SYNC MSGQ SEM");
	rtos_monitor_log("INV MUTEX PI");
	rtos_monitor_log("DEADLOCK TIMEOUT");

	k_thread_start(demo_sync_producer_thread_id);
	k_thread_start(demo_sync_consumer_thread_id);
	k_thread_start(demo_interleave_a_thread_id);
	k_thread_start(demo_interleave_b_thread_id);
	k_thread_start(demo_inversion_low_thread_id);
	k_thread_start(demo_inversion_medium_thread_id);
	k_thread_start(demo_inversion_high_thread_id);
	k_thread_start(demo_deadlock_a_thread_id);
	k_thread_start(demo_deadlock_b_thread_id);
}

static void demo_log_counter(const char *prefix, uint32_t value)
{
	char line[32];

	snprintk(line, sizeof(line), "%s %03u", prefix, value % 1000U);
	rtos_monitor_log(line);
}

static void demo_busy_ms(uint32_t duration_ms)
{
	const int64_t end_ms = k_uptime_get() + duration_ms;

	while (k_uptime_get() < end_ms) {
		k_busy_wait(RTOS_DEMO_BUSY_SLICE_US);
	}
}

static void demo_sync_producer_thread(void *unused1, void *unused2, void *unused3)
{
	uint32_t sequence = 0U;

	ARG_UNUSED(unused1);
	ARG_UNUSED(unused2);
	ARG_UNUSED(unused3);

	for (;;) {
		struct demo_sample sample = {
			.sequence = sequence,
			.timestamp_ms = (uint32_t)k_uptime_get(),
		};

		if (k_msgq_put(&demo_sync_msgq, &sample, K_NO_WAIT) != 0) {
			k_msgq_purge(&demo_sync_msgq);
			(void)k_msgq_put(&demo_sync_msgq, &sample, K_NO_WAIT);
		}

		k_sem_give(&demo_sync_sem);
		demo_log_counter("SYNC PROD", sequence);

		sequence++;
		if ((sequence % 4U) == 0U) {
			k_sem_give(&demo_deadlock_start_a);
			k_sem_give(&demo_deadlock_start_b);
		}

		k_sleep(K_SECONDS(2));
	}
}

static void demo_sync_consumer_thread(void *unused1, void *unused2, void *unused3)
{
	ARG_UNUSED(unused1);
	ARG_UNUSED(unused2);
	ARG_UNUSED(unused3);

	for (;;) {
		struct demo_sample sample;

		k_sem_take(&demo_sync_sem, K_FOREVER);
		if (k_msgq_get(&demo_sync_msgq, &sample, K_NO_WAIT) == 0) {
			demo_log_counter("SYNC CONS", sample.sequence);
		}
	}
}

static void demo_interleave_a_thread(void *unused1, void *unused2, void *unused3)
{
	ARG_UNUSED(unused1);
	ARG_UNUSED(unused2);
	ARG_UNUSED(unused3);

	for (;;) {
		demo_log_counter("INT A", (uint32_t)atomic_inc(&interleave_counter));
		k_sleep(K_MSEC(900));
	}
}

static void demo_interleave_b_thread(void *unused1, void *unused2, void *unused3)
{
	ARG_UNUSED(unused1);
	ARG_UNUSED(unused2);
	ARG_UNUSED(unused3);

	for (;;) {
		demo_log_counter("INT B", (uint32_t)atomic_inc(&interleave_counter));
		k_sleep(K_MSEC(1100));
	}
}

static void demo_inversion_low_thread(void *unused1, void *unused2, void *unused3)
{
	ARG_UNUSED(unused1);
	ARG_UNUSED(unused2);
	ARG_UNUSED(unused3);

	for (;;) {
		k_sleep(K_SECONDS(6));
		k_mutex_lock(&demo_inversion_mutex, K_FOREVER);
		rtos_monitor_log("INV LOW LOCK");

		k_sem_give(&demo_inversion_high_sem);
		k_sleep(K_MSEC(20));
		k_sem_give(&demo_inversion_medium_sem);

		demo_busy_ms(140);
		k_mutex_unlock(&demo_inversion_mutex);
		rtos_monitor_log("INV LOW FREE");
	}
}

static void demo_inversion_medium_thread(void *unused1, void *unused2, void *unused3)
{
	ARG_UNUSED(unused1);
	ARG_UNUSED(unused2);
	ARG_UNUSED(unused3);

	for (;;) {
		k_sem_take(&demo_inversion_medium_sem, K_FOREVER);
		rtos_monitor_log("INV MED RUN");
		demo_busy_ms(180);
		rtos_monitor_log("INV MED DONE");
	}
}

static void demo_inversion_high_thread(void *unused1, void *unused2, void *unused3)
{
	ARG_UNUSED(unused1);
	ARG_UNUSED(unused2);
	ARG_UNUSED(unused3);

	for (;;) {
		int64_t wait_ms;
		int64_t start_ms;

		k_sem_take(&demo_inversion_high_sem, K_FOREVER);
		rtos_monitor_log("INV HIGH WAIT");
		start_ms = k_uptime_get();
		k_mutex_lock(&demo_inversion_mutex, K_FOREVER);

		wait_ms = k_uptime_get() - start_ms;
		if (wait_ms < 0) {
			wait_ms = 0;
		}
		demo_log_counter("INV HIGH GOT", (uint32_t)wait_ms);
		k_mutex_unlock(&demo_inversion_mutex);
	}
}

static void demo_deadlock_a_thread(void *unused1, void *unused2, void *unused3)
{
	ARG_UNUSED(unused1);
	ARG_UNUSED(unused2);
	ARG_UNUSED(unused3);

	for (;;) {
		k_sem_take(&demo_deadlock_start_a, K_FOREVER);
		k_mutex_lock(&demo_deadlock_mutex_a, K_FOREVER);
		rtos_monitor_log("DEAD A GOT A");
		k_sleep(K_MSEC(80));

		if (k_mutex_lock(&demo_deadlock_mutex_b,
				 K_MSEC(RTOS_DEMO_DEADLOCK_TIMEOUT_MS)) != 0) {
			rtos_monitor_log("DEAD A TIMEOUT");
		} else {
			rtos_monitor_log("DEAD A BOTH");
			k_mutex_unlock(&demo_deadlock_mutex_b);
		}

		k_mutex_unlock(&demo_deadlock_mutex_a);
	}
}

static void demo_deadlock_b_thread(void *unused1, void *unused2, void *unused3)
{
	ARG_UNUSED(unused1);
	ARG_UNUSED(unused2);
	ARG_UNUSED(unused3);

	for (;;) {
		k_sem_take(&demo_deadlock_start_b, K_FOREVER);
		k_mutex_lock(&demo_deadlock_mutex_b, K_FOREVER);
		rtos_monitor_log("DEAD B GOT B");
		k_sleep(K_MSEC(80));

		if (k_mutex_lock(&demo_deadlock_mutex_a,
				 K_MSEC(RTOS_DEMO_DEADLOCK_TIMEOUT_MS)) != 0) {
			rtos_monitor_log("DEAD B TIMEOUT");
		} else {
			rtos_monitor_log("DEAD B BOTH");
			k_mutex_unlock(&demo_deadlock_mutex_a);
		}

		k_mutex_unlock(&demo_deadlock_mutex_b);
	}
}
