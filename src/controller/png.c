/*
 * png.c - Writes PNG. See png.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "png.h"
#include "crc32.h"
#include "file.h"
#include "msg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHUNK_TYPE_SIZE	4		/* number of characters in a chunk type (such as "IHDR") */

#define STORED_MAX		65535	/* maximum size of an uncompressed block of deflate */
#define ADLER_MOD		65521

static void put_be32 (unsigned char *p, unsigned long ulValue)
{
	p[0] = (unsigned char) (ulValue >> 24);
	p[1] = (unsigned char) (ulValue >> 16);
	p[2] = (unsigned char) (ulValue >> 8);
	p[3] = (unsigned char) ulValue;
}

/* Write the rows of pixels (each with the filter type 0 in front) to pOut in zlib form (uncompressed blocks), and
 * return the length */
static size_t make_zlib (unsigned char *pOut, const unsigned char *pRaw, size_t ulRawSize)
{
	unsigned char *p = pOut;
	*p++ = 0x78;			/* deflate, 32 KB window */
	*p++ = 0x01;			/* no compression; (0x78 * 256 + 0x01) is divisible by 31 */

	size_t ulDone = 0;
	do
	{
		size_t ulBlock = ulRawSize - ulDone < STORED_MAX ? ulRawSize - ulDone : STORED_MAX;
		*p++ = ulDone + ulBlock == ulRawSize ? 1 : 0;	/* BFINAL, and BTYPE 00 */
		*p++ = (unsigned char) ulBlock;
		*p++ = (unsigned char) (ulBlock >> 8);
		*p++ = (unsigned char) ~ulBlock;
		*p++ = (unsigned char) (~ulBlock >> 8);
		memcpy (p, pRaw + ulDone, ulBlock);
		p += ulBlock;
		ulDone += ulBlock;
	}
	while (ulDone < ulRawSize);

	unsigned long ulA = 1;
	unsigned long ulB = 0;
	for (size_t i = 0; i < ulRawSize; i++)
	{
		ulA = (ulA + pRaw[i]) % ADLER_MOD;
		ulB = (ulB + ulA) % ADLER_MOD;
	}
	put_be32 (p, ulB << 16 | ulA);
	p += 4;

	return (size_t) (p - pOut);
}

/* Make the IDAT chunk (type and data, from malloc) from the pixels, and store the length of the data in
 * *pulDataLength. If there is not enough memory, prints that and returns NULL */
static unsigned char *make_idat (const unsigned char *pRGB, unsigned long ulWidth, unsigned long ulHeight,
                                 size_t *pulDataLength)
{
	size_t ulRowBytes = (size_t) ulWidth * 3;
	size_t ulRawSize = (size_t) ulHeight * (1 + ulRowBytes);
	size_t ulZlibMax = 2 + (ulRawSize / STORED_MAX + 1) * 5 + ulRawSize + 4;

	unsigned char *pRaw = malloc (ulRawSize);
	unsigned char *pChunk = malloc (CHUNK_TYPE_SIZE + ulZlibMax);
	if (!pRaw || !pChunk)
	{
		msg_error ("Not enough memory for the picture (%lux%lu)\n", ulWidth, ulHeight);
		free (pRaw);
		free (pChunk);
		return NULL;
	}

	for (size_t y = 0; y < ulHeight; y++)
	{
		unsigned char *pRow = pRaw + y * (1 + ulRowBytes);
		pRow[0] = 0;		/* no filter */
		memcpy (pRow + 1, pRGB + y * ulRowBytes, ulRowBytes);
	}

	memcpy (pChunk, "IDAT", CHUNK_TYPE_SIZE);
	*pulDataLength = make_zlib (pChunk + CHUNK_TYPE_SIZE, pRaw, ulRawSize);
	free (pRaw);

	return pChunk;
}

/* Write one chunk. pChunk is the type followed by the data (ulDataLength bytes). Returns 1 on success */
static int write_chunk (FILE *pStream, const unsigned char *pChunk, size_t ulDataLength)
{
	unsigned char Length[4];
	unsigned char CRC[4];
	size_t ulChunkSize = CHUNK_TYPE_SIZE + ulDataLength;
	put_be32 (Length, (unsigned long) ulDataLength);
	put_be32 (CRC, crc32_compute (pChunk, ulChunkSize));

	return    fwrite (Length, 1, sizeof Length, pStream) == sizeof Length
	       && fwrite (pChunk, 1, ulChunkSize, pStream) == ulChunkSize
	       && fwrite (CRC, 1, sizeof CRC, pStream) == sizeof CRC;
}

int png_write (const char *pFileName, const unsigned char *pRGB, unsigned long ulWidth, unsigned long ulHeight)
{
	static const unsigned char Signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
	static const unsigned char IEND[CHUNK_TYPE_SIZE] = {'I', 'E', 'N', 'D'};

	unsigned char IHDR[CHUNK_TYPE_SIZE + 13] = {'I', 'H', 'D', 'R'};
	put_be32 (IHDR + 4, ulWidth);
	put_be32 (IHDR + 8, ulHeight);
	IHDR[12] = 8;			/* 8 bits per color */
	IHDR[13] = 2;			/* RGB */
	/* Compression, filter and interlace are 0 */

	size_t ulIDATLength;
	unsigned char *pIDAT = make_idat (pRGB, ulWidth, ulHeight, &ulIDATLength);
	if (!pIDAT)
	{
		return -1;
	}

	FILE *pStream = file_create (pFileName);
	if (!pStream)
	{
		free (pIDAT);
		return -1;
	}

	int bOk =    fwrite (Signature, 1, sizeof Signature, pStream) == sizeof Signature
	          && write_chunk (pStream, IHDR, sizeof IHDR - CHUNK_TYPE_SIZE)
	          && write_chunk (pStream, pIDAT, ulIDATLength)
	          && write_chunk (pStream, IEND, 0);
	free (pIDAT);

	return file_finish (pStream, pFileName, bOk);
}
