/*
 * crc32.c - CRC-32. See crc32.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "crc32.h"

u32 crc32_update (u32 nCRC, const u8 *pData, unsigned nLength)
{
	for (unsigned i = 0; i < nLength; i++)
	{
		nCRC ^= pData[i];
		for (unsigned k = 0; k < 8; k++)
		{
			nCRC = (nCRC >> 1) ^ (0xEDB88320U & (0U - (nCRC & 1)));
		}
	}

	return nCRC;
}
