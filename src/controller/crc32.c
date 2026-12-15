/*
 * crc32.c - CRC-32. See crc32.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "crc32.h"
#include <stdio.h>
#include <stdlib.h>

unsigned long crc32_compute (const unsigned char *pData, size_t ulSize)
{
	unsigned long ulCRC = 0xFFFFFFFFUL;
	for (size_t i = 0; i < ulSize; i++)
	{
		ulCRC ^= pData[i];
		for (int k = 0; k < 8; k++)
		{
			ulCRC = (ulCRC >> 1) ^ (0xEDB88320UL & (0UL - (ulCRC & 1)));
		}
	}

	return ~ulCRC & 0xFFFFFFFFUL;
}

int crc32_parse (const char *pText, unsigned long *pulCRC32)
{
	char *pEnd;
	*pulCRC32 = strtoul (pText, &pEnd, 16);

	return pEnd != pText && *pEnd == '\0' ? 0 : -1;
}

const char *crc32_mismatch_note (int bShow, unsigned long ulGot, const char *pOther, unsigned long ulOther)
{
	if (!bShow)
	{
		return "";
	}

	static char s_Note[64];
	snprintf (s_Note, sizeof s_Note, " (CRC-32 0x%08lX, but %s 0x%08lX)", ulGot, pOther, ulOther);

	return s_Note;
}
