/*
 * lamp.c - The lamps for serial input and output on the title line. See lamp.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "lamp.h"
#include "fb.h"
#include "font.h"
#include "timer.h"
#include "uart.h"

#define LAMP_HOLD_US	100000		/* how long a lamp stays lit after the last activity (so that even a single
									 * character can be seen) */
#define ERROR_HOLD_US	2000000		/* how long the red of an error stays */

#define COLOR_OFF		0x3298		/* text of a lamp that is off: a slightly lighter blue that blends into the blue
									 * of the title line */

#define TEXT_LENGTH		2			/* number of characters of "RX" and "TX" */
#define GLYPH_ROWS		(TEXT_LENGTH * FONT_HEIGHT)	/* number of steps to draw one lamp */

#define LAMP_RX			0
#define LAMP_TX			1
#define LAMP_COUNT		2

typedef enum
{
	STATE_OFF,
	STATE_ON,
	STATE_ERROR						/* RX only */
}
TLampState;

static struct
{
	const char	*pText;
	u32			nOnColor;
	TLampState	State;				/* state to draw */
	TLampState	Drawn;				/* state drawn */
	unsigned	nLastMicros;		/* time of the last activity (during the red of an error, the time of the last
									 * error) */
}
s_Lamps[LAMP_COUNT] =
{
	{"RX", COLOR_GREEN,  STATE_OFF, STATE_OFF, 0},
	{"TX", COLOR_YELLOW, STATE_OFF, STATE_OFF, 0}
};

static int s_bActive;
static unsigned s_nColumn;
static unsigned s_nRow;
static unsigned s_nBootBaud;

/* The lamp being drawn. LAMP_COUNT if there is none */
static unsigned s_nDrawLamp = LAMP_COUNT;
static unsigned s_nDrawRow;			/* next pixel row to draw (0 to GLYPH_ROWS - 1) */
static TLampState s_DrawState;

static void draw_row (unsigned nLamp, TLampState State, unsigned nRow)
{
	/* Red text is hard to read on the blue of the title line, so an error is drawn in white on red */
	u32 nForeground = State == STATE_ERROR ? COLOR_WHITE : State == STATE_ON ? s_Lamps[nLamp].nOnColor : COLOR_OFF;
	u32 nBackground = State == STATE_ERROR ? COLOR_RED : COLOR_BLUE;

	unsigned nChar = nRow / FONT_HEIGHT;
	fb_draw_glyph_row (s_nColumn + nLamp * (TEXT_LENGTH + 1) + nChar, s_nRow, s_Lamps[nLamp].pText[nChar],
	                   nRow % FONT_HEIGHT, nForeground, nBackground);
}

/* Draw a lamp all at once */
static void draw_lamp (unsigned nLamp)
{
	if (s_nDrawLamp == nLamp)
	{
		s_nDrawLamp = LAMP_COUNT;
	}

	for (unsigned nRow = 0; nRow < GLYPH_ROWS; nRow++)
	{
		draw_row (nLamp, s_Lamps[nLamp].State, nRow);
	}
	s_Lamps[nLamp].Drawn = s_Lamps[nLamp].State;
}

static void set_state (unsigned nLamp, TLampState State, unsigned nMicros)
{
	s_Lamps[nLamp].State = State;
	s_Lamps[nLamp].nLastMicros = nMicros;
}

/* Decide the states to draw from the activity since the last call and the time that has passed */
static void update_states (void)
{
	unsigned nActivity = uart_take_activity ();
	if (nActivity == 0 && s_Lamps[LAMP_RX].State == STATE_OFF && s_Lamps[LAMP_TX].State == STATE_OFF)
	{
		return;
	}

	unsigned nNow = timer_micros ();
	for (unsigned i = 0; i < LAMP_COUNT; i++)
	{
		unsigned nHold = s_Lamps[i].State == STATE_ERROR ? ERROR_HOLD_US : LAMP_HOLD_US;
		if (s_Lamps[i].State != STATE_OFF && nNow - s_Lamps[i].nLastMicros >= nHold)
		{
			s_Lamps[i].State = STATE_OFF;
		}
	}

	if (nActivity & UART_SEEN_TX)
	{
		set_state (LAMP_TX, STATE_ON, nNow);
	}

	/* At a speed higher than the start speed, a break is the signal of gantry to go back to the start speed, so it
	 * is not an error */
	if (   (nActivity & UART_SEEN_FRAMING)
	    || ((nActivity & UART_SEEN_BREAK) && uart_get_baud () == s_nBootBaud))
	{
		set_state (LAMP_RX, STATE_ERROR, nNow);
	}
	else if ((nActivity & UART_SEEN_RX) && s_Lamps[LAMP_RX].State != STATE_ERROR)
	{
		set_state (LAMP_RX, STATE_ON, nNow);
	}
}

void lamp_init (unsigned nColumn, unsigned nRow, unsigned nBootBaud)
{
	s_nColumn = nColumn;
	s_nRow = nRow;
	s_nBootBaud = nBootBaud;
	s_bActive = 1;

	draw_lamp (LAMP_RX);
	draw_lamp (LAMP_TX);
}

int lamp_draw_step (void)
{
	if (!s_bActive)
	{
		return 0;
	}

	if (s_nDrawLamp < LAMP_COUNT)
	{
		draw_row (s_nDrawLamp, s_DrawState, s_nDrawRow);
		if (++s_nDrawRow >= GLYPH_ROWS)
		{
			s_Lamps[s_nDrawLamp].Drawn = s_DrawState;
			s_nDrawLamp = LAMP_COUNT;
		}

		return 1;
	}

	update_states ();

	for (unsigned i = 0; i < LAMP_COUNT; i++)
	{
		if (s_Lamps[i].State != s_Lamps[i].Drawn)
		{
			s_nDrawLamp = i;
			s_nDrawRow = 0;
			s_DrawState = s_Lamps[i].State;

			return 1;
		}
	}

	return 0;
}

void lamp_sending (void)
{
	if (!s_bActive)
	{
		return;
	}

	set_state (LAMP_TX, STATE_ON, timer_micros ());
	if (s_Lamps[LAMP_TX].Drawn != STATE_ON || s_nDrawLamp == LAMP_TX)
	{
		draw_lamp (LAMP_TX);
	}
}

void lamp_rx_error (void)
{
	if (s_bActive)
	{
		set_state (LAMP_RX, STATE_ERROR, timer_micros ());
	}
}

void lamp_stop (void)
{
	if (!s_bActive)
	{
		return;
	}

	s_bActive = 0;
	for (unsigned i = 0; i < LAMP_COUNT; i++)
	{
		s_Lamps[i].State = STATE_OFF;
		draw_lamp (i);
	}
}
