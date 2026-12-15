/*
 * health.h - The health line (ARM clock, SoC temperature, power state)
 *
 * The ARM clock stays at its value at start. The temperature and the power state are read again every second, and only
 * what has changed is drawn, one pixel row of a character at a time, like the lamps (lamp.h). It does not wait for the
 * answer of the mailbox (mbox_begin ()), so that nothing is lost even in the middle of a transfer.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef HEALTH_H
#define HEALTH_H

#include "io.h"

#define HEALTH_POWER_MARKS	4		/* number of kinds of power problems */

/* The words for power problem number nMark ("under-voltage now" and so on) in nThrottled, a value of
 * TAG_GET_THROTTLED. 0 if it is not set */
const char *health_power_mark (u32 nThrottled, unsigned nMark);

/* Draw pClock, the temperature and the power state in row nRow. The temperature is read here, and nThrottled is used
 * for the power state (not shown if bThrottledKnown is 0). Until this is called (also when there is no screen), the
 * other functions do nothing */
void health_init (unsigned nRow, const char *pClock, int bThrottledKnown, u32 nThrottled);

/* Do one small step of drawing, or read the values again. Returns 0 if there is nothing to draw (also when it is
 * only waiting for an answer) */
int health_draw_step (void);

/* Finish what is being drawn, receive the answer, and do not read any more (before starting a kernel, so that no
 * answer is left in the mailbox for the kernel) */
void health_stop (void);

#endif
