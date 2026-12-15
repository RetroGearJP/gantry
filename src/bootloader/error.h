/*
 * error.h - Errors of the protocol ("#ERR:<name>" and the value after it)
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef ERROR_H
#define ERROR_H

#include "io.h"
#include "line.h"

/* How the value of an error is written */
#define ERROR_VALUE_NONE	0
#define ERROR_VALUE_HEX		1	/* " 0x<hex>" (address, type, character) */
#define ERROR_VALUE_DEC		2	/* " <decimal>" (amount) */
#define ERROR_VALUE_CRC		3	/* " 0x<8 hex digits>" (CRC-32) */

typedef struct
{
	const char	*pName;			/* "checksum", "address" and so on */
	int			nValueFormat;	/* how ulValue is written (ERROR_VALUE_*) */
	uptr		ulValue;
}
TLoaderError;

/* An error without a value */
static inline TLoaderError error_plain (const char *pName)
{
	TLoaderError Error = {pName, ERROR_VALUE_NONE, 0};

	return Error;
}

/* An error with a hex value (address, type, character) */
static inline TLoaderError error_hex (const char *pName, uptr ulValue)
{
	TLoaderError Error = {pName, ERROR_VALUE_HEX, ulValue};

	return Error;
}

/* An error with a CRC-32 value */
static inline TLoaderError error_crc (const char *pName, u32 nCRC)
{
	TLoaderError Error = {pName, ERROR_VALUE_CRC, nCRC};

	return Error;
}

/* An error with a decimal value (amount) */
static inline TLoaderError error_dec (const char *pName, unsigned nValue)
{
	TLoaderError Error = {pName, ERROR_VALUE_DEC, nValue};

	return Error;
}

/* Append the text of the error (such as "address 0x1000 not writable") to pLine */
void error_describe (TLine *pLine, const TLoaderError *pError);

#endif
