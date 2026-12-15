/*
 * ihex.c - Receives Intel HEX records and writes them to memory
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "ihex.h"
#include "board.h"
#include "io.h"
#include "uart.h"
#include "crc32.h"
#include "protocol.h"

void ihex_init (TIHexLoader *pLoader)
{
	static const TIHexLoader Initial = {.ulEntry = KERNEL_BASE, .Stats.nCRC32 = CRC32_INITIAL};

	*pLoader = Initial;
}

/* Rejects writes below WRITE_BASE, to the bootloader and to the top of the stack (STACK_RESERVE), and addresses that
 * overflow. The upper limit (beyond the RAM) is not checked */
static int address_ok (uptr ulAddress, unsigned nLength)
{
	uptr ulEnd = ulAddress + nLength;

	return    ulAddress >= WRITE_BASE
	       && ulEnd >= ulAddress
	       && (ulEnd <= LOADER_BASE || ulAddress >= LOADER_BASE + LOADER_MAX_SIZE)
	       && (ulEnd <= STACK_TOP - STACK_RESERVE || ulAddress >= STACK_TOP);
}

static TIHexResult set_error (TIHexLoader *pLoader, TLoaderError Error)
{
	pLoader->Error = Error;

	return IHEX_ERROR;
}

/* 2 bytes, big endian */
static uptr be16 (const u8 *p)
{
	return (uptr) (p[0] << 8 | p[1]);
}

/* Count the number of data bytes written and their range */
static void count_data (TTransferStats *pStats, uptr ulAddress, unsigned nDataLength)
{
	if (nDataLength == 0)
	{
		return;
	}

	if (pStats->nDataBytes == 0 || ulAddress < pStats->ulDataStart)
	{
		pStats->ulDataStart = ulAddress;
	}

	if (ulAddress + nDataLength > pStats->ulDataEnd)
	{
		pStats->ulDataEnd = ulAddress + nDataLength;
	}

	pStats->nDataBytes += nDataLength;
}

/* Process a record whose checksum is correct */
static TIHexResult process_record (TIHexLoader *pLoader, const u8 *pRecord)
{
	/* Data length for each type (not fixed for RECORD_DATA) */
	static const u8 TypeDataLength[] =
	{
		[RECORD_EOF] = 0,
		[RECORD_SEGMENT] = 2,
		[RECORD_START_SEGMENT] = 4,
		[RECORD_LINEAR] = 2,
		[RECORD_START_LINEAR] = 4
	};

	unsigned nDataLength = pRecord[0];
	uptr ulAddress = be16 (&pRecord[1]);
	unsigned nType = pRecord[3];
	const u8 *pData = &pRecord[RECORD_HEAD_SIZE];

	if (   nType >= sizeof TypeDataLength
	    || (nType != RECORD_DATA && nDataLength != TypeDataLength[nType]))
	{
		return set_error (pLoader, error_hex ("record", nType));
	}

	switch (nType)
	{
	case RECORD_DATA:
		ulAddress += pLoader->ulBaseAddress;
		if (!address_ok (ulAddress, nDataLength))
		{
			return set_error (pLoader, error_hex ("address", ulAddress));
		}

		for (unsigned i = 0; i < nDataLength; i++)
		{
			write8 (ulAddress + i, pData[i]);
		}

		count_data (&pLoader->Stats, ulAddress, nDataLength);
		break;

	case RECORD_EOF:
#if KERNEL32
		/* Without a start address record, it is a 32-bit kernel if data was written below KERNEL_BASE */
		if (   !pLoader->bEntryGiven
		    && pLoader->Stats.nDataBytes != 0 && pLoader->Stats.ulDataStart < KERNEL_BASE)
		{
			pLoader->ulEntry = KERNEL32_BASE;
		}
#endif
		return IHEX_EOF;

	case RECORD_SEGMENT:
		pLoader->ulBaseAddress = be16 (pData) << 4;
		break;

	case RECORD_START_SEGMENT:		/* objcopy writes this one if it is below 1 MB */
		pLoader->ulEntry = (be16 (pData) << 4) + be16 (pData + 2);
		pLoader->bEntryGiven = 1;
		break;

	case RECORD_LINEAR:
		pLoader->ulBaseAddress = be16 (pData) << 16;
		break;

	case RECORD_START_LINEAR:
		pLoader->ulEntry = be16 (pData) << 16 | be16 (pData + 2);
		pLoader->bEntryGiven = 1;
		break;
	}

	return IHEX_OK;
}

TIHexResult ihex_read_record (TIHexLoader *pLoader)
{
	u8 Record[RECORD_MAX_SIZE];

	unsigned nRecordLength = RECORD_HEAD_SIZE;	/* temporary value until the length byte has been read */
	unsigned nSum = 0;
	for (unsigned i = 0; i < nRecordLength; i++)
	{
		unsigned nByte = uart_getc ();

		Record[i] = (u8) nByte;
		nSum += nByte;

		if (i == 0)
		{
			nRecordLength = RECORD_HEAD_SIZE + nByte + 1;
		}
	}

	/* The CRC-32 covers '=' and all the bytes of the record (this protects the address and the type too; gantry
	 * computes it over the form that it sends) */
	static const u8 uchMark = RECORD_MARK;
	pLoader->Stats.nCRC32 = crc32_update (pLoader->Stats.nCRC32, &uchMark, 1);
	pLoader->Stats.nCRC32 = crc32_update (pLoader->Stats.nCRC32, Record, nRecordLength);

	pLoader->Stats.nReceivedSize += 1 + nRecordLength;	/* '=' is counted too (the same as 'Z') */

	if (nSum & 0xFF)			/* the lower 8 bits of the sum of all bytes are 0 */
	{
		return set_error (pLoader, error_plain ("checksum"));
	}

	return process_record (pLoader, Record);
}
