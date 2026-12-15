/*
 * health.c - The health line. See health.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "health.h"
#include "fb.h"
#include "mbox.h"
#include "timer.h"

#define READ_INTERVAL_US	1000000

/*
 * In the power state value (TAG_GET_THROTTLED), bits 0 to 3 are problems now, and bits 16 to 19 are problems since
 * start. On the line, the problems now come first, and then those that only occurred since start (a problem that does
 * not fit the columns is not shown, so the ones that exist now go first). If there are none, the last text is shown
 */
#define SINCE_BOOT_SHIFT	16
#define THROTTLED_MASK		(0xF | 0xF << SINCE_BOOT_SHIFT)

#define SEPARATOR_LENGTH	2			/* ", " before the words */
#define POWER_TEXT(s)		{", " s, SEPARATOR_LENGTH + sizeof s - 1}

static const struct
{
	const char	*pText;
	unsigned	nLength;
}
PowerTexts[] =
{
	POWER_TEXT ("under-voltage now"),
	POWER_TEXT ("ARM frequency capped now"),
	POWER_TEXT ("throttled now"),
	POWER_TEXT ("soft temperature limit now"),
	POWER_TEXT ("under-voltage earlier"),
	POWER_TEXT ("ARM frequency capped earlier"),
	POWER_TEXT ("throttled earlier"),
	POWER_TEXT ("soft temperature limit earlier"),
	POWER_TEXT ("power OK")
};

#define POWER_TEXTS			(sizeof PowerTexts / sizeof PowerTexts[0])

#define TEMPERATURE_LENGTH	4			/* "45.0" */

/* The request made every second. It asks for two tags together */
#define REQUEST_TEMPERATURE	2			/* start of each tag */
#define REQUEST_THROTTLED	7
#define REQUEST_WORDS		13
static volatile u32 s_Request[REQUEST_WORDS] __attribute__ ((aligned (16)));
static int s_bRequested;				/* a request was sent and its answer has not been seen yet */
static unsigned s_nLastMicros;			/* when the values were last read (when the request was sent) */

static int s_bActive;
static unsigned s_nRow;

static struct
{
	int			bShown;
	unsigned	nColumn;
	char		Text[TEMPERATURE_LENGTH];		/* characters to draw */
	char		Drawn[TEMPERATURE_LENGTH];		/* characters drawn */
}
s_Temperature;

/* The power state. When the value changes, it is drawn again from the beginning */
static struct
{
	int			bShown;
	unsigned	nFirstColumn;
	u32			nThrottled;			/* value to draw (or drawn) */
	unsigned	nText;				/* number in PowerTexts of the text that is drawn next (POWER_TEXTS: clear the
									 * rest) */
	unsigned	nPos;				/* position in it */
	unsigned	nColumn;			/* column to draw at */
	unsigned	nEndColumn;			/* end of the columns drawn before; cleared up to here */
}
s_Power;

static TGlyph s_Glyph;					/* the character being drawn */

static int is_power_text (u32 nThrottled, unsigned nText)
{
	if (nText >= 2 * HEALTH_POWER_MARKS)
	{
		return nThrottled == 0;
	}

	if (nText < HEALTH_POWER_MARKS)
	{
		return (nThrottled >> nText & 1) != 0;
	}

	nText -= HEALTH_POWER_MARKS;

	return (nThrottled >> nText & 1) == 0 && (nThrottled >> (SINCE_BOOT_SHIFT + nText) & 1) != 0;
}

/* Start drawing the next character of the power state, or finish or skip one text. Returns 0 if there is nothing to
 * do */
static int next_power_char (void)
{
	if (s_Power.nText < POWER_TEXTS)
	{
		unsigned nLength = PowerTexts[s_Power.nText].nLength;
		if (   s_Power.nPos == nLength
		    || (   s_Power.nPos == 0
		        && (   !is_power_text (s_Power.nThrottled, s_Power.nText)
		            || s_Power.nColumn + nLength > fb_columns ())))
		{
			s_Power.nText++;
			s_Power.nPos = 0;

			return 1;
		}

		u32 nColor = COLOR_GRAY;
		if (s_Power.nPos >= SEPARATOR_LENGTH && s_Power.nText < 2 * HEALTH_POWER_MARKS)
		{
			nColor = s_Power.nText < HEALTH_POWER_MARKS ? COLOR_RED : COLOR_YELLOW;
		}

		fb_begin_glyph (&s_Glyph, s_Power.nColumn++, s_nRow, PowerTexts[s_Power.nText].pText[s_Power.nPos++], nColor);

		return 1;
	}

	if (s_Power.nColumn < s_Power.nEndColumn)
	{
		fb_begin_glyph (&s_Glyph, s_Power.nColumn++, s_nRow, ' ', COLOR_GRAY);

		return 1;
	}

	return 0;
}

/* Start drawing the next character of the temperature that has changed. Returns 0 if there is none */
static int next_temperature_char (void)
{
	for (unsigned i = 0; i < TEMPERATURE_LENGTH; i++)
	{
		if (s_Temperature.Text[i] != s_Temperature.Drawn[i])
		{
			s_Temperature.Drawn[i] = s_Temperature.Text[i];
			fb_begin_glyph (&s_Glyph, s_Temperature.nColumn + i, s_nRow, s_Temperature.Text[i], COLOR_GRAY);

			return 1;
		}
	}

	return 0;
}

/* One step of drawing what has changed: draw one pixel row of the current character, or decide the next character to
 * draw (doing both at once would be the longest single step during a transfer). Returns 0 if there is nothing to do */
static int draw_changes (void)
{
	if (s_Glyph.bActive)
	{
		fb_draw_glyph (&s_Glyph);

		return 1;
	}

	if (s_Temperature.bShown && next_temperature_char ())
	{
		return 1;
	}

	return s_Power.bShown && next_power_char ();
}

/* Write the temperature (1/1000 degree) in the form "45.0". The number of digits does not change (it is cut off
 * below 0.1 degree, and goes up to 99.9 degrees) */
static void set_temperature (u32 nMilliDegrees)
{
	unsigned nTenths = nMilliDegrees / 100;
	if (nTenths > 999)
	{
		nTenths = 999;
	}

	s_Temperature.Text[0] = nTenths >= 100 ? '0' + nTenths / 100 : ' ';
	s_Temperature.Text[1] = '0' + nTenths / 10 % 10;
	s_Temperature.Text[2] = '.';
	s_Temperature.Text[3] = '0' + nTenths % 10;
}

static void set_power (u32 nThrottled)
{
	s_Power.nThrottled = nThrottled & THROTTLED_MASK;
	s_Power.nText = 0;
	s_Power.nPos = 0;
	s_Power.nEndColumn = s_Power.nColumn;
	s_Power.nColumn = s_Power.nFirstColumn;
}

static void request_values (void)
{
	/* The previous answer is still there, so write it each time */
	s_Request[0] = sizeof s_Request;
	s_Request[1] = MBOX_REQUEST;
	s_Request[REQUEST_TEMPERATURE] = TAG_GET_TEMPERATURE;
	s_Request[REQUEST_TEMPERATURE + 1] = 2 * 4;		/* size of the value buffer */
	s_Request[REQUEST_TEMPERATURE + 2] = 1 * 4;		/* size of the request */
	s_Request[REQUEST_TEMPERATURE + 3] = 0;			/* number of the temperature */
	s_Request[REQUEST_TEMPERATURE + 4] = 0;
	s_Request[REQUEST_THROTTLED] = TAG_GET_THROTTLED;
	s_Request[REQUEST_THROTTLED + 1] = 2 * 4;
	s_Request[REQUEST_THROTTLED + 2] = 1 * 4;
	s_Request[REQUEST_THROTTLED + 3] = 0;
	s_Request[REQUEST_THROTTLED + 4] = 0;
	s_Request[REQUEST_WORDS - 1] = MBOX_TAG_END;

	if (mbox_begin (s_Request) == 0)
	{
		s_bRequested = 1;
		s_nLastMicros = timer_micros ();
	}
}

/* Turn the answer received into the values to draw */
static void take_values (void)
{
	if (s_Request[1] != MBOX_RESPONSE_OK)
	{
		return;
	}

	if (s_Request[REQUEST_TEMPERATURE + 2] & MBOX_TAG_RESPONSE)
	{
		set_temperature (s_Request[REQUEST_TEMPERATURE + 4]);
	}

	if (   (s_Request[REQUEST_THROTTLED + 2] & MBOX_TAG_RESPONSE)
	    && (s_Request[REQUEST_THROTTLED + 3] & THROTTLED_MASK) != s_Power.nThrottled)
	{
		set_power (s_Request[REQUEST_THROTTLED + 3]);
	}
}

const char *health_power_mark (u32 nThrottled, unsigned nMark)
{
	for (unsigned nText = nMark; nText < 2 * HEALTH_POWER_MARKS; nText += HEALTH_POWER_MARKS)
	{
		if (is_power_text (nThrottled, nText))
		{
			return PowerTexts[nText].pText + SEPARATOR_LENGTH;
		}
	}

	return 0;
}

void health_init (unsigned nRow, const char *pClock, int bThrottledKnown, u32 nThrottled)
{
	s_nRow = nRow;
	fb_clear_row (nRow, COLOR_BLACK);
	unsigned nColumn = fb_draw_text (0, nRow, pClock, fb_columns (), COLOR_GRAY, COLOR_BLACK);

	static const char Before[] = ", SoC ";
	static const char After[] = " C";
	u32 Values[2] = {0, 0};					/* number of the temperature, temperature (1/1000 degree) */
	if (   nColumn + sizeof Before - 1 + TEMPERATURE_LENGTH + sizeof After - 1 <= fb_columns ()
	    && mbox_query_tag (TAG_GET_TEMPERATURE, Values, 1, 2) == 0)
	{
		s_Temperature.bShown = 1;
		s_Temperature.nColumn = fb_draw_text (nColumn, nRow, Before, sizeof Before - 1, COLOR_GRAY, COLOR_BLACK);
		set_temperature (Values[1]);
		nColumn = fb_draw_text (s_Temperature.nColumn + TEMPERATURE_LENGTH, nRow, After, sizeof After - 1,
		                        COLOR_GRAY, COLOR_BLACK);
	}

	s_Power.bShown = bThrottledKnown;
	s_Power.nFirstColumn = nColumn;
	s_Power.nColumn = nColumn;
	set_power (nThrottled);

	while (draw_changes ())
	{
		/* continue */
	}

	s_nLastMicros = timer_micros ();
	s_bActive = s_Temperature.bShown || s_Power.bShown;
}

int health_draw_step (void)
{
	if (!s_bActive)
	{
		return 0;
	}

	if (draw_changes ())
	{
		return 1;
	}

	if (s_bRequested)
	{
		if (mbox_poll ())
		{
			s_bRequested = 0;
			take_values ();

			return 1;
		}
	}
	else if (timer_micros () - s_nLastMicros >= READ_INTERVAL_US)
	{
		request_values ();
	}

	return 0;
}

void health_stop (void)
{
	s_bActive = 0;
	if (s_bRequested)
	{
		s_bRequested = 0;
		mbox_finish ();
	}

	while (draw_changes ())
	{
		/* continue */
	}
}
