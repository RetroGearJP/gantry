/*
 * header.h - The header of the screen
 *
 * It has the title line (with the current speed at the right edge, and the lamps for receiving and sending (lamp.h) to
 * the left of it), the board line (model, SoC, RAM and GPU memory, firmware), the health line (health.h), and the
 * settings line (UART clock, start speed, screen size, loaderdelay).
 * Lines other than the health line are wrapped if they do not fit the columns.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef HEADER_H
#define HEADER_H

#include "line.h"

/* Read the board values for the header through the mailbox. Call it once at start, before the other functions (they
 * are read even without a screen, and sent to gantry) */
void header_read_board (void);

/* The text of the board line */
const char *header_board (void);

/* If there was a power problem (such as low voltage) at start, set pLine to "Warning: the Pi reports <problem>, ..."
 * and return 1.
 * Returns 0 if there was none */
int header_power_warning (TLine *pLine);

/*
 * After fb_init (), draw the header from row 0 of the screen and return its number of rows. If fewer than nRowsAfter
 * rows would be left after the header, draws nothing and returns 0. nLoaderDelayMillis is loaderdelay in cmdline.txt,
 * and nBootBaud is the start speed (the initial value of the current speed)
 */
unsigned header_init (unsigned nLoaderDelayMillis, unsigned nBootBaud, unsigned nRowsAfter);

/* Redraw the current speed on the title line. Does nothing until header_init () has drawn the header (also when
 * there is no screen) */
void header_draw_baud (unsigned nBaud);

#endif
