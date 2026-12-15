/*
 * line.c - Builds one line of text for the screen and the log. See line.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "line.h"

void line_init (TLine *pLine, const char *pText)
{
	pLine->nLength = 0;
	line_str (pLine, pText);
}

void line_cut (TLine *pLine, unsigned nLength)
{
	if (nLength < pLine->nLength)
	{
		pLine->Text[nLength] = '\0';
		pLine->nLength = nLength;
	}
}

void line_char (TLine *pLine, char c)
{
	if (pLine->nLength < FB_MAX_COLUMNS)
	{
		pLine->Text[pLine->nLength++] = c;
		pLine->Text[pLine->nLength] = '\0';
	}
}

void line_str (TLine *pLine, const char *pString)
{
	/* Keep the length in a variable. Text is char, so otherwise nLength would be read and written again for every
	 * character, which is slow because the data cache is not used */
	unsigned nLength = pLine->nLength;
	for (; *pString != '\0' && nLength < FB_MAX_COLUMNS; nLength++)
	{
		pLine->Text[nLength] = *pString++;
	}
	pLine->Text[nLength] = '\0';
	pLine->nLength = nLength;
}

/* Make a number of nDigits digits, written directly after Text, part of the line (what goes beyond FB_MAX_COLUMNS is
 * discarded) */
static void add_digits (TLine *pLine, unsigned nDigits)
{
	unsigned nLength = pLine->nLength + nDigits;
	if (nLength > FB_MAX_COLUMNS)
	{
		nLength = FB_MAX_COLUMNS;
	}

	pLine->Text[nLength] = '\0';
	pLine->nLength = nLength;
}

void line_dec (TLine *pLine, unsigned nValue)
{
	add_digits (pLine, format_dec (&pLine->Text[pLine->nLength], nValue));
}

/* "0x" and hex. With fewer than nMinDigits digits, it is filled with leading zeros */
static void add_hex (TLine *pLine, uptr ulValue, unsigned nMinDigits)
{
	line_str (pLine, "0x");
	add_digits (pLine, format_hex (&pLine->Text[pLine->nLength], ulValue, nMinDigits));
}

void line_hex (TLine *pLine, uptr ulValue)
{
	add_hex (pLine, ulValue, 1);
}

void line_crc (TLine *pLine, u32 nCRC)
{
	add_hex (pLine, nCRC, FORMAT_CRC_DIGITS);
}

void line_seconds (TLine *pLine, unsigned long long ullMicros, unsigned nDecimals)
{
	line_dec (pLine, (unsigned) (ullMicros / 1000000));
	line_char (pLine, '.');

	unsigned nFraction = (unsigned) (ullMicros % 1000000);
	unsigned nDivisor = 1000000;
	for (unsigned i = 0; i < nDecimals; i++)
	{
		nDivisor /= 10;
		line_char (pLine, '0' + nFraction / nDivisor % 10);
	}
}

void line_path (TLine *pLine, const char *pPath, int bFolder)
{
	char cLast = '\0';
	if (*pPath != '\0' && *pPath != '/' && *pPath != '\\')
	{
		line_char (pLine, '/');
	}
	for (const char *p = pPath; *p != '\0'; p++)
	{
		cLast = *p == '\\' ? '/' : *p;
		line_char (pLine, cLast);
	}
	if (bFolder && cLast != '/')
	{
		line_char (pLine, '/');
	}
}
