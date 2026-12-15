/*
 * records.c - The form to send: a sequence of binary records. See records.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "records.h"
#include "protocol.h"
#include "crc32.h"
#include "msg.h"
#include <stdlib.h>
#include <string.h>

#define EXTRA_SIZE		(1 + RECORD_HEAD_SIZE + 1)	/* size of a record without its data ('=', head, checksum) */
#define START_SIZE		(64 * 1024)	/* initial size of the buffer for the form to send */
#define ADDRESS_LIMIT	0x10000		/* address range of one record (beyond it, an extended address record is needed) */

TRecord records_parse (const unsigned char *pBytes)
{
	TRecord Record = {pBytes[3], (unsigned) pBytes[1] << 8 | pBytes[2], pBytes[0], pBytes + RECORD_HEAD_SIZE};

	return Record;
}

int records_next (const TRecords *pRecords, size_t *pulOffset, TRecord *pRecord)
{
	if (*pulOffset >= pRecords->ulSize)
	{
		return 0;
	}

	*pRecord = records_parse (pRecords->pData + *pulOffset + 1);	/* from after '=' */
	*pulOffset += EXTRA_SIZE + pRecord->nLength;

	return 1;
}

/* Make room for ulCount more bytes. If it cannot, sets bFailed to 1 and returns -1 */
static int make_room (TRecords *pRecords, size_t ulCount)
{
	if (pRecords->bFailed)
	{
		return -1;
	}

	size_t ulNeeded = pRecords->ulSize + ulCount;
	if (ulNeeded <= pRecords->ulAllocated)
	{
		return 0;
	}

	size_t ulAllocated = pRecords->ulAllocated ? pRecords->ulAllocated * 2 : START_SIZE;
	if (ulAllocated < ulNeeded)
	{
		ulAllocated = ulNeeded;
	}

	unsigned char *pNew = realloc (pRecords->pData, ulAllocated);
	if (!pNew)
	{
		pRecords->bFailed = 1;
		return -1;
	}
	pRecords->pData = pNew;
	pRecords->ulAllocated = ulAllocated;

	return 0;
}

void records_add (TRecords *pRecords, const TRecord *pRecord)
{
	if (make_room (pRecords, EXTRA_SIZE + pRecord->nLength) != 0)
	{
		return;
	}

	unsigned char *pMark = pRecords->pData + pRecords->ulSize;
	*pMark = RECORD_MARK;

	unsigned char *pBytes = pMark + 1;		/* the form that records_parse () reads */
	pBytes[0] = (unsigned char) pRecord->nLength;
	pBytes[1] = (unsigned char) (pRecord->nAddress >> 8);
	pBytes[2] = (unsigned char) pRecord->nAddress;
	pBytes[3] = (unsigned char) pRecord->nType;
	if (pRecord->nLength > 0)
	{
		memcpy (pBytes + RECORD_HEAD_SIZE, pRecord->pData, pRecord->nLength);
	}

	unsigned nChecksumAt = RECORD_HEAD_SIZE + pRecord->nLength;
	unsigned char uchSum = 0;
	for (unsigned i = 0; i < nChecksumAt; i++)
	{
		uchSum += pBytes[i];
	}
	pBytes[nChecksumAt] = (unsigned char) -uchSum;

	pRecords->ulSize += EXTRA_SIZE + pRecord->nLength;
	pRecords->nCount++;
	if (pRecord->nType == RECORD_DATA)
	{
		pRecords->ulDataBytes += pRecord->nLength;
	}
}

/* Append an extended address record (nType is RECORD_LINEAR or RECORD_SEGMENT, the value is nBase) */
static void add_base (TRecords *pRecords, unsigned nType, unsigned nBase)
{
	const unsigned char Base[2] = {(unsigned char) (nBase >> 8), (unsigned char) nBase};
	const TRecord Record = {nType, 0, sizeof Base, Base};
	records_add (pRecords, &Record);
}

/* Append ulSize bytes from nAddress (not beyond ADDRESS_LIMIT) as records of RECORDS_DATA_MAX bytes */
static void add_pieces (TRecords *pRecords, unsigned nAddress, const unsigned char *pData, size_t ulSize)
{
	while (ulSize > 0)
	{
		unsigned nLength = ulSize < RECORDS_DATA_MAX ? (unsigned) ulSize : RECORDS_DATA_MAX;
		const TRecord Record = {RECORD_DATA, nAddress, nLength, pData};
		records_add (pRecords, &Record);

		nAddress += nLength;
		pData += nLength;
		ulSize -= nLength;
	}
}

void records_add_split (TRecords *pRecords, const TRecord *pRecord, unsigned nBaseType, unsigned nBase)
{
	unsigned nToLimit = ADDRESS_LIMIT - pRecord->nAddress;
	if (pRecord->nLength <= nToLimit)
	{
		add_pieces (pRecords, pRecord->nAddress, pRecord->pData, pRecord->nLength);
		return;
	}

	unsigned nNextBase = nBase + (nBaseType == RECORD_SEGMENT ? 0x1000 : 1);
	if (nNextBase > 0xFFFF)
	{
		records_add (pRecords, pRecord);
		return;
	}

	add_pieces (pRecords, pRecord->nAddress, pRecord->pData, nToLimit);
	add_base (pRecords, nBaseType, nNextBase);
	add_pieces (pRecords, 0, pRecord->pData + nToLimit, pRecord->nLength - nToLimit);
	add_base (pRecords, nBaseType, nBase);
}

int records_finish (TRecords *pRecords)
{
	if (pRecords->bFailed)
	{
		msg_error ("Not enough memory\n");
		records_free (pRecords);
		return -1;
	}

	pRecords->ulCRC32 = crc32_compute (pRecords->pData, pRecords->ulSize);

	return 0;
}

int records_from_binary (TRecords *pRecords, const unsigned char *pData, size_t ulSize, unsigned long ulBase)
{
	memset (pRecords, 0, sizeof *pRecords);
	make_room (pRecords, ulSize + ulSize / 2);	/* so that a large file does not need reallocation (16 bytes become
												 * 22) */

	for (size_t ulOffset = 0; ulOffset < ulSize; )
	{
		unsigned long ulAddress = ulBase + ulOffset;
		unsigned nAddress = (unsigned) (ulAddress % ADDRESS_LIMIT);
		size_t ulLength = ADDRESS_LIMIT - nAddress;
		if (ulLength > ulSize - ulOffset)
		{
			ulLength = ulSize - ulOffset;
		}

		add_base (pRecords, RECORD_LINEAR, (unsigned) (ulAddress / ADDRESS_LIMIT));
		add_pieces (pRecords, nAddress, pData + ulOffset, ulLength);
		ulOffset += ulLength;
	}

	static const TRecord EndOfFile = {RECORD_EOF, 0, 0, NULL};
	records_add (pRecords, &EndOfFile);

	return records_finish (pRecords);
}

void records_free (TRecords *pRecords)
{
	free (pRecords->pData);
	memset (pRecords, 0, sizeof *pRecords);
}
