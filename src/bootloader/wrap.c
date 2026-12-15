/*
 * wrap.c - Wraps and draws lines that do not fit the columns of the screen. See wrap.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "wrap.h"
#include "fb.h"

/*
 * Must the line not be broken at the space at nPos of pText? This is the case when the word before it is a number (only
 * digits and "."; a "(" in front is allowed) and the next character is a letter (a number and its unit), or when the
 * word before it is a comparison sign (only <, > and =) and the next character is a digit ("<= 21")
 */
static int joins (const char *pText, unsigned nPos)
{
	unsigned nDigits = 0;
	unsigned nSigns = 0;
	unsigned nOthers = 0;
	for (unsigned i = nPos; i > 0 && pText[i - 1] != ' '; i--)
	{
		char c = pText[i - 1];
		if (c >= '0' && c <= '9')
		{
			nDigits++;
		}
		else if (c == '<' || c == '>' || c == '=')
		{
			nSigns++;
		}
		else if (c == '(' && (i == 1 || pText[i - 2] == ' '))
		{
			/* a ( at the start of the word */
		}
		else if (c != '.')
		{
			nOthers++;
		}
	}

	char cNext = pText[nPos + 1];
	if (nDigits > 0 && nSigns == 0 && nOthers == 0)
	{
		return (cNext >= 'a' && cNext <= 'z') || (cNext >= 'A' && cNext <= 'Z');
	}

	if (nSigns > 0 && nDigits == 0 && nOthers == 0)
	{
		return cNext >= '0' && cNext <= '9';
	}

	return 0;
}

void wrap_layout (TWrap *pWrap, const TLine *pLine, unsigned nIndent, unsigned nReserve)
{
	unsigned nColumns = fb_columns ();
	if (nIndent > nColumns / 2)
	{
		nIndent = 0;
	}
	pWrap->pText = pLine->Text;
	pWrap->nIndent = nIndent;
	pWrap->nRows = 0;

	unsigned nPos = 0;
	unsigned nWidth = nColumns - nReserve;
	unsigned nNoBreak = nIndent;		/* do not break up to this position */
	do
	{
		unsigned nEnd = pLine->nLength;
		unsigned nNext = nEnd;
		if (nEnd - nPos > nWidth)
		{
			nEnd = nPos + nWidth;
			nNext = nEnd;
			for (unsigned i = nEnd; i > nPos + nNoBreak; i--)
			{
				if (pLine->Text[i] == ' ' && !joins (pLine->Text, i))
				{
					nEnd = i;
					nNext = i + 1;
					break;
				}
			}

			while (pLine->Text[nNext] == ' ')
			{
				nNext++;
			}
		}

		pWrap->Start[pWrap->nRows] = nPos;
		pWrap->End[pWrap->nRows] = nEnd;
		pWrap->nRows++;

		nPos = nNext;
		nWidth = nColumns - nIndent;
		nNoBreak = 0;
	}
	while (nPos < pLine->nLength && pWrap->nRows < WRAP_MAX_ROWS);
}

void wrap_draw (const TWrap *pWrap, unsigned nRow, unsigned nFrom, unsigned nTo, u32 nColor, u32 nBackground)
{
	for (unsigned i = 0; i < pWrap->nRows; i++)
	{
		unsigned nStart = pWrap->Start[i] > nFrom ? pWrap->Start[i] : nFrom;
		unsigned nEnd = pWrap->End[i] < nTo ? pWrap->End[i] : nTo;
		if (nStart < nEnd)
		{
			unsigned nColumn = (i == 0 ? 0 : pWrap->nIndent) + nStart - pWrap->Start[i];
			fb_draw_text (nColumn, nRow + i, pWrap->pText + nStart, nEnd - nStart, nColor, nBackground);
		}
	}
}
