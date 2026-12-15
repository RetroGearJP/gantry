/*
 * format.c - Turns numbers into characters. See format.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "format.h"

unsigned format_dec (char *pBuffer, unsigned nValue)
{
	unsigned nDigits = 1;
	for (unsigned n = nValue; n >= 10; n /= 10)
	{
		nDigits++;
	}

	for (unsigned i = nDigits; i > 0; i--)
	{
		pBuffer[i - 1] = (char) ('0' + nValue % 10);
		nValue /= 10;
	}

	return nDigits;
}

unsigned format_hex (char *pBuffer, uptr ulValue, unsigned nMinDigits)
{
	unsigned nDigits = 1;
	for (uptr ul = ulValue; ul > 0xF; ul >>= 4)
	{
		nDigits++;
	}
	if (nDigits < nMinDigits)
	{
		nDigits = nMinDigits;
	}

	for (unsigned i = nDigits; i > 0; i--)
	{
		pBuffer[i - 1] = "0123456789ABCDEF"[ulValue & 0xF];
		ulValue >>= 4;
	}

	return nDigits;
}
