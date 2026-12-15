/*
 * ihex.h - Receives Intel HEX records and writes them to memory
 *
 * A record arrives as '=' followed by its bytes as they are (length, address, type, data, checksum).
 * Types handled: 00 data, 01 end of file, 02/04 extended address, 03/05 start address.
 * Other types, and types 01 to 05 with a wrong length, are errors ("record 0x<type>").
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef IHEX_H
#define IHEX_H

#include "io.h"
#include "error.h"

/* Numbers of the transfer (shown on the screen; nRecords is only used to see whether it is the first record) */
typedef struct
{
	unsigned		nRecords;		/* number of records received */
	unsigned		nStartMicros;	/* timer_micros () at the first record */
	unsigned		nReceivedSize;	/* number of bytes received, counted in the binary form ('=' and the record) */
	unsigned		nTotalSize;		/* the total told by 'Z' */
	unsigned		nDataBytes;		/* number of data bytes written */
	uptr			ulDataStart;	/* lowest address written */
	uptr			ulDataEnd;		/* highest address written + 1 */
	u32				nCRC32;			/* running value of the CRC-32 of the records received ('=' and all the bytes of
									 * each record), in the order received (starts as 0xFFFFFFFF; the result is this
									 * value inverted, the same as zlib) */
}
TTransferStats;

/* State of reception in one session (ihex_init () sets the initial state) */
typedef struct
{
	uptr			ulBaseAddress;	/* from an extended address record (type 02/04) */
	uptr			ulEntry;		/* from a start address record (type 03/05); without one, KERNEL_BASE
									 * (KERNEL32_BASE in the images with KERNEL32, if data was written below
									 * KERNEL_BASE) */
	int				bEntryGiven;	/* a start address record was received */
	TTransferStats	Stats;

	TLoaderError	Error;			/* for IHEX_ERROR ("checksum", "address", "record") */
}
TIHexLoader;

typedef enum
{
	IHEX_OK,	/* the record was processed */
	IHEX_EOF,	/* the end-of-file record was received */
	IHEX_ERROR	/* Error tells what went wrong */
}
TIHexResult;

void ihex_init (TIHexLoader *pLoader);

/* Read the record that follows '=', and process it */
TIHexResult ihex_read_record (TIHexLoader *pLoader);

#endif
