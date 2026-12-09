/*
 * Copyright (c) 2026 Galatanu Marco-Ionut
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef RTOS_DEMO_H_
#define RTOS_DEMO_H_

#include <zephyr/sys/util.h>

#ifdef CONFIG_RTOS_DEMO
void rtos_demo_start(void);
#else
static inline void rtos_demo_start(void)
{
}
#endif

#endif /* RTOS_DEMO_H_ */
