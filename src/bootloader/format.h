/*
 * format.h - Turns numbers into characters (used for responses and the screen)
 *
 * Each function writes characters from the start of pBuffer (without a '\0') and returns the number of characters
 * written. pBuffer needs room for FORMAT_MAX_DIGITS characters. The digits are counted first and written from the end,
 * so they can be written directly into the line of the caller (the data cache is not used, so a buffer in between would
 * be slow).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef FORMAT_H
#define FORMAT_H

#include "io.h"

#define FORMAT_MAX_DIGITS	16	/* 16 hex digits for 64 bits (unsigned has 10 decimal digits) */

/* Decimal */
unsigned format_dec (char *pBuffer, unsigned nValue);

/* Hex (upper case, without "0x"). With fewer than nMinDigits digits, it is filled with leading zeros (nMinDigits is
 * 1 to 16; with 1, there are no leading zeros) */
unsigned format_hex (char *pBuffer, uptr ulValue, unsigned nMinDigits);

#define FORMAT_CRC_DIGITS	8	/* digits of a CRC-32 (leading zeros are written too, the same as in the output of
								 * gantry) */

#endif
