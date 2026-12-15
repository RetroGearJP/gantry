/*
 * mbox.c - The mailbox of the VideoCore (property interface)
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "mbox.h"
#include "board.h"
#include "io.h"

#define MAILBOX0_READ			(MAILBOX_BASE + 0x00)
#define MAILBOX0_STATUS			(MAILBOX_BASE + 0x18)
#define MAILBOX1_WRITE			(MAILBOX_BASE + 0x20)
#define MAILBOX1_STATUS			(MAILBOX_BASE + 0x38)
	#define MAILBOX_STATUS_EMPTY	0x40000000
	#define MAILBOX_STATUS_FULL		0x80000000

#define CHANNEL_PROPERTIES		8

#define TAG_GET_CLOCK_RATE			0x00030002
#define TAG_GET_MAX_CLOCK_RATE		0x00030004
#define TAG_GET_CLOCK_RATE_MEASURED	0x00030047
#define TAG_GET_COMMAND_LINE		0x00050001

static u32 s_nPending;				/* the value that mbox_begin () wrote; 0 when its answer has been received (or if
									 * there was no request) */

/* Write a request to the mailbox and return the value written. The caller aligns the buffer to 16 bytes (aligned
 * (16)). Both the stack and static variables are below 1 GB, so adding GPU_MEM_BASE gives the bus address */
static u32 write_request (volatile u32 *pBuffer)
{
	u32 nRequest = (u32) (uptr) pBuffer | GPU_MEM_BASE | CHANNEL_PROPERTIES;

	data_barrier ();					/* so that what was written to the buffer arrives before the request */
	write32 (MAILBOX1_WRITE, nRequest);

	return nRequest;
}

/* Read one answer that has arrived. Returns 0 if it is the answer to the request of mbox_begin (), which is then
 * marked as received, and also 0 for answers on other channels; returns 1 otherwise (the answer that mbox_call () is
 * waiting for) */
static int read_answer (void)
{
	u32 nAnswer = read32 (MAILBOX0_READ);
	data_barrier ();					/* so that the buffer read after this contains the answer */
	if (nAnswer == s_nPending)
	{
		s_nPending = 0;

		return 0;
	}

	return (nAnswer & 0xF) == CHANNEL_PROPERTIES;
}

static void mbox_call (volatile u32 *pBuffer)
{
	while (read32 (MAILBOX1_STATUS) & MAILBOX_STATUS_FULL)
	{
		/* wait */
	}

	write_request (pBuffer);

	do
	{
		while (read32 (MAILBOX0_STATUS) & MAILBOX_STATUS_EMPTY)
		{
			/* wait */
		}
	}
	while (!read_answer ());
}

int mbox_begin (volatile u32 *pBuffer)
{
	if (s_nPending != 0 || (read32 (MAILBOX1_STATUS) & MAILBOX_STATUS_FULL))
	{
		return -1;
	}

	s_nPending = write_request (pBuffer);

	return 0;
}

int mbox_poll (void)
{
	if (s_nPending != 0 && !(read32 (MAILBOX0_STATUS) & MAILBOX_STATUS_EMPTY))
	{
		read_answer ();
	}

	return s_nPending == 0;
}

void mbox_finish (void)
{
	while (!mbox_poll ())
	{
		/* wait */
	}
}

int mbox_property (volatile u32 *pBuffer)
{
	mbox_call (pBuffer);

	return pBuffer[1] == MBOX_RESPONSE_OK ? 0 : -1;
}

int mbox_query_tag (u32 nTag, u32 *pValues, unsigned nRequestWords, unsigned nAnswerWords)
{
	if (nRequestWords > 2 || nAnswerWords == 0 || nAnswerWords > 2)
	{
		return -1;
	}

	volatile u32 Buffer[8] __attribute__ ((aligned (16))) =
	{
		sizeof Buffer,
		MBOX_REQUEST,
		nTag,
		2 * 4,						/* size of the value buffer */
		nRequestWords * 4,			/* size of the request */
		0, 0,						/* value */
		MBOX_TAG_END
	};

	for (unsigned i = 0; i < nRequestWords; i++)
	{
		Buffer[5 + i] = pValues[i];
	}

	if (   mbox_property (Buffer) != 0
	    || !(Buffer[4] & MBOX_TAG_RESPONSE))
	{
		return -1;
	}

	for (unsigned i = 0; i < nAnswerWords; i++)
	{
		pValues[i] = Buffer[5 + i];
	}

	return 0;
}

int mbox_get_tag (u32 nTag, u32 *pValues, unsigned nWords)
{
	return mbox_query_tag (nTag, pValues, 0, nWords);
}

int mbox_get_command_line (char *pBuffer, unsigned nSize)
{
	if (nSize == 0)
	{
		return -1;
	}

	volatile u32 Buffer[5 + MBOX_COMMAND_LINE_SIZE / 4 + 1] __attribute__ ((aligned (16)));
	Buffer[0] = sizeof Buffer;
	Buffer[1] = MBOX_REQUEST;
	Buffer[2] = TAG_GET_COMMAND_LINE;
	Buffer[3] = MBOX_COMMAND_LINE_SIZE;		/* size of the value buffer */
	Buffer[4] = 0;							/* size of the request */
	Buffer[5 + MBOX_COMMAND_LINE_SIZE / 4] = MBOX_TAG_END;

	if (   mbox_property (Buffer) != 0
	    || !(Buffer[4] & MBOX_TAG_RESPONSE))
	{
		return -1;
	}

	unsigned nLength = Buffer[4] & ~MBOX_TAG_RESPONSE;	/* length of the answer (bytes) */
	if (nLength > MBOX_COMMAND_LINE_SIZE)
	{
		nLength = MBOX_COMMAND_LINE_SIZE;
	}
	if (nLength > nSize - 1)
	{
		nLength = nSize - 1;
	}

	const volatile u8 *pString = (const volatile u8 *) &Buffer[5];
	for (unsigned i = 0; i < nLength; i++)
	{
		pBuffer[i] = (char) pString[i];
	}
	pBuffer[nLength] = '\0';

	return 0;
}

static unsigned query_clock (u32 nTag, unsigned nClockID)
{
	u32 Values[2] = {nClockID, 0};			/* clock number, frequency */
	if (mbox_query_tag (nTag, Values, 1, 2) != 0)
	{
		return 0;
	}

	return Values[1];
}

unsigned mbox_get_clock_rate (unsigned nClockID)
{
	/* With newer firmware on the RPi 1, it does not work without a short wait (from a comment in the original
	 * bootloader) */
	spin (100000);

	unsigned nRate = query_clock (TAG_GET_CLOCK_RATE_MEASURED, nClockID);
	if (nRate == 0)
	{
		nRate = query_clock (TAG_GET_CLOCK_RATE, nClockID);
	}

	return nRate;
}

unsigned mbox_get_max_clock_rate (unsigned nClockID)
{
	return query_clock (TAG_GET_MAX_CLOCK_RATE, nClockID);
}
