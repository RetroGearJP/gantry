/*
 * hexfile.c - Reads a kernel file and turns it into the form to send. See hexfile.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "hexfile.h"
#include "protocol.h"
#include "file.h"
#include "kernels.h"
#include "path.h"
#include "text.h"
#include "msg.h"
#include <string.h>

/* From lines to records */

/* The value of a hex digit. -1 if it is not a hex digit */
static int hex_digit (int c)
{
	if (c >= '0' && c <= '9')
	{
		return c - '0';
	}

	if (c >= 'A' && c <= 'F')
	{
		return c - 'A' + 10;
	}

	if (c >= 'a' && c <= 'f')
	{
		return c - 'a' + 10;
	}

	return -1;
}

/* Take one line from pText, store its range without the white space around it (including CR) in *ppLine and *ppEnd,
 * and return the start of the next line */
static const char *take_line (const char *pText, const char **ppLine, const char **ppEnd)
{
	const char *pLine = pText;
	const char *pEnd = strchr (pLine, '\n');
	const char *pNext;
	if (pEnd)
	{
		pNext = pEnd + 1;
	}
	else
	{
		pEnd = pLine + strlen (pLine);
		pNext = pEnd;
	}

	while (pLine < pEnd && strchr (" \t\r\f\v", *pLine))
	{
		pLine++;
	}

	while (pEnd > pLine && strchr (" \t\r\f\v", pEnd[-1]))
	{
		pEnd--;
	}

	*ppLine = pLine;
	*ppEnd = pEnd;

	return pNext;
}

/* Turn one line (from pLine to before pEnd) into the bytes of a record in pBytes, and store the number of bytes in
 * *pulCount. If the form of the line (':', hex digits, an even number of digits, the length field and the number of
 * bytes) is wrong, returns a description of that (NULL if it is all right) */
static const char *decode_line (const char *pLine, const char *pEnd, unsigned char *pBytes, size_t *pulCount)
{
	if (*pLine != ':')
	{
		return "not an Intel HEX record (it must start with ':')";
	}

	size_t ulDigits = (size_t) (pEnd - pLine - 1);
	if (ulDigits % 2 != 0)
	{
		return "odd number of hex digits";
	}

	size_t ulCount = ulDigits / 2;
	if (ulCount < RECORD_HEAD_SIZE + 1)
	{
		return "record too short";
	}

	if (ulCount > RECORD_MAX_SIZE)
	{
		return "record too long";
	}

	for (size_t i = 0; i < ulCount; i++)
	{
		int nHigh = hex_digit (pLine[1 + i * 2]);
		int nLow = hex_digit (pLine[2 + i * 2]);
		if (nHigh < 0 || nLow < 0)
		{
			return "invalid hex digit";
		}

		pBytes[i] = (unsigned char) (nHigh << 4 | nLow);
	}

	/* With a wrong length field, the bootloader would lose track of where the binary records begin and end */
	if (RECORD_HEAD_SIZE + pBytes[0] + 1U != ulCount)
	{
		return "length field does not match the record";
	}

	*pulCount = ulCount;

	return NULL;
}

/* The data length for each type. -1 if it is not fixed, -2 for an unknown type */
static int expected_length (unsigned nType)
{
	switch (nType)
	{
	case RECORD_DATA:			return -1;
	case RECORD_EOF:			return 0;
	case RECORD_SEGMENT:		return 2;
	case RECORD_START_SEGMENT:	return 4;
	case RECORD_LINEAR:			return 2;
	case RECORD_START_LINEAR:	return 4;
	default:					return -2;
	}
}

/* Check the contents of a record (the checksum, the type and the length for the type, and that it does not come
 * after the EOF record). If something is wrong, returns a description of it (NULL if it is all right) */
static const char *check_record (const unsigned char *pBytes, size_t ulCount, int bAfterEOF)
{
	if (bAfterEOF)
	{
		return "record after the end-of-file record";
	}

	unsigned char uchSum = 0;
	for (size_t i = 0; i < ulCount; i++)
	{
		uchSum += pBytes[i];
	}
	if (uchSum != 0)
	{
		return "checksum mismatch";
	}

	TRecord Record = records_parse (pBytes);
	int nExpectedLength = expected_length (Record.nType);
	if (nExpectedLength == -2)
	{
		return "unknown record type";
	}

	if (nExpectedLength >= 0 && (unsigned) nExpectedLength != Record.nLength)
	{
		return "wrong length for the record type";
	}

	return NULL;
}

/* 2 bytes, big endian */
static unsigned be16 (const unsigned char *p)
{
	return (unsigned) p[0] << 8 | p[1];
}

/* Read all the lines of pText and append the form to send to pRecords. Sets *pbEOFRecord to 1 if there is an
 * end-of-file record. On error, prints it and returns -1 */
static int load_records (TRecords *pRecords, const char *pText, const char *pFileName, int *pbEOFRecord)
{
	unsigned nLine = 0;
	unsigned nBaseType = RECORD_LINEAR;	/* the current extended address record (passed to records_add_split ()) */
	unsigned nBase = 0;
	const char *pNext = pText;
	while (*pNext != '\0')
	{
		const char *pLine;
		const char *pEnd;
		pNext = take_line (pNext, &pLine, &pEnd);
		nLine++;

		if (pLine == pEnd)
		{
			continue;
		}

		unsigned char Bytes[RECORD_MAX_SIZE];
		size_t ulCount;
		const char *pError = decode_line (pLine, pEnd, Bytes, &ulCount);
		if (!pError)
		{
			pError = check_record (Bytes, ulCount, *pbEOFRecord);
		}
		if (pError)
		{
			msg_error ("%s:%u: %s\n", pFileName, nLine, pError);
			return -1;
		}

		TRecord Record = records_parse (Bytes);
		if (Record.nType == RECORD_DATA && Record.nLength > RECORDS_DATA_MAX)
		{
			records_add_split (pRecords, &Record, nBaseType, nBase);
			continue;
		}

		if (Record.nType == RECORD_SEGMENT || Record.nType == RECORD_LINEAR)
		{
			nBaseType = Record.nType;
			nBase = be16 (Record.pData);
		}

		if (Record.nType == RECORD_EOF)
		{
			*pbEOFRecord = 1;
		}

		records_add (pRecords, &Record);
	}

	return 0;
}

/* Checking the whole file */

/* If there is a start address record (the last one counts), store its address in *pulStart and return 1 */
static int find_start (const TRecords *pRecords, unsigned long *pulStart)
{
	int bFound = 0;
	size_t ulOffset = 0;
	TRecord Record;
	while (records_next (pRecords, &ulOffset, &Record))
	{
		switch (Record.nType)
		{
		case RECORD_START_SEGMENT:		/* CS:IP */
			*pulStart = ((unsigned long) be16 (Record.pData) << 4) + be16 (Record.pData + 2);
			bFound = 1;
			break;

		case RECORD_START_LINEAR:
			*pulStart = (unsigned long) be16 (Record.pData) << 16 | be16 (Record.pData + 2);
			bFound = 1;
			break;
		}
	}

	return bFound;
}

/* Is ulStart inside the range of one of the data records (taking the extended address records into account)? */
static int start_in_data (const TRecords *pRecords, unsigned long ulStart)
{
	unsigned long ulBase = 0;
	size_t ulOffset = 0;
	TRecord Record;
	while (records_next (pRecords, &ulOffset, &Record))
	{
		switch (Record.nType)
		{
		case RECORD_DATA:
		{
			unsigned long ulAddress = ulBase + Record.nAddress;
			if (ulStart >= ulAddress && ulStart < ulAddress + Record.nLength)
			{
				return 1;
			}
			break;
		}

		case RECORD_SEGMENT:
			ulBase = (unsigned long) be16 (Record.pData) << 4;
			break;

		case RECORD_LINEAR:
			ulBase = (unsigned long) be16 (Record.pData) << 16;
			break;
		}
	}

	return 0;
}

/* Check the whole file after reading all of it. On error, prints it and returns -1 */
static int check_records (const TRecords *pRecords, const char *pFileName, int bEOFRecord)
{
	if (pRecords->nCount == 0)
	{
		msg_error ("%s: no Intel HEX records\n", pFileName);
		return -1;
	}

	if (pRecords->ulDataBytes == 0)
	{
		msg_error ("%s: no data records\n", pFileName);
		return -1;
	}

	unsigned long ulStart;
	if (find_start (pRecords, &ulStart) && !start_in_data (pRecords, ulStart))
	{
		msg_error ("%s: start address 0x%lX is outside the data\n", pFileName, ulStart);
		return -1;
	}

	if (!bEOFRecord)
	{
		msg_error ("%s: no end-of-file record (is the file complete?)\n", pFileName);
		return -1;
	}

	return 0;
}

/* Files */

/* Turn the contents of an Intel HEX file into the form to send. On error, prints it and returns -1 */
static int load_hex (TRecords *pRecords, const TFileData *pFile, const char *pFileName)
{
	int bEOFRecord = 0;
	if (load_records (pRecords, (const char *) pFile->pData, pFileName, &bEOFRecord) != 0)	/* ends with '\0' */
	{
		return -1;
	}

	return records_finish (pRecords) == 0 ? check_records (pRecords, pFileName, bEOFRecord) : -1;
}

/* 1 if the contents start with ID1 and ID2, the two fixed bytes that identify the gzip format (RFC 1952, 2.3.1) */
static int is_gzip (const TFileData *pFile)
{
	return pFile->ulSize >= 2 && pFile->pData[0] == 0x1F && pFile->pData[1] == 0x8B;
}

/*
 * Turn the contents of a kernel*.img (binary) into the form to send, placed from the address where the firmware loads a
 * kernel of that name. There is no start address record: the bootloader jumps to 0x8000 if the address is below the
 * lower limit of the 64-bit images, otherwise to 0x80000. On error, prints it and returns -1
 */
static int load_img (TRecords *pRecords, const TFileData *pFile, const char *pFileName, unsigned long ulBase)
{
	if (pFile->ulSize == 0)
	{
		msg_error ("%s: empty file\n", pFileName);
		return -1;
	}

	if (is_gzip (pFile))
	{
		msg_error ("%s: compressed with gzip; send the uncompressed image or an Intel HEX file\n", pFileName);
		return -1;
	}

	return records_from_binary (pRecords, pFile->pData, pFile->ulSize, ulBase);
}

int hex_load (TRecords *pRecords, const char *pFileName)
{
	memset (pRecords, 0, sizeof *pRecords);

	int bImg = text_ends_with (pFileName, ".img");
	unsigned long ulBase = bImg ? kernels_load_address (path_name_part (pFileName)) : 0;
	if (bImg && ulBase == 0)
	{
		msg_error ("%s: the load address is not known for an image with this name\n", pFileName);
		msg_error ("Use an Intel HEX file, or one of these names: %s\n", kernels_names ());
		return -1;
	}

	TFileData File;
	if (file_read (&File, pFileName, 0) != 0)
	{
		return -1;
	}

	int nResult = bImg ? load_img (pRecords, &File, pFileName, ulBase) : load_hex (pRecords, &File, pFileName);
	file_free (&File);

	if (nResult != 0)
	{
		records_free (pRecords);
	}

	return nResult;
}
