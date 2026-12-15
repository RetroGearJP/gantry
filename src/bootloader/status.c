/*
 * status.c - Draws the status line and the progress bar little by little. See status.h
 *
 * The data cache is not used, so every access to a variable goes to memory. For this reason, loops over the whole
 * status line are avoided. New text is copied to what to draw COPY_COLUMNS columns at a time, and only the columns that
 * may differ ([nScan, nDirtyEnd)) are compared, up to SCAN_COLUMNS columns at a time.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "status.h"
#include "fb.h"

#define BAR_STEP_PIXELS		4			/* number of pixels drawn in one step; must be even */
#define SCAN_COLUMNS		8			/* number of columns compared in one step */
#define COPY_COLUMNS		16			/* number of columns copied in one step */
#define PERCENT_COLUMNS		4			/* number of columns of the percentage at the start of the bar row ("100%") */
#define BAR_FIRST_COLUMN	(PERCENT_COLUMNS + 1)	/* the bar is drawn after the percentage and 1 column of space */

#define INVALID_CHAR		'\x01'		/* marks a drawn column that must be drawn again */

/* The status line */
static struct
{
	unsigned	nRow;
	char		Target[FB_MAX_COLUMNS];	/* what to draw (filled with spaces up to fb_columns ()) */
	char		Drawn[FB_MAX_COLUMNS];	/* what is drawn */
	u32			nColor;
	unsigned	nScan;			/* the columns in [nScan, nDirtyEnd) may still differ */
	unsigned	nDirtyEnd;
	unsigned	nTargetLength;	/* number of columns of what to draw, without the spaces that fill it up (while
								 * copying, the number of columns that may hold something other than spaces) */
	unsigned	nDrawnLength;	/* number of columns where something other than spaces may be shown */
}
s_Status;

/* The new text that is being copied to Target of the status line (pHead followed by pTail; both are kept unchanged
 * until they have been copied) */
static struct
{
	int			bActive;
	const char	*pHead;
	const char	*pTail;
	unsigned	nColumn;		/* next column to copy */
	unsigned	nPadEnd;		/* after the text, fill with spaces up to this column (clears the previous content) */
	unsigned	nLength;		/* number of columns of the copied text (known when the text has ended) */
	int			bTextEnded;
}
s_Copy;

/* The progress bar (its width is in pixels, and always even), and the percentage to its left */
static struct
{
	unsigned	nRow;
	unsigned	nLeft;			/* x of the left edge of the bar */
	unsigned	nFullWidth;		/* full width */
	unsigned	nTargetWidth;
	unsigned	nDrawnWidth;
	char		PercentTarget[PERCENT_COLUMNS];		/* percentage to draw (aligned to the right; spaces if not shown) */
	char		PercentDrawn[PERCENT_COLUMNS];
	u32			nPercentColor;	/* white; the same color as the bar after status_paint_bar () */
}
s_Bar;

static TGlyph s_Glyph;			/* the character being drawn (on the status line, or of the percentage on the bar
								 * row) */

/* Paint nWidth pixels of the bar in nColor, starting nFrom pixels from its left edge */
static void fill_bar (unsigned nFrom, unsigned nWidth, u32 nColor)
{
	unsigned nCellHeight = fb_cell_height ();
	fb_fill_rect (s_Bar.nLeft + nFrom, s_Bar.nRow * nCellHeight + nCellHeight / 4, nWidth, nCellHeight / 2, nColor);
}

/* The color has changed, so make what is drawn (nColumns columns of pDrawn) be drawn again. A space looks the same
 * in any color */
static void invalidate (char *pDrawn, unsigned nColumns)
{
	for (unsigned i = 0; i < nColumns; i++)
	{
		if (pDrawn[i] != ' ')
		{
			pDrawn[i] = INVALID_CHAR;
		}
	}
}

void status_init (unsigned nRow, unsigned nBarRow)
{
	for (unsigned i = 0; i < fb_columns (); i++)
	{
		s_Status.Target[i] = ' ';
		s_Status.Drawn[i] = ' ';
	}
	s_Status.nRow = nRow;
	s_Status.nColor = COLOR_WHITE;

	s_Bar.nRow = nBarRow;
	s_Bar.nLeft = BAR_FIRST_COLUMN * fb_cell_width ();
	s_Bar.nFullWidth = ((fb_columns () - BAR_FIRST_COLUMN) * fb_cell_width ()) & ~1U;
	for (unsigned i = 0; i < PERCENT_COLUMNS; i++)
	{
		s_Bar.PercentTarget[i] = ' ';
		s_Bar.PercentDrawn[i] = ' ';
	}
	s_Bar.nPercentColor = COLOR_WHITE;
}

void status_set_texts (const char *pHead, const char *pTail, u32 nColor)
{
	/* If the previous text is still being copied, also clear the columns copied so far */
	unsigned nPadEnd = s_Status.nTargetLength;
	if (s_Copy.bActive && nPadEnd < s_Copy.nPadEnd)
	{
		nPadEnd = s_Copy.nPadEnd;
	}

	s_Copy.bActive = 1;
	s_Copy.pHead = pHead;
	s_Copy.pTail = pTail;
	s_Copy.nColumn = 0;
	s_Copy.nPadEnd = nPadEnd;
	s_Copy.nLength = 0;
	s_Copy.bTextEnded = 0;

	if (nColor != s_Status.nColor)
	{
		s_Status.nColor = nColor;
		invalidate (s_Status.Drawn, s_Status.nDrawnLength);

		if (s_Status.nDirtyEnd < s_Status.nDrawnLength)
		{
			s_Status.nDirtyEnd = s_Status.nDrawnLength;
		}
	}
}

void status_set_text (const char *pText, u32 nColor)
{
	status_set_texts (pText, "", nColor);
}

void status_set_bar (unsigned nWidth, int nPercent)
{
	s_Bar.nTargetWidth = nWidth & ~1U;

	/* A percentage repainted by status_paint_bar () is drawn again in white */
	if (s_Bar.nPercentColor != COLOR_WHITE)
	{
		s_Bar.nPercentColor = COLOR_WHITE;
		invalidate (s_Bar.PercentDrawn, PERCENT_COLUMNS);
	}

	/* Write from the right, and fill the rest with spaces */
	unsigned nColumn = PERCENT_COLUMNS;
	if (nPercent >= 0)
	{
		unsigned nValue = nPercent < 100 ? (unsigned) nPercent : 100;
		s_Bar.PercentTarget[--nColumn] = '%';
		do
		{
			s_Bar.PercentTarget[--nColumn] = '0' + nValue % 10;
			nValue /= 10;
		}
		while (nValue != 0);
	}
	while (nColumn > 0)
	{
		s_Bar.PercentTarget[--nColumn] = ' ';
	}
}

unsigned status_bar_full_width (void)
{
	return s_Bar.nFullWidth;
}

int status_is_drawing (void)
{
	return s_Glyph.bActive || s_Copy.bActive;
}

/* Copy up to COPY_COLUMNS columns of the new text to what to draw (after the end of the text, fill with spaces up to
 * the columns of the previous content). When it has been copied, the columns that may differ are compared again */
static void copy_text (void)
{
	unsigned nColumns = fb_columns ();
	unsigned nColumn = s_Copy.nColumn;
	unsigned nEnd = nColumn + COPY_COLUMNS;

	const char *pHead = s_Copy.pHead;
	const char *pTail = s_Copy.pTail;
	int bTextEnded = s_Copy.bTextEnded;
	for (; nColumn < nEnd && nColumn < nColumns; nColumn++)
	{
		char c = ' ';
		if (!bTextEnded)
		{
			if (*pHead != '\0')
			{
				c = *pHead++;
			}
			else if (*pTail != '\0')
			{
				c = *pTail++;
			}
			else
			{
				bTextEnded = 1;
				s_Copy.nLength = nColumn;
			}
		}

		if (bTextEnded && nColumn >= s_Copy.nPadEnd)
		{
			break;
		}

		s_Status.Target[nColumn] = c;
	}
	s_Copy.pHead = pHead;
	s_Copy.pTail = pTail;
	s_Copy.bTextEnded = bTextEnded;
	s_Copy.nColumn = nColumn;

	if (nColumn > s_Status.nTargetLength)
	{
		s_Status.nTargetLength = nColumn;
	}

	/* The end of the screen columns, or the spaces after the text are complete */
	if (nColumn >= nColumns || (bTextEnded && nColumn >= s_Copy.nPadEnd))
	{
		if (!bTextEnded)
		{
			s_Copy.nLength = nColumn;
		}

		if (s_Status.nDirtyEnd < s_Status.nTargetLength)
		{
			s_Status.nDirtyEnd = s_Status.nTargetLength;
		}
		s_Status.nTargetLength = s_Copy.nLength;
		s_Status.nScan = 0;
		s_Copy.bActive = 0;
	}
}

/* Draw the next pixel row of the character being drawn */
static void draw_glyph (void)
{
	fb_draw_glyph (&s_Glyph);
	if (s_Glyph.bActive)
	{
		return;
	}

	/* If the color changed while it was drawn, set it to INVALID_CHAR so that it is drawn again */
	if (s_Glyph.nRow == s_Bar.nRow)
	{
		s_Bar.PercentDrawn[s_Glyph.nColumn] = s_Glyph.nColor == s_Bar.nPercentColor ? s_Glyph.c : INVALID_CHAR;

		return;
	}

	s_Status.Drawn[s_Glyph.nColumn] = s_Glyph.nColor == s_Status.nColor ? s_Glyph.c : INVALID_CHAR;

	if (s_Glyph.c != ' ' && s_Status.nDrawnLength <= s_Glyph.nColumn)
	{
		s_Status.nDrawnLength = s_Glyph.nColumn + 1;
	}
}

/* Compare up to SCAN_COLUMNS of the columns that may differ, and start drawing a column that does. Returns 0 if
 * there are no columns to compare */
static int scan_text (void)
{
	if (s_Status.nScan >= s_Status.nDirtyEnd)
	{
		return 0;
	}

	unsigned nScan = s_Status.nScan;
	unsigned nEnd = s_Status.nDirtyEnd;
	if (nEnd > nScan + SCAN_COLUMNS)
	{
		nEnd = nScan + SCAN_COLUMNS;
	}

	for (; nScan < nEnd; nScan++)
	{
		char c = s_Status.Target[nScan];
		if (c != s_Status.Drawn[nScan])
		{
			fb_begin_glyph (&s_Glyph, nScan, s_Status.nRow, c, s_Status.nColor);

			nScan++;
			break;
		}
	}

	s_Status.nScan = nScan;
	if (nScan >= s_Status.nDirtyEnd && !s_Glyph.bActive)
	{
		s_Status.nScan = 0;
		s_Status.nDirtyEnd = 0;			/* all columns have been drawn */

		/* What is drawn is the same as what to draw, with only spaces from nTargetLength on. Without setting this
		 * back, status_set_text () would be slow when it changes the color, because of a long line shown earlier */
		s_Status.nDrawnLength = s_Status.nTargetLength;
	}

	return 1;
}

/* Start drawing a column of the percentage that differs. Returns 0 if there is none */
static int scan_percent (void)
{
	for (unsigned i = 0; i < PERCENT_COLUMNS; i++)
	{
		char c = s_Bar.PercentTarget[i];
		if (c != s_Bar.PercentDrawn[i])
		{
			fb_begin_glyph (&s_Glyph, i, s_Bar.nRow, c, s_Bar.nPercentColor);

			return 1;
		}
	}

	return 0;
}

/* Bring the bar BAR_STEP_PIXELS pixels closer to the width to draw. Returns 0 if there is nothing to do */
static int draw_bar (void)
{
	if (s_Bar.nDrawnWidth == s_Bar.nTargetWidth)
	{
		return 0;
	}

	int bGrow = s_Bar.nDrawnWidth < s_Bar.nTargetWidth;
	unsigned nStep = bGrow ? s_Bar.nTargetWidth - s_Bar.nDrawnWidth : s_Bar.nDrawnWidth - s_Bar.nTargetWidth;
	if (nStep > BAR_STEP_PIXELS)
	{
		nStep = BAR_STEP_PIXELS;
	}

	if (bGrow)
	{
		fill_bar (s_Bar.nDrawnWidth, nStep, COLOR_GREEN);
		s_Bar.nDrawnWidth += nStep;
	}
	else
	{
		s_Bar.nDrawnWidth -= nStep;
		fill_bar (s_Bar.nDrawnWidth, nStep, COLOR_BLACK);
	}

	return 1;
}

int status_draw_step (void)
{
	if (s_Glyph.bActive)
	{
		draw_glyph ();

		return 1;
	}

	if (s_Copy.bActive)
	{
		copy_text ();

		return 1;
	}

	return scan_text () || scan_percent () || draw_bar ();
}

void status_paint_bar (u32 nColor)
{
	/* The percentage gets the same color (drawing has finished, so what is drawn is the same as what to draw) */
	s_Bar.nPercentColor = nColor;
	fb_draw_text (0, s_Bar.nRow, s_Bar.PercentDrawn, PERCENT_COLUMNS, nColor, COLOR_BLACK);

	fill_bar (0, s_Bar.nDrawnWidth, nColor);
}
