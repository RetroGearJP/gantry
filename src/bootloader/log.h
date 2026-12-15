/*
 * log.h - The log on the screen
 *
 * It adds events one by one, each with its time (in seconds since power-on). At the bottom, it goes back to its first
 * row. The row after the latest event is kept empty, and an event is never split between the bottom and the top.
 *
 * The log lines are also sent to gantry ("#LOG:<line>"). Apart from drawing, they are collected in a send queue, and
 * log_send () sends them before the next response (they are never mixed into '=' records or the data of SD card files).
 * Error lines (red) and warning lines (yellow) are not sent (gantry prints those in its own words).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef LOG_H
#define LOG_H

#include "io.h"

/* Use the rows from nFirstRow (1 or more) to the bottom of the screen for the log (there must be at least 2). Until
 * this is called (also when there is no screen), nothing is drawn, and the lines are only sent to gantry */
void log_init (unsigned nFirstRow);

/*
 * Add the event pText with the time nMicros (the value of timer_micros () at the event, which must not be more than
 * about 71.6 minutes ago). The time is gray, so that the color nColor of the text stands out. Events that always appear
 * (such as the SD card information) have gray text too. pText is also gray from character nGrayFrom on (values for
 * development; ~0U for no gray part)
 */
void log_line (const char *pText, u32 nColor, unsigned nGrayFrom, unsigned nMicros);

/* Add it with the current time */
void log_event (const char *pText, u32 nColor);

/* While bHeld is not 0, lines that are added are not sent to gantry (such as lines made after the response for an
 * error, so that they are not left for the next run of gantry) */
void log_hold (int bHeld);

/* Add a line only to the send queue for gantry, not to the screen */
void log_send_later (const char *pText);

/* Send the lines in the send queue as "#LOG:<line>\r\n" (and "#LOG:(<N> more lines not sent)" if some did not fit) */
void log_send (void);

#endif
