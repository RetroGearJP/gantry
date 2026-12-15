/*
 * timer.h - Time in microseconds
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef TIMER_H
#define TIMER_H

/* A count of microseconds that never stops (it wraps around to 0 after about 71.6 minutes; get elapsed time by
 * subtraction) */
unsigned timer_micros (void);

/* The same count in 64 bits (does not wrap around). The lower 32 bits are the same as timer_micros () */
unsigned long long timer_micros_long (void);

void timer_delay_micros (unsigned nMicros);	/* waits nMicros microseconds */

#endif
