/*
 * log.c - The log on the screen. See log.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "log.h"
#include "fb.h"
#include "line.h"
#include "wrap.h"
#include "uart.h"
#include "timer.h"
#include "protocol.h"

static unsigned s_nFirstRow;			/* first row of the log; 0 if it cannot be drawn yet */
static unsigned s_nNextRow;				/* row where the next event is written */

/* For each row of the screen, nonzero if it continues an event from the row before (from the 2nd row of a wrapped
 * line) */
static char s_Continued[FB_MAX_HEIGHT / FONT_HEIGHT];

/* The send queue for gantry (gantry can hold LOG_SEND_SIZE) */
static char s_Send[LOG_SEND_SIZE];
static unsigned s_nSendLength;
static unsigned s_nDropped;				/* number of lines that did not fit the send queue */
static int s_bHeld;

void log_init (unsigned nFirstRow)
{
	s_nFirstRow = nFirstRow;
	s_nNextRow = nFirstRow;
}

void log_hold (int bHeld)
{
	s_bHeld = bHeld;
}

void log_send_later (const char *pText)
{
	static const char Head[] = "#LOG:";

	unsigned nLength = 0;
	while (pText[nLength] != '\0')
	{
		nLength++;
	}

	if (s_nSendLength + sizeof Head - 1 + nLength + 2 > LOG_SEND_SIZE)
	{
		s_nDropped++;
		return;
	}

	char *pOut = &s_Send[s_nSendLength];
	for (const char *p = Head; *p != '\0'; p++)
	{
		*pOut++ = *p;
	}
	for (unsigned i = 0; i < nLength; i++)
	{
		*pOut++ = (unsigned char) pText[i] < 0x20 ? '?' : pText[i];		/* do not send control characters, which
																		 * would end the line */
	}
	*pOut++ = '\r';
	*pOut++ = '\n';

	s_nSendLength = (unsigned) (pOut - s_Send);
}

void log_send (void)
{
	for (unsigned i = 0; i < s_nSendLength; i++)
	{
		uart_putc (s_Send[i]);
	}
	s_nSendLength = 0;

	if (s_nDropped != 0)
	{
		uart_puts ("#LOG:(");
		uart_put_dec (s_nDropped);
		uart_puts (s_nDropped == 1 ? " more line not sent)\r\n" : " more lines not sent)\r\n");
		s_nDropped = 0;
	}
}

static void clear_row (unsigned nRow)
{
	fb_clear_row (nRow, COLOR_BLACK);
	s_Continued[nRow] = 0;
}

/* Take and clear nCount rows for the next event, and return the first of them */
static unsigned take_rows (unsigned nCount)
{
	/* Do not split an event between the bottom and the top. If it does not fit at the bottom, clear the remaining
	 * rows and write it from the start of the area */
	unsigned nRows = fb_rows ();
	if (s_nNextRow + nCount > nRows)
	{
		for (unsigned nRow = s_nNextRow; nRow < nRows; nRow++)
		{
			clear_row (nRow);
		}

		s_nNextRow = s_nFirstRow;
	}

	unsigned nFirst = s_nNextRow;
	for (unsigned i = 0; i < nCount; i++)
	{
		clear_row (nFirst + i);
		s_Continued[nFirst + i] = i > 0;
	}

	s_nNextRow += nCount;
	if (s_nNextRow >= nRows)
	{
		s_nNextRow = s_nFirstRow;
	}

	return nFirst;
}

/* Clear the next row. Also clear the continued rows of an old event whose first row has been overwritten (so that
 * they are not left alone) */
static void clear_next_rows (void)
{
	unsigned nRows = fb_rows ();

	clear_row (s_nNextRow);
	for (unsigned nRow = s_nNextRow + 1; nRow < nRows && s_Continued[nRow]; nRow++)
	{
		clear_row (nRow);
	}
}

/* Start a line with the time nMicros (a value of timer_micros ()) */
static void init_with_time (TLine *pLine, unsigned nMicros)
{
	/* nMicros wraps around to 0 after about 71.6 minutes, so subtract the elapsed time from the current 64-bit time,
	 * which keeps the time from going back */
	unsigned long long ullNow = timer_micros_long ();
	unsigned long long ullMicros = ullNow - ((unsigned) ullNow - nMicros);

	line_init (pLine, "");
	for (unsigned nLimit = 1000000000; nLimit > 1000000 && ullMicros < nLimit; nLimit /= 10)
	{
		line_char (pLine, ' ');					/* keep the columns aligned up to 999 seconds */
	}
	line_seconds (pLine, ullMicros, 3);
}

void log_line (const char *pText, u32 nColor, unsigned nGrayFrom, unsigned nMicros)
{
	if (!s_bHeld && nColor != COLOR_RED && nColor != COLOR_YELLOW)
	{
		log_send_later (pText);
	}

	if (s_nFirstRow == 0)
	{
		return;
	}

	TLine Line;
	init_with_time (&Line, nMicros);
	unsigned nTimeLength = Line.nLength;
	line_str (&Line, "  ");
	unsigned nTextStart = Line.nLength;
	line_str (&Line, pText);

	/* If it does not fit the columns, write the rest on the next row, aligned with the start of the text. Rows
	 * beyond the area of the log are not drawn (not counting the 1 row that is kept empty) */
	TWrap Wrap;
	wrap_layout (&Wrap, &Line, nTextStart, 0);
	unsigned nMaxRows = fb_rows () - s_nFirstRow - 1;
	if (Wrap.nRows > nMaxRows)
	{
		Wrap.nRows = nMaxRows;
	}

	unsigned nRow = take_rows (Wrap.nRows);
	wrap_draw (&Wrap, nRow, 0, Line.nLength, nColor, COLOR_BLACK);
	if (nColor != COLOR_GRAY)
	{
		wrap_draw (&Wrap, nRow, 0, nTimeLength, COLOR_GRAY, COLOR_BLACK);

		if (nGrayFrom < Line.nLength - nTextStart)
		{
			wrap_draw (&Wrap, nRow, nTextStart + nGrayFrom, Line.nLength, COLOR_GRAY, COLOR_BLACK);
		}
	}

	clear_next_rows ();
}

void log_event (const char *pText, u32 nColor)
{
	log_line (pText, nColor, ~0U, timer_micros ());
}
