/*
 * lamp.h - The lamps for serial input and output on the title line ("RX TX")
 *
 * They are lit only during communication. RX is green while receiving and red after a receive error (kept for
 * ERROR_HOLD_US); TX is yellow while sending.
 * uart.c records the activity, and lamp_draw_step () looks at it and draws one pixel row of a character at a time.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef LAMP_H
#define LAMP_H

#define LAMP_COLUMNS	5			/* number of columns of "RX TX" */

/* Draw the lamps, off, from column nColumn of row nRow. Until this is called (also when there is no screen), the
 * other functions do nothing */
void lamp_init (unsigned nColumn, unsigned nRow, unsigned nBootBaud);

/* Do one small step of drawing. Returns 0 if there is nothing to do */
int lamp_draw_step (void);

/* About to send: light TX and draw it at once. Call it before sending, because there is no chance to draw while
 * sending */
void lamp_sending (void);

/* A receive error was found: make RX red (lamp_draw_step () draws it) */
void lamp_rx_error (void);

/* Turn the lamps off, and do not light them any more (before starting a kernel) */
void lamp_stop (void);

#endif
