/*
 * status.h - Draws the status line and the progress bar little by little
 *
 * status_set_text () and status_set_bar () decide what to draw (the characters and their color, the width of the bar
 * and the percentage), and each call of status_draw_step () draws only a little of it. One step copies 16 columns of
 * new text, or draws one pixel row of a character (at most 16 words) or 4 pixels of the width of the bar. This takes
 * much less time than the receive FIFO needs to fill up (16 characters; 174 microseconds at 921600). Use all of these
 * only after fb_init () has succeeded.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef STATUS_H
#define STATUS_H

#include "io.h"

/* Use row nRow of the screen for the status line and row nBarRow for the progress bar (both rows must be empty;
 * nothing is taken as drawn yet) */
void status_init (unsigned nRow, unsigned nBarRow);

/* Set what to draw on the status line (what goes beyond the columns of the screen is discarded). status_draw_step ()
 * copies the characters little by little, so pText must be kept unchanged until they have been copied
 * (status_is_drawing () becomes 0) */
void status_set_text (const char *pText, u32 nColor);

/* The same as status_set_text (), for the text pHead followed by pTail (both must be kept until they have been
 * copied) */
void status_set_texts (const char *pHead, const char *pTail, u32 nColor);

/* Set the width of the bar to draw (in pixels, rounded down to an even number), and the percentage to show to the
 * left of the bar ("<N>%", aligned to the right of 4 columns; not shown if negative) */
void status_set_bar (unsigned nWidth, int nPercent);
unsigned status_bar_full_width (void);	/* full width */

/* Nonzero while a character is being drawn or new text is being copied (status_draw_step () finishes that first) */
int status_is_drawing (void);

/* Do one small step of drawing. Returns 0 if there is nothing to do */
int status_draw_step (void);

/* Repaint the part of the bar that is drawn, and the percentage, in nColor (on an error, the part up to where it
 * stopped becomes red). The width to draw does not change. The percentage becomes white again at the next
 * status_set_bar (). Call it where nothing is being received, after status_draw_step () has finished drawing */
void status_paint_bar (u32 nColor);

#endif
