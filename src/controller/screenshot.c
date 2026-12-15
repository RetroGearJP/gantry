/*
 * screenshot.c - --screenshot:FILE. See screenshot.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "screenshot.h"
#include "protocol.h"
#include "loader.h"
#include "sdlink.h"
#include "crc32.h"
#include "png.h"
#include "sys.h"
#include "msg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WHAT				"Screenshot"	/* start of the error messages */

#define SCREEN_TIMEOUT_MS	30000	/* the response to 'S' (the bootloader compresses the screen once to count the
									 * bytes before it sends them) */
#define SCREEN_MAX_SIDE		8192	/* maximum width and height for 'S' (to check the response) */

/* The response to 'S' */
typedef struct
{
	unsigned long	ulWidth;
	unsigned long	ulHeight;
	unsigned long	ulSize;			/* number of bytes of the compressed rows */
	unsigned long	ulCRC32;		/* CRC-32 of the compressed rows */
}
TScreen;

/* Send 'S', wait for "#SCREEN:<width> <height> <size> 0x<CRC-32>" and store it in pScreen. Returns 0 on success, or
 * prints the error and returns -1 */
static int ask_screen (TLink *pLink, TScreen *pScreen)
{
	if (loader_send (pLink, CMD_SCREEN, NULL) != 0)
	{
		return -1;
	}

	msg_progress ("Reading the screen ... ");

	char Value[96];
	TLinkResult Result = link_wait_reply (pLink, "#SCREEN:", SCREEN_TIMEOUT_MS, Value, sizeof Value);
	msg_progress_clear ();
	if (sdlink_check (Result, pLink, WHAT, "") != 0)
	{
		return -1;
	}

	/* No compressed row is longer than its first byte plus 3 bytes for each pixel (so that malloc never gets a size
	 * without a limit) */
	if (   sscanf (Value, "%lu %lu %lu 0x%lx", &pScreen->ulWidth, &pScreen->ulHeight, &pScreen->ulSize,
	               &pScreen->ulCRC32) != 4
	    || pScreen->ulWidth == 0 || pScreen->ulWidth > SCREEN_MAX_SIDE
	    || pScreen->ulHeight == 0 || pScreen->ulHeight > SCREEN_MAX_SIDE
	    || pScreen->ulSize > pScreen->ulHeight * (1 + pScreen->ulWidth * 3))
	{
		msg_error (WHAT ": unexpected answer \"#SCREEN:%s\"\n", Value);
		return -1;
	}

	return 0;
}

/* Receive the compressed rows into pData and check them. Returns 0 on success, or prints the error and returns -1 */
static int receive_data (TLink *pLink, const TScreen *pScreen, unsigned char *pData)
{
	TLinkResult Result = link_read_raw (pLink, pData, pScreen->ulSize, SD_DATA_GAP_MS, "the screen");
	if (sdlink_check (Result, pLink, WHAT, "") != 0)
	{
		return -1;
	}

	unsigned long ulOurCRC = crc32_compute (pData, pScreen->ulSize);
	if (ulOurCRC != pScreen->ulCRC32)
	{
		msg_error (WHAT ": the data was damaged on the way%s\n",
		           crc32_mismatch_note (pLink->bVerbose, ulOurCRC, "the bootloader sent", pScreen->ulCRC32));
		return -1;
	}

	return 0;
}

/* Write the RGB565 pixel nPixel to pRGB as 3 bytes of RGB (the upper bits are repeated in the lower ones) */
static void expand_pixel (unsigned char *pRGB, unsigned nPixel)
{
	unsigned nRed = nPixel >> 11 & 0x1F;
	unsigned nGreen = nPixel >> 5 & 0x3F;
	unsigned nBlue = nPixel & 0x1F;
	pRGB[0] = (unsigned char) (nRed << 3 | nRed >> 2);
	pRGB[1] = (unsigned char) (nGreen << 2 | nGreen >> 4);
	pRGB[2] = (unsigned char) (nBlue << 3 | nBlue >> 2);
}

/* Expand the list of runs of one row (from pData to before pEnd) into pRow, a row of ulWidth pixels. Returns the
 * position of what follows, or NULL if it does not fit the row exactly */
static const unsigned char *decode_runs (const unsigned char *pData, const unsigned char *pEnd, unsigned char *pRow,
                                         unsigned long ulWidth)
{
	unsigned long ulLeft = ulWidth;
	while (ulLeft > 0)
	{
		if (pEnd - pData < 3)
		{
			return NULL;
		}

		unsigned long ulRun = pData[0] + 1UL;
		if (ulRun > ulLeft)
		{
			return NULL;
		}
		ulLeft -= ulRun;

		unsigned char Pixel[3];
		expand_pixel (Pixel, pData[1] | (unsigned) pData[2] << 8);
		pData += 3;

		for (; ulRun > 0; ulRun--)
		{
			memcpy (pRow, Pixel, sizeof Pixel);
			pRow += sizeof Pixel;
		}
	}

	return pData;
}

/* Expand the compressed rows pData (capture.h of the bootloader; the start of a row is CAPTURE_ROW_* in protocol.h)
 * into RGB (3 bytes per pixel). Returns 0 if the data fits the width and height exactly; if not, prints that and
 * returns -1 */
static int decode_screen (const TScreen *pScreen, const unsigned char *pData, unsigned char *pRGB)
{
	const unsigned char *pEnd = pData + pScreen->ulSize;
	size_t ulRowBytes = (size_t) pScreen->ulWidth * 3;
	for (unsigned long y = 0; y < pScreen->ulHeight && pData; y++)
	{
		unsigned char *pRow = pRGB + y * ulRowBytes;
		int nTag = pData < pEnd ? *pData++ : -1;
		if (nTag == CAPTURE_ROW_REPEAT && y > 0)
		{
			memcpy (pRow, pRow - ulRowBytes, ulRowBytes);
		}
		else
		{
			pData = nTag == CAPTURE_ROW_RUNS ? decode_runs (pData, pEnd, pRow, pScreen->ulWidth) : NULL;
		}
	}

	if (pData != pEnd)
	{
		msg_error (WHAT ": the data does not make a %lux%lu screen\n", pScreen->ulWidth, pScreen->ulHeight);
		return -1;
	}

	return 0;
}

/* Receive the screen that follows the response to 'S' and make it RGB (3 bytes per pixel, from malloc). On error,
 * prints it and returns NULL */
static unsigned char *receive_screen (TLink *pLink, const TScreen *pScreen)
{
	unsigned char *pData = malloc (pScreen->ulSize ? pScreen->ulSize : 1);
	unsigned char *pRGB = malloc ((size_t) pScreen->ulWidth * pScreen->ulHeight * 3);
	int nResult = -1;
	if (!pData || !pRGB)
	{
		msg_error ("Not enough memory for the screen (%lux%lu)\n", pScreen->ulWidth, pScreen->ulHeight);
	}
	else if (receive_data (pLink, pScreen, pData) == 0)
	{
		nResult = decode_screen (pScreen, pData, pRGB);
	}
	free (pData);

	if (nResult != 0)
	{
		free (pRGB);
		return NULL;
	}

	return pRGB;
}

int screenshot_take (TLink *pLink, const char *pFileName)
{
	unsigned long long ullStart = sys_now_millis ();

	TScreen Screen;
	if (ask_screen (pLink, &Screen) != 0)
	{
		return -1;
	}

	unsigned char *pRGB = receive_screen (pLink, &Screen);
	if (!pRGB)
	{
		return -1;
	}

	int nResult = png_write (pFileName, pRGB, Screen.ulWidth, Screen.ulHeight);
	free (pRGB);
	if (nResult != 0)
	{
		return -1;
	}

	unsigned long long ullMillis = sys_now_millis () - ullStart;
	printf ("Saved the screen (%lux%lu, %lu bytes sent) to %s in %llu.%02llu s", Screen.ulWidth, Screen.ulHeight,
	        Screen.ulSize, pFileName, ullMillis / 1000, ullMillis % 1000 / 10);
	if (pLink->bVerbose)
	{
		printf (" CRC-32 0x%08lX", Screen.ulCRC32);		/* the same form as the lines of the SD card operations */
	}
	printf ("\n");
	fflush (stdout);

	return 0;
}
