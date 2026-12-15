/*
 * header.c - The header of the screen. See header.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "header.h"
#include "fb.h"
#include "wrap.h"
#include "lamp.h"
#include "health.h"
#include "mbox.h"
#include "uart.h"
#include "screen.h"
#include "version.h"

#define ROW_TITLE				0
#define INDENT					2				/* columns by which wrapped lines are indented */

#define REVISION_NEW_STYLE		(1 << 23)		/* form with separate fields for model, SoC, RAM and manufacturer */
#define FIRMWARE_TIME_MIN		0x40000000		/* anything before this (2004) is not taken as a time */

/* Models in the new form of the revision (bits 4 to 11). "" is a number without a name */
static const char *const BoardTypes[] =
{
	"Model A", "Model B", "Model A+", "Model B+", "2 Model B", "", "Compute Module 1", "",
	"3 Model B", "Zero", "Compute Module 3", "", "Zero W", "3 Model B+", "3 Model A+", "",
	"Compute Module 3+", "4 Model B", "Zero 2 W", "400", "Compute Module 4", "Compute Module 4S", "", "5",
	"Compute Module 5", "500", "Compute Module 5 Lite"
};

/* SoC (bits 12 to 15) */
static const char *const Processors[] =
{
	"BCM2835", "BCM2836", "BCM2837", "BCM2711", "BCM2712"
};

/* Values read by header_read_board () */
static TLine s_Board;					/* board line */
static unsigned s_nBoardShortLength;	/* length of s_Board without the date of the firmware */
static u32 s_nThrottled;				/* value of TAG_GET_THROTTLED */
static int s_bThrottledKnown;			/* s_nThrottled could be read */

static unsigned s_nBaudColumn;			/* column where the current speed is drawn, and the number of columns kept
										 * free for it (0: not shown) */
static unsigned s_nBaudWidth;

static void add_two_digits (TLine *pLine, unsigned nValue)
{
	line_char (pLine, '0' + nValue / 10 % 10);
	line_char (pLine, '0' + nValue % 10);
}

/* Append a UNIX time (UTC) as year-month-day */
static void add_date (TLine *pLine, u32 nTime)
{
	/* Turn it into days since 0000-03-01, and then into the calendar with periods of 400 years that start in March
	 * (146097 days) */
	unsigned nDays = nTime / 86400 + 719468;
	unsigned nEra = nDays / 146097;
	unsigned nDayOfEra = nDays - nEra * 146097;
	unsigned nYearOfEra = (nDayOfEra - nDayOfEra / 1460 + nDayOfEra / 36524 - nDayOfEra / 146096) / 365;
	unsigned nDayOfYear = nDayOfEra - (365 * nYearOfEra + nYearOfEra / 4 - nYearOfEra / 100);
	unsigned nMonth = (5 * nDayOfYear + 2) / 153;		/* March is 0 */
	unsigned nDay = nDayOfYear - (153 * nMonth + 2) / 5 + 1;
	nMonth = nMonth < 10 ? nMonth + 3 : nMonth - 9;
	unsigned nYear = nEra * 400 + nYearOfEra + (nMonth <= 2 ? 1 : 0);

	line_dec (pLine, nYear);
	line_char (pLine, '-');
	add_two_digits (pLine, nMonth);
	line_char (pLine, '-');
	add_two_digits (pLine, nDay);
}

/* Append a size (in bytes) in MB */
static void add_megabytes (TLine *pLine, u32 nBytes)
{
	line_dec (pLine, nBytes >> 20);
	line_str (pLine, " MB");
}

/* Append the model, SoC and RAM from the new form of the revision */
static void add_new_model (TLine *pLine, u32 nRevision)
{
	unsigned nType = (nRevision >> 4) & 0xFF;
	if (nType < sizeof BoardTypes / sizeof BoardTypes[0] && BoardTypes[nType][0] != '\0')
	{
		line_str (pLine, BoardTypes[nType]);
	}
	else
	{
		line_str (pLine, "type ");
		line_hex (pLine, nType);
	}
	line_str (pLine, " rev 1.");
	line_dec (pLine, nRevision & 0xF);
	line_str (pLine, " (");
	line_hex (pLine, nRevision);
	line_char (pLine, ')');

	unsigned nProcessor = (nRevision >> 12) & 0xF;
	if (nProcessor < sizeof Processors / sizeof Processors[0])
	{
		line_str (pLine, ", ");
		line_str (pLine, Processors[nProcessor]);
	}

	unsigned nMemory = (nRevision >> 20) & 0x7;		/* 256 MB << nMemory */
	line_str (pLine, ", ");
	if (nMemory < 2)
	{
		line_dec (pLine, 256 << nMemory);
		line_str (pLine, " MB RAM");
	}
	else
	{
		line_dec (pLine, 1 << (nMemory - 2));
		line_str (pLine, " GB RAM");
	}
}

/* Append the model, SoC and RAM. Returns 1 if the RAM could be written */
static int add_model (TLine *pLine)
{
	u32 nRevision;
	if (mbox_get_tag (TAG_GET_BOARD_REVISION, &nRevision, 1) != 0)
	{
		line_str (pLine, "(revision unknown)");
		return 0;
	}

	if (nRevision & REVISION_NEW_STYLE)
	{
		add_new_model (pLine, nRevision);
		return 1;
	}

	/* Old form (RPi 1). The RAM is the sum of the ARM and GPU memory */
	line_str (pLine, "1 (");
	line_hex (pLine, nRevision);
	line_str (pLine, "), BCM2835");

	u32 ArmMemory[2];
	u32 VCMemory[2];
	if (   mbox_get_tag (TAG_GET_ARM_MEMORY, ArmMemory, 2) != 0
	    || mbox_get_tag (TAG_GET_VC_MEMORY, VCMemory, 2) != 0)
	{
		return 0;
	}
	line_str (pLine, ", ");
	add_megabytes (pLine, ArmMemory[1] + VCMemory[1]);
	line_str (pLine, " RAM");

	return 1;
}

void header_read_board (void)
{
	line_init (&s_Board, "Raspberry Pi ");
	int bRAM = add_model (&s_Board);

	/* The GPU memory is part of the RAM, so it is written in parentheses after the RAM */
	u32 VCMemory[2];
	if (mbox_get_tag (TAG_GET_VC_MEMORY, VCMemory, 2) == 0)
	{
		line_str (&s_Board, bRAM ? " (" : ", ");
		add_megabytes (&s_Board, VCMemory[1]);
		line_str (&s_Board, bRAM ? " for GPU)" : " for GPU");
	}

	s_nBoardShortLength = s_Board.nLength;
	u32 nFirmware;
	if (mbox_get_tag (TAG_GET_FIRMWARE_REVISION, &nFirmware, 1) == 0)
	{
		line_str (&s_Board, ", firmware ");
		if (nFirmware >= FIRMWARE_TIME_MIN)
		{
			add_date (&s_Board, nFirmware);
		}
		else
		{
			line_hex (&s_Board, nFirmware);
		}
	}

	s_bThrottledKnown = mbox_query_tag (TAG_GET_THROTTLED, &s_nThrottled, 1, 1) == 0;
}

const char *header_board (void)
{
	return s_Board.Text;
}

int header_power_warning (TLine *pLine)
{
	line_init (pLine, "");
	if (!s_bThrottledKnown)
	{
		return 0;
	}

	const char *pBefore = "Warning: the Pi reports ";
	for (unsigned i = 0; i < HEALTH_POWER_MARKS; i++)
	{
		const char *pMark = health_power_mark (s_nThrottled, i);
		if (pMark)
		{
			line_str (pLine, pBefore);
			line_str (pLine, pMark);
			pBefore = ", ";
		}
	}

	return pLine->nLength != 0;
}

/* Start of the health line: the measured ARM clock and its maximum setting. They are rounded to MHz (the measured
 * value can vary slightly, such as 599999000 Hz, so it is not cut off) */
static void init_clock (TLine *pLine)
{
	line_init (pLine, "ARM ");
	line_dec (pLine, (mbox_get_clock_rate (CLOCK_ID_ARM) + 500000) / 1000000);
	line_str (pLine, " MHz");

	unsigned nMax = mbox_get_max_clock_rate (CLOCK_ID_ARM);
	if (nMax != 0)
	{
		line_str (pLine, " (max ");
		line_dec (pLine, (nMax + 500000) / 1000000);
		line_char (pLine, ')');
	}
}

/* The settings line */
static void init_settings (TLine *pLine, unsigned nLoaderDelayMillis, unsigned nBootBaud)
{
	/* The UART clock is a measured value, so it varies from one start to the next, such as 47999000 Hz and 48000000
	 * Hz. It is rounded to 0.1 MHz so that the display does not vary */
	unsigned nClockTenths = (uart_get_clock_rate () + 50000) / 100000;

	line_init (pLine, "UART clock ");
	line_dec (pLine, nClockTenths / 10);
	line_char (pLine, '.');
	line_char (pLine, '0' + nClockTenths % 10);
	line_str (pLine, " MHz, boot ");			/* the start speed; --bootbaud of gantry must match it */
	line_dec (pLine, nBootBaud);
	line_str (pLine, " baud, screen ");
	line_dec (pLine, fb_width ());
	line_char (pLine, 'x');
	line_dec (pLine, fb_height ());
	line_str (pLine, ", loaderdelay ");
	line_dec (pLine, nLoaderDelayMillis);
	line_str (pLine, " ms");
}

/* The speed on the title line */
static void init_baud (TLine *pLine, unsigned nBaud)
{
	line_init (pLine, "");
	line_dec (pLine, nBaud);
	line_str (pLine, " baud");
}

/* Draw the wrapped line from row nRow, and return the next row */
static unsigned draw_rows (const TWrap *pWrap, unsigned nRow, u32 nColor, u32 nBackground)
{
	for (unsigned i = 0; i < pWrap->nRows; i++)
	{
		fb_clear_row (nRow + i, nBackground);
	}

	wrap_draw (pWrap, nRow, 0, ~0U, nColor, nBackground);

	return nRow + pWrap->nRows;
}

unsigned header_init (unsigned nLoaderDelayMillis, unsigned nBootBaud, unsigned nRowsAfter)
{
	/* The space at the start of the title line is a margin that keeps the text away from the left edge of the blue
	 * band */
	TLine Title;
	line_init (&Title, " Gantry bootloader " LOADER_VERSION);

	/* The second part of the title. If it does not fit row 0, it goes to the next row (the space at its start then
	 * gives the same left margin as on the title line) */
	TLine TitleImage;
	line_init (&TitleImage, " (" LOADER_IMAGE ", " VARIANT_VALUE (AARCH) "-bit)");

	/* Do not wrap the line just for the date of the firmware, with 80 columns (640x480) for example */
	TLine Board = s_Board;
	if (Board.nLength > fb_columns ())
	{
		line_cut (&Board, s_nBoardShortLength);
	}

	TLine Settings;
	init_settings (&Settings, nLoaderDelayMillis, nBootBaud);

	/* For the speed at the right edge of the title line, keep free the columns of the longest possible speed (the
	 * maximum while the screen is on, or the start speed), 1 column between it and the title, and 1 column of right
	 * margin (so that the layout does not change when the speed does). The lamps for receiving and sending are to
	 * the left of the speed, 2 columns away. If this takes more than half of the screen, neither is shown */
	TLine Baud;
	init_baud (&Baud, SCREEN_MAX_BAUD > nBootBaud ? SCREEN_MAX_BAUD : nBootBaud);
	unsigned nBaudReserve = LAMP_COLUMNS + 2 + Baud.nLength + 2;
	if (nBaudReserve > fb_columns () / 2)
	{
		nBaudReserve = 0;
	}

	/* If the title does not fit row 0 without the columns for the speed, split it into a row with the name and the
	 * version and a row with (img name, bitness) */
	int bTitleSplit = Title.nLength + TitleImage.nLength > fb_columns () - nBaudReserve;
	if (!bTitleSplit)
	{
		line_str (&Title, TitleImage.Text);
	}

	TWrap TitleWrap, TitleImageWrap, BoardWrap, SettingsWrap;
	wrap_layout (&TitleWrap, &Title, INDENT, nBaudReserve);
	wrap_layout (&TitleImageWrap, &TitleImage, INDENT, 0);
	wrap_layout (&BoardWrap, &Board, INDENT, 0);
	wrap_layout (&SettingsWrap, &Settings, INDENT, 0);

	/* The health line always has 1 row */
	unsigned nRows =   TitleWrap.nRows + (bTitleSplit ? TitleImageWrap.nRows : 0)
	                 + BoardWrap.nRows + 1 + SettingsWrap.nRows;
	if (fb_rows () < nRows + nRowsAfter)
	{
		return 0;
	}

	unsigned nRow = draw_rows (&TitleWrap, ROW_TITLE, COLOR_WHITE, COLOR_BLUE);
	if (bTitleSplit)
	{
		nRow = draw_rows (&TitleImageWrap, nRow, COLOR_WHITE, COLOR_BLUE);
	}
	if (nBaudReserve != 0)
	{
		s_nBaudWidth = Baud.nLength;
		s_nBaudColumn = fb_columns () - 1 - s_nBaudWidth;
		header_draw_baud (nBootBaud);
		lamp_init (s_nBaudColumn - 2 - LAMP_COLUMNS, ROW_TITLE, nBootBaud);
	}
	nRow = draw_rows (&BoardWrap, nRow, COLOR_GRAY, COLOR_BLACK);

	TLine Clock;							/* start of the health line; health.c draws the rest */
	init_clock (&Clock);
	health_init (nRow++, Clock.Text, s_bThrottledKnown, s_nThrottled);

	return draw_rows (&SettingsWrap, nRow, COLOR_GRAY, COLOR_BLACK);
}

void header_draw_baud (unsigned nBaud)
{
	if (s_nBaudWidth == 0)
	{
		return;
	}

	TLine Baud;
	init_baud (&Baud, nBaud);

	/* Align it to the right of the columns kept free, and clear the rest with the blue of the band */
	TLine Line;
	line_init (&Line, "");
	for (unsigned i = Baud.nLength; i < s_nBaudWidth; i++)
	{
		line_char (&Line, ' ');
	}
	line_str (&Line, Baud.Text);

	fb_draw_text (s_nBaudColumn, ROW_TITLE, Line.Text, Line.nLength, COLOR_WHITE, COLOR_BLUE);
}
