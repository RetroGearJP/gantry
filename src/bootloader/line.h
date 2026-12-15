/*
 * line.h - Builds one line of text for the screen and the log
 *
 * Start a line with line_init (), and append to it with the other functions. What goes beyond FB_MAX_COLUMNS characters
 * is discarded.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef LINE_H
#define LINE_H

#include "io.h"
#include "fb.h"
#include "format.h"

typedef struct
{
	char		Text[FB_MAX_COLUMNS + FORMAT_MAX_DIGITS + 1];	/* ends with '\0'; it has extra room for one number,
																 * so that a number can be written without checking
																 * its digits */
	unsigned	nLength;			/* up to FB_MAX_COLUMNS */
}
TLine;

/* Start with pText */
void line_init (TLine *pLine, const char *pText);

/* Shorten it to the length nLength */
void line_cut (TLine *pLine, unsigned nLength);

void line_char (TLine *pLine, char c);
void line_str (TLine *pLine, const char *pString);

/* Decimal */
void line_dec (TLine *pLine, unsigned nValue);

/* "0x" and hex (addresses, types and so on; without leading zeros) */
void line_hex (TLine *pLine, uptr ulValue);

/* "0x" and the 8 digits of a CRC-32 (the same form as in the output of gantry) */
void line_crc (TLine *pLine, u32 nCRC);

/* Write microseconds as seconds with nDecimals (1 to 6) decimal places (cut off) */
void line_seconds (TLine *pLine, unsigned long long ullMicros, unsigned nDecimals);

/* A path on the SD card. '\' is written as '/', and if it does not start with '/' or '\', a '/' is added in front to
 * show that it starts from the root folder (this tells it apart from the name of a kernel; nothing is added if it is
 * empty). If bFolder, a '/' is added unless it ends with one (the same form as --sdls of gantry) */
void line_path (TLine *pLine, const char *pPath, int bFolder);

#endif
