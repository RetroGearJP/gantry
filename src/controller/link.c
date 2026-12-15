/*
 * link.c - The receiving side of the connection to the bootloader. See link.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "link.h"
#include "text.h"
#include "msg.h"
#include <stdio.h>
#include <string.h>

#define BANNER					"#READY:"	/* start of the ready mark */
#define BANNER_TAIL_MS			50			/* longest extra wait for the end of the ready mark line */
#define ERROR_HEAD				"#ERR:"		/* start of an error line */
#define LOG_HEAD				"#LOG:"		/* start of a log line of the bootloader */

#define RX_KEEP					128			/* how much of the end is kept when the buffer becomes full */
#define RX_READ_MIN				256			/* minimum free space for one read (with less, old data is discarded) */

#define PROGRESS_INTERVAL_MS	100			/* how often link_read_raw () shows the progress */

/* What was collected */

/* Read what has arrived and append it (without waiting). Returns the number of bytes read, or -1 on error */
static int rx_collect (TLink *pLink)
{
	if (pLink->ulRxLength > sizeof pLink->Rx - 1 - RX_READ_MIN)
	{
		/* Discard old data. What is searched for (including an "#ERR:" line) is shorter than RX_KEEP */
		memmove (pLink->Rx, pLink->Rx + pLink->ulRxLength - RX_KEEP, RX_KEEP);
		memmove (pLink->RxRaw, pLink->RxRaw + pLink->ulRxLength - RX_KEEP, RX_KEEP);
		pLink->ulRxLength = RX_KEEP;
	}

	char *pFree = pLink->Rx + pLink->ulRxLength;
	int nRead = serial_read (pLink->pSerial, pFree, sizeof pLink->Rx - 1 - pLink->ulRxLength);
	if (nRead <= 0)
	{
		return nRead;
	}

	memcpy (pLink->RxRaw + pLink->ulRxLength, pFree, (size_t) nRead);

	for (int i = 0; i < nRead; i++)
	{
		if (pFree[i] == '\0')
		{
			pFree[i] = '\x01';	/* so that strstr () does not stop in the middle */
		}
	}

	pLink->ulRxLength += (size_t) nRead;
	pLink->Rx[pLink->ulRxLength] = '\0';

	return nRead;
}

/* Read what has arrived, or wait 1 ms if there is nothing. Returns -1 on error */
static int rx_poll (TLink *pLink)
{
	int nRead = rx_collect (pLink);
	if (nRead == 0)
	{
		sys_sleep_millis (1);
	}

	return nRead < 0 ? -1 : 0;
}

/* Remove ulCount characters from ulStart */
static void rx_remove (TLink *pLink, size_t ulStart, size_t ulCount)
{
	memmove (pLink->Rx + ulStart, pLink->Rx + ulStart + ulCount, pLink->ulRxLength - ulStart - ulCount + 1);
	memmove (pLink->RxRaw + ulStart, pLink->RxRaw + ulStart + ulCount, pLink->ulRxLength - ulStart - ulCount);
	pLink->ulRxLength -= ulCount;
}

/* Discard everything before pEnd */
static void rx_consume_to (TLink *pLink, const char *pEnd)
{
	rx_remove (pLink, 0, (size_t) (pEnd - pLink->Rx));
}

void link_clear (TLink *pLink)
{
	pLink->ulRxLength = 0;
	pLink->Rx[0] = '\0';
}

void link_init (TLink *pLink, TSerial *pSerial, unsigned nBaud, int bVerbose)
{
	memset (pLink, 0, sizeof *pLink);
	pLink->pSerial = pSerial;
	pLink->nBaud = nBaud;
	pLink->bVerbose = bVerbose;
	pLink->bShowLog = 1;
}

int link_set_baud (TLink *pLink, unsigned nBaud)
{
	if (serial_set_baud (pLink->pSerial, nBaud) != 0)
	{
		return -1;
	}

	pLink->nBaud = nBaud;
	serial_purge_input (pLink->pSerial);
	link_clear (pLink);

	return 0;
}

/* Log lines */

void link_hold_log (TLink *pLink)
{
	pLink->bHoldLog = 1;
	pLink->ulHeldLogLength = 0;
}

void link_show_held_log (TLink *pLink, int bAll)
{
	size_t ulEnd = pLink->ulHeldLogLength;
	if (!bAll && ulEnd > 0)
	{
		ulEnd--;				/* the '\n' of the last line */
		while (ulEnd > 0 && pLink->HeldLog[ulEnd - 1] != '\n')
		{
			ulEnd--;
		}
	}

	for (size_t ulPos = 0; ulPos < ulEnd; )
	{
		const char *pLine = pLink->HeldLog + ulPos;
		size_t ulLength = (size_t) ((const char *) memchr (pLine, '\n', ulEnd - ulPos) - pLine);
		msg_line (pLine, ulLength);
		ulPos += ulLength + 1;
	}

	if (bAll)
	{
		link_drop_held_log (pLink);
		return;
	}

	/* Move the last line, which is kept, to the start */
	memmove (pLink->HeldLog, pLink->HeldLog + ulEnd, pLink->ulHeldLogLength - ulEnd);
	pLink->ulHeldLogLength -= ulEnd;
}

void link_drop_held_log (TLink *pLink)
{
	pLink->bHoldLog = 0;
	pLink->ulHeldLogLength = 0;
}

/* Print one received log line (not printed unless bShowLog; held during link_hold_log ()) */
static void show_log_line (TLink *pLink, const char *pText, size_t ulLength)
{
	if (!pLink->bShowLog)
	{
		return;
	}

	if (!pLink->bHoldLog || pLink->ulHeldLogLength + ulLength + 1 > sizeof pLink->HeldLog)
	{
		msg_line (pText, ulLength);
		return;
	}

	memcpy (pLink->HeldLog + pLink->ulHeldLogLength, pText, ulLength);
	pLink->ulHeldLogLength += ulLength;
	pLink->HeldLog[pLink->ulHeldLogLength++] = '\n';
}

/* The position of pText in the ulLength characters of pLine (NULL if it is not there) */
static const char *find_in_line (const char *pLine, size_t ulLength, const char *pText)
{
	size_t ulTextLength = strlen (pText);
	for (size_t i = 0; i + ulTextLength <= ulLength; i++)
	{
		if (memcmp (pLine + i, pText, ulTextLength) == 0)
		{
			return pLine + i;
		}
	}

	return NULL;
}

/* 1 if the line is a response that is followed by data */
static int is_data_reply (const char *pLine, size_t ulLength)
{
	static const char *const DataReplies[] = {"#FILE:", "#SCREEN:", "#ECHO:ok"};

	for (size_t i = 0; i < sizeof DataReplies / sizeof DataReplies[0]; i++)
	{
		if (find_in_line (pLine, ulLength, DataReplies[i]))
		{
			return 1;
		}
	}

	return 0;
}

/*
 * Take the log lines "#LOG:<line>" (which the bootloader sends before a response) out of what was collected, and print
 * them to standard output if bShowLog. It goes line by line from the start, and handles only lines that have arrived up
 * to their end. It stops at a response line that is followed by data (what comes after it is data, not lines). If
 * bInOrder, it also stops at a line that is neither empty nor a log line (so that later log lines are not printed
 * before that line is read; the "#ENT:" lines of 'L'). Call it where a response is awaited, before searching
 */
static void take_log_lines (TLink *pLink, int bInOrder)
{
	size_t ulPos = 0;
	while (ulPos < pLink->ulRxLength)
	{
		const char *pLine = pLink->Rx + ulPos;
		size_t ulLength = strcspn (pLine, "\r\n");
		if (pLine[ulLength] == '\0' || is_data_reply (pLine, ulLength))
		{
			return;					/* the end of the line has not arrived yet, or data follows */
		}

		size_t ulEnd = ulLength + (pLine[ulLength] == '\r' && pLine[ulLength + 1] == '\n' ? 2 : 1);
		const char *pLog = find_in_line (pLine, ulLength, LOG_HEAD);
		if (pLog)
		{
			const char *pText = pLog + strlen (LOG_HEAD);
			show_log_line (pLink, pText, (size_t) (pLine + ulLength - pText));
			rx_remove (pLink, ulPos, ulEnd);		/* together with any garbled characters at the start of the line */
		}
		else if (bInOrder && ulLength > 0)
		{
			return;
		}
		else
		{
			ulPos += ulEnd;
		}
	}
}

/* Responses and errors */

/*
 * Find the first "#ERR:<name>" in what was collected and copy the name to ErrorName. If bComplete, only one that has
 * arrived up to the end of its line (CR or LF) counts (so that it waits for the rest when a read ended in the middle of
 * the name). If found, returns the position of "#ERR:" and sets *ppEnd to the position after the name
 */
static const char *find_error (TLink *pLink, int bComplete, const char **ppEnd)
{
	const char *pError = strstr (pLink->Rx, ERROR_HEAD);
	if (!pError)
	{
		return NULL;
	}

	const char *pName = pError + strlen (ERROR_HEAD);
	size_t ulLength = strcspn (pName, "\r\n");
	if (bComplete && pName[ulLength] == '\0')
	{
		return NULL;
	}

	text_copy (pLink->ErrorName, sizeof pLink->ErrorName, pName, ulLength);
	*ppEnd = pName + ulLength;

	return pError;
}

/* If the end of a pOk or "#ERR:" line has not arrived, wait for it. If there is still such a line at the timeout,
 * report it with what has arrived */
TLinkResult link_wait_reply (TLink *pLink, const char *pOk, unsigned nMillis, char *pValue, size_t ulValueSize)
{
	unsigned long long ullStart = sys_now_millis ();
	for (;;)
	{
		int bTimeout = sys_now_millis () - ullStart >= nMillis;

		take_log_lines (pLink, 0);

		const char *pOkAt = strstr (pLink->Rx, pOk);
		const char *pErrorEnd;
		const char *pErrorAt = find_error (pLink, !bTimeout, &pErrorEnd);

		if (pErrorAt && (!pOkAt || pErrorAt < pOkAt))
		{
			rx_consume_to (pLink, pErrorEnd);
			return LINK_REJECTED;
		}

		if (pOkAt)
		{
			const char *pRest = pOkAt + strlen (pOk);
			size_t ulLength = strcspn (pRest, "\r\n");
			if (pRest[ulLength] != '\0' || bTimeout)
			{
				if (pValue)
				{
					text_copy (pValue, ulValueSize, pRest, ulLength);
				}

				rx_consume_to (pLink, pRest + ulLength);
				return LINK_OK;
			}
		}

		if (bTimeout)
		{
			return LINK_TIMEOUT;
		}

		if (rx_poll (pLink) < 0)
		{
			return LINK_FAILED;
		}
	}
}

TLinkResult link_check_error (TLink *pLink)
{
	if (rx_collect (pLink) < 0)
	{
		return LINK_FAILED;
	}

	take_log_lines (pLink, 0);

	const char *pErrorEnd;
	if (!find_error (pLink, 1, &pErrorEnd))
	{
		return LINK_OK;
	}

	rx_consume_to (pLink, pErrorEnd);

	return LINK_REJECTED;
}

/* The ready mark */

/* The ready mark in what was collected: the last one if bLast, otherwise the first (NULL if there is none) */
static const char *find_banner (const TLink *pLink, int bLast)
{
	const char *pBanner = strstr (pLink->Rx, BANNER);
	const char *pNext = pBanner;
	while (bLast && pNext)
	{
		pBanner = pNext;
		pNext = strstr (pNext + 1, BANNER);
	}

	return pBanner;
}

/* Read the ready mark line (from pBanner to before pEnd) into Protocol and Version, and discard everything through
 * that line. Returns LINK_OK if the protocol version matches, LINK_INCOMPATIBLE if not */
static TLinkResult take_banner (TLink *pLink, const char *pBanner, const char *pEnd)
{
	const char *pProtocol = pBanner + strlen (BANNER);
	const char *pSpace = memchr (pProtocol, ' ', (size_t) (pEnd - pProtocol));
	const char *pProtocolEnd = pSpace ? pSpace : pEnd;
	text_copy (pLink->Protocol, sizeof pLink->Protocol, pProtocol, (size_t) (pProtocolEnd - pProtocol));

	const char *pVersion = pSpace ? pSpace + 1 : pEnd;
	text_copy (pLink->Version, sizeof pLink->Version, pVersion, (size_t) (pEnd - pVersion));

	rx_consume_to (pLink, pEnd);

	int bOk = strcmp (pLink->Protocol, PROTOCOL_VERSION) == 0;
	pLink->bDetailsDue = bOk && pLink->bVerbose;

	return bOk ? LINK_OK : LINK_INCOMPATIBLE;
}

TLinkResult link_wait_banner (TLink *pLink, unsigned nMillis, int bLastInWindow)
{
	unsigned long long ullStart = sys_now_millis ();
	unsigned long long ullBannerSeen = 0;		/* when the mark was found (waits up to BANNER_TAIL_MS more for the
												 * end of the line) */
	for (;;)
	{
		unsigned long long ullNow = sys_now_millis ();
		int bWindowOver = ullNow - ullStart >= nMillis;

		take_log_lines (pLink, 0);

		const char *pBanner = find_banner (pLink, bLastInWindow);
		if (pBanner && (!bLastInWindow || bWindowOver))
		{
			const char *pLineEnd = pBanner + strcspn (pBanner, "\r\n");

			if (!ullBannerSeen)
			{
				ullBannerSeen = ullNow;
			}

			if (*pLineEnd != '\0' || ullNow - ullBannerSeen >= BANNER_TAIL_MS)
			{
				if (text_is_printable (pBanner, (size_t) (pLineEnd - pBanner)))
				{
					return take_banner (pLink, pBanner, pLineEnd);
				}

				/*
				 * Discard a mark that is garbled in the middle and keep waiting. Right after a speed switch, the start
				 * of a mark received at the previous speed and the rest of it read at the new speed (garbled) may come
				 * from the serial adapter after the input of the port was discarded (seen after the confirmation of
				 * 1000000 failed in --baudscan). This must not be taken as a different protocol version
				 */
				rx_consume_to (pLink, pLineEnd);
				ullBannerSeen = 0;
				continue;
			}
		}
		else if (!pBanner && bWindowOver)
		{
			return LINK_TIMEOUT;
		}

		if (rx_poll (pLink) < 0)
		{
			return LINK_FAILED;
		}
	}
}

/* Lines and data */

TLinkResult link_read_line (TLink *pLink, char *pLine, size_t ulLineSize, unsigned nMillis)
{
	unsigned long long ullStart = sys_now_millis ();
	for (;;)
	{
		take_log_lines (pLink, 1);

		/* Discard the end of the previous line and empty lines */
		rx_consume_to (pLink, pLink->Rx + strspn (pLink->Rx, "\r\n"));

		size_t ulLength = strcspn (pLink->Rx, "\r\n");
		if (pLink->Rx[ulLength] != '\0')
		{
			size_t ulHead = strlen (ERROR_HEAD);
			int bError = strncmp (pLink->Rx, ERROR_HEAD, ulHead) == 0;
			if (bError)
			{
				text_copy (pLink->ErrorName, sizeof pLink->ErrorName, pLink->Rx + ulHead, ulLength - ulHead);
			}
			else
			{
				text_copy (pLine, ulLineSize, pLink->Rx, ulLength);
			}
			rx_consume_to (pLink, pLink->Rx + ulLength);

			return bError ? LINK_REJECTED : LINK_OK;
		}

		if (sys_now_millis () - ullStart >= nMillis)
		{
			return LINK_TIMEOUT;
		}

		if (rx_poll (pLink) < 0)
		{
			return LINK_FAILED;
		}
	}
}

TLinkResult link_read_raw (TLink *pLink, unsigned char *pBuffer, size_t ulSize, unsigned nGapMillis,
                           const char *pProgressName)
{
	/* Skip the "\r\n" at the end of the response line */
	unsigned long long ullLast = sys_now_millis ();
	while (pLink->ulRxLength < 2)
	{
		if (sys_now_millis () - ullLast >= nGapMillis)
		{
			return LINK_TIMEOUT;
		}

		if (rx_poll (pLink) < 0)
		{
			return LINK_FAILED;
		}
	}

	if (memcmp (pLink->RxRaw, "\r\n", 2) != 0)
	{
		snprintf (pLink->ErrorName, sizeof pLink->ErrorName, "no line end before the data");
		return LINK_REJECTED;
	}

	/* The part that has already arrived and been collected */
	size_t ulDone = pLink->ulRxLength - 2;
	if (ulDone > ulSize)
	{
		ulDone = ulSize;
	}
	memcpy (pBuffer, pLink->RxRaw + 2, ulDone);
	rx_consume_to (pLink, pLink->Rx + 2 + ulDone);

	/* Read the rest directly from the port */
	TLinkResult Result = LINK_OK;
	unsigned long long ullProgress = 0;
	while (ulDone < ulSize && Result == LINK_OK)
	{
		int nRead = serial_read (pLink->pSerial, pBuffer + ulDone, ulSize - ulDone);
		unsigned long long ullNow = sys_now_millis ();
		if (nRead > 0)
		{
			ulDone += (size_t) nRead;
			ullLast = ullNow;

			if (pProgressName && ullNow - ullProgress >= PROGRESS_INTERVAL_MS)
			{
				msg_progress_percent ("Reading", pProgressName, ulDone, ulSize);
				ullProgress = ullNow;
			}
		}
		else if (nRead < 0)
		{
			Result = LINK_FAILED;
		}
		else if (ullNow - ullLast >= nGapMillis)
		{
			Result = LINK_TIMEOUT;
		}
		else
		{
			sys_sleep_millis (1);
		}
	}

	if (pProgressName)
	{
		if (Result == LINK_OK)
		{
			msg_progress_percent ("Reading", pProgressName, ulSize, ulSize);
		}
		msg_progress_clear ();
	}

	return Result;
}
