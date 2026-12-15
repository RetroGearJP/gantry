/*
 * wrap.h - Wraps and draws lines that do not fit the columns of the screen
 *
 * A line that does not fit is broken at the last space that fits (or cut at the end of the columns if there is none),
 * and the rest goes to the next row, indented. It is not broken at the space between a number and the unit after it
 * ("20 us", "1875 MB"), or between a comparison sign and the number after it ("<= 21").
 * What goes beyond WRAP_MAX_ROWS rows is not drawn.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef WRAP_H
#define WRAP_H

#include "io.h"
#include "line.h"

#define WRAP_MAX_ROWS	4

typedef struct
{
	const char	*pText;					/* the text of the wrapped line */
	unsigned	nRows;
	unsigned	nIndent;				/* columns by which the following rows are indented */
	unsigned	Start[WRAP_MAX_ROWS];	/* start and end in pText of the characters drawn in each row */
	unsigned	End[WRAP_MAX_ROWS];
}
TWrap;

/* Break pLine for the current columns of the screen. The following rows are indented by nIndent columns. The first
 * row is not broken before column nIndent, and leaves nReserve columns at the right edge unused. pLine must be kept
 * unchanged until it has been drawn */
void wrap_layout (TWrap *pWrap, const TLine *pLine, unsigned nIndent, unsigned nReserve);

/* Place the wrapped line on the rows from nRow on, and draw the characters nFrom to nTo of the line in the text
 * color nColor on the background color nBackground */
void wrap_draw (const TWrap *pWrap, unsigned nRow, unsigned nFrom, unsigned nTo, u32 nColor, u32 nBackground);

#endif
