/*
 * capture.c - Compresses the screen (the framebuffer) and sends it over the UART. See capture.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "capture.h"
#include "io.h"
#include "fb.h"
#include "screen.h"
#include "uart.h"
#include "crc32.h"

/*
 * Where the compressed rows go: they are sent, or only their size and CRC are counted. It is placed on the stack of
 * capture_send () (the previous row takes about 4 KB and is needed only for 'S', so this does not use .bss inside
 * LOADER_MAX_SIZE)
 */
typedef struct
{
	int			bSend;
	unsigned	nBytes;
	u32			nCRC;	/* running value (when bSend is 0) */
	u32			Previous[(FB_MAX_WIDTH + 1) / 2];	/* the previous row (2 pixels per word; the left one in the lower
													 * 16 bits) */
}
TCaptureOutput;

static void output (TCaptureOutput *pOutput, const u8 *pData, unsigned nLength)
{
	if (pOutput->bSend)
	{
		for (unsigned i = 0; i < nLength; i++)
		{
			uart_putc ((char) pData[i]);
		}
	}
	else
	{
		pOutput->nCRC = crc32_update (pOutput->nCRC, pData, nLength);
	}

	pOutput->nBytes += nLength;
}

/* Pixel x of the previous row */
static unsigned pixel (const TCaptureOutput *pOutput, unsigned x)
{
	return pOutput->Previous[x / 2] >> (x % 2 * 16) & 0xFFFF;
}

/* Output the previous row (pOutput->Previous) as a list of runs */
static void output_runs (TCaptureOutput *pOutput, unsigned nWidth)
{
	u8 uchTag = CAPTURE_ROW_RUNS;
	output (pOutput, &uchTag, 1);

	for (unsigned x = 0; x < nWidth; )
	{
		unsigned nPixel = pixel (pOutput, x);
		unsigned nRun = 1;
		while (x + nRun < nWidth && nRun < CAPTURE_RUN_MAX && pixel (pOutput, x + nRun) == nPixel)
		{
			nRun++;
		}

		u8 Run[3] = {(u8) (nRun - 1), (u8) nPixel, (u8) (nPixel >> 8)};
		output (pOutput, Run, sizeof Run);
		x += nRun;
	}
}

/* Output all the rows of the screen */
static void output_screen (TCaptureOutput *pOutput)
{
	unsigned nWidth = fb_width ();
	unsigned nWords = (nWidth + 1) / 2;

	for (unsigned y = 0; y < fb_height (); y++)
	{
		/* Compare with the previous row while reading, and copy the words that differ to Previous (at the end,
		 * Previous is this row) */
		const volatile u32 *pRow = fb_row (y);
		int bSame = y > 0;
		for (unsigned i = 0; i < nWords; i++)
		{
			u32 nWord = pRow[i];
			if (nWord != pOutput->Previous[i])
			{
				pOutput->Previous[i] = nWord;
				bSame = 0;
			}
		}

		if (bSame)
		{
			u8 uchTag = CAPTURE_ROW_REPEAT;
			output (pOutput, &uchTag, 1);
		}
		else
		{
			output_runs (pOutput, nWidth);
		}
	}
}

int capture_send (void)
{
	if (!screen_is_active ())
	{
		return -1;
	}

	screen_before_capture ();

	/* The previous row needs no initial value, because the first row rewrites all of it */
	TCaptureOutput Output;
	Output.bSend = 0;
	Output.nBytes = 0;
	Output.nCRC = CRC32_INITIAL;
	output_screen (&Output);

	screen_reply ("#SCREEN:");
	uart_put_dec (fb_width ());
	uart_putc (' ');
	uart_put_dec (fb_height ());
	uart_putc (' ');
	uart_put_dec (Output.nBytes);
	uart_putc (' ');
	uart_put_crc (~Output.nCRC);
	uart_puts ("\r\n");

	Output.bSend = 1;
	Output.nBytes = 0;
	output_screen (&Output);
	uart_flush ();

	return 0;
}
