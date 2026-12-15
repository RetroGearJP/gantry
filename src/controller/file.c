/*
 * file.c - Reads and writes whole files on the PC. See file.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "file.h"
#include "msg.h"
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#define READ_START_SIZE	(256 * 1024)	/* initial size of the read buffer when the file size is unknown */

/* Store the size of pStream in *pulSize and go back to the start. Returns 1 if the size is known, 0 if not (beyond
 * the range of ftell (), for example) */
static int get_size (FILE *pStream, size_t *pulSize)
{
	int bKnown = 0;
	if (fseek (pStream, 0, SEEK_END) == 0)
	{
		long nEnd = ftell (pStream);
		if (nEnd >= 0)
		{
			*pulSize = (size_t) nEnd;
			bKnown = 1;
		}
	}
	rewind (pStream);

	return bKnown;
}

/*
 * Read pStream to the end into pFile. ulCapacity is the initial size of the buffer, which is doubled whenever it is too
 * small. Returns the same values as file_read (). Even if it does not succeed, the caller must discard pFile->pData
 */
static int read_all (TFileData *pFile, FILE *pStream, const char *pFileName, size_t ulMaxSize, size_t ulCapacity)
{
	for (;;)
	{
		unsigned char *pNew = realloc (pFile->pData, ulCapacity);
		if (!pNew)
		{
			msg_error ("Not enough memory for %s\n", pFileName);
			return -1;
		}
		pFile->pData = pNew;

		/* Keep 1 byte for the '\0' at the end. If the buffer is not filled, it is the end or an error */
		size_t ulWanted = ulCapacity - 1 - pFile->ulSize;
		size_t ulRead = fread (pFile->pData + pFile->ulSize, 1, ulWanted, pStream);
		pFile->ulSize += ulRead;
		if (ulRead < ulWanted || (ulMaxSize != 0 && pFile->ulSize > ulMaxSize))
		{
			break;
		}

		ulCapacity *= 2;
	}

	if (ferror (pStream))
	{
		msg_error ("Cannot read %s: %s\n", pFileName, strerror (errno));
		return -1;
	}

	pFile->pData[pFile->ulSize] = '\0';

	return ulMaxSize != 0 && pFile->ulSize > ulMaxSize ? 1 : 0;
}

int file_read (TFileData *pFile, const char *pFileName, size_t ulMaxSize)
{
	memset (pFile, 0, sizeof *pFile);

	FILE *pStream = fopen (pFileName, "rb");
	if (!pStream)
	{
		msg_error ("Cannot open %s: %s\n", pFileName, strerror (errno));
		return -1;
	}

	/* If the size is known, the buffer has 1 byte more for the '\0' and 1 byte more to notice the end because it is
	 * not filled */
	size_t ulExpected = 0;
	int bKnown = get_size (pStream, &ulExpected);
	int nResult = 1;
	if (!bKnown || ulMaxSize == 0 || ulExpected <= ulMaxSize)
	{
		nResult = read_all (pFile, pStream, pFileName, ulMaxSize, bKnown ? ulExpected + 2 : READ_START_SIZE);
	}

	fclose (pStream);

	if (nResult != 0)
	{
		file_free (pFile);
	}

	return nResult;
}

void file_free (TFileData *pFile)
{
	free (pFile->pData);
	memset (pFile, 0, sizeof *pFile);
}

int file_write (const char *pFileName, const unsigned char *pData, size_t ulSize)
{
	FILE *pStream = file_create (pFileName);
	if (!pStream)
	{
		return -1;
	}

	return file_finish (pStream, pFileName, fwrite (pData, 1, ulSize, pStream) == ulSize);
}

FILE *file_create (const char *pFileName)
{
	FILE *pStream = fopen (pFileName, "wb");
	if (!pStream)
	{
		msg_error ("Cannot create %s: %s\n", pFileName, strerror (errno));
	}

	return pStream;
}

int file_finish (FILE *pStream, const char *pFileName, int bOk)
{
	if (fclose (pStream) != 0)
	{
		bOk = 0;
	}

	if (!bOk)
	{
		remove (pFileName);	/* do not leave a partly written file (so that it does not look like a success) */
		msg_error ("Cannot write %s (the partial file was removed)\n", pFileName);
		return -1;
	}

	return 0;
}
