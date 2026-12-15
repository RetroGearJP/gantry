/*
 * baudscan.c - --baudscan. See baudscan.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "baudscan.h"
#include "protocol.h"
#include "loader.h"
#include "error.h"
#include "crc32.h"
#include "msg.h"
#include "sys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BANNER_TIMEOUT_MS	5000	/* wait for the ready mark at --bootbaud after trying a speed */
#define ECHO_DIVISOR		40		/* at each speed, 1/40 of the speed is sent, in bytes (0.25 seconds of data, 10
									 * bits per byte) */
#define ECHO_MIN_SIZE		4096
#define ECHO_LIMIT			(BAUDSCAN_MAX_BAUD / ECHO_DIVISOR)	/* amount sent at the fastest speed */

_Static_assert (ECHO_LIMIT <= ECHO_MAX_SIZE, "the echo at BAUDSCAN_MAX_BAUD must fit in ECHO_MAX_SIZE");

/* The speeds to try (commonly used ones above 115200 that have a constant in the termios of Linux) */
static const unsigned Speeds[] =
{
	230400, 460800, 500000, 576000, 921600, 1000000, 1152000, 1500000, 2000000, 2500000, BAUDSCAN_MAX_BAUD
};

#define SPEED_COUNT	(sizeof Speeds / sizeof Speeds[0])

/* Used during the check */
typedef struct
{
	TLink			*pLink;
	unsigned		nBootBaud;		/* the speed to go back to after trying each speed */
	unsigned char	*pData;			/* data to send (ECHO_LIMIT bytes) */
	unsigned char	*pBack;			/* data sent back */
	char			Reason[200];	/* why it does not work (TRY_NOT_OK) */
}
TScan;

/* The result for one speed */
typedef enum
{
	TRY_OK,
	TRY_NOT_OK,				/* does not work (the reason is in Reason of TScan) */
	TRY_FAILED				/* cannot go on (already printed) */
}
TTryResult;

/* The data to try (pseudorandom, with every value from 0x00 to 0xFF, including the 0x80 and 'R' of the restart
 * signal) */
static void fill_pattern (unsigned char *pData, size_t ulSize)
{
	unsigned long ulState = 1;
	for (size_t i = 0; i < ulSize; i++)
	{
		ulState = (ulState * 1103515245UL + 12345UL) & 0x7FFFFFFFUL;
		pData[i] = (unsigned char) (ulState >> 16);
	}
}

/* Store the reason pReason, with pDetail appended, and return TRY_NOT_OK */
static TTryResult not_ok (TScan *pScan, const char *pReason, const char *pDetail)
{
	snprintf (pScan->Reason, sizeof pScan->Reason, "%s%s", pReason, pDetail);

	return TRY_NOT_OK;
}

/* Set the port back to the start speed, send the restart signal and wait for the ready mark (to a bootloader waiting
 * at a higher speed, the signal looks like a break, and it goes back to the start speed). Returns 0 on success */
static int back_to_boot_baud (const TScan *pScan, unsigned nTriedBaud)
{
	if (link_set_baud (pScan->pLink, pScan->nBootBaud) != 0)
	{
		return -1;
	}

	switch (loader_restart (pScan->pLink, BANNER_TIMEOUT_MS))
	{
	case LINK_OK:
		return 0;

	case LINK_INCOMPATIBLE:
		loader_report_incompatible (pScan->pLink, NULL);
		return -1;

	case LINK_TIMEOUT:
		msg_error ("Lost the bootloader after trying %u baud (no answer at %u baud)\n", nTriedBaud,
		           pScan->nBootBaud);
		return -1;

	default:
		return -1;
	}
}

/* At the speed nBaud, already switched to, send data and have it sent back, and compare both directions */
static TTryResult try_echo (TScan *pScan, unsigned nBaud)
{
	size_t ulSize = nBaud / ECHO_DIVISOR < ECHO_MIN_SIZE ? ECHO_MIN_SIZE : nBaud / ECHO_DIVISOR;
	unsigned long ulCRC32 = 0;
	switch (loader_echo (pScan->pLink, pScan->pData, ulSize, pScan->pBack, &ulCRC32))
	{
	case LINK_OK:
		break;

	case LINK_REJECTED:
		return not_ok (pScan, "the test data was damaged on the way to the Pi: ",
		               error_describe (pScan->pLink->ErrorName));

	case LINK_TIMEOUT:
		return not_ok (pScan, "no answer to the test data (characters lost?)", "");

	default:
		return TRY_FAILED;
	}

	if (ulCRC32 != crc32_compute (pScan->pData, ulSize))
	{
		return not_ok (pScan, "the test data was damaged on the way to the Pi", "");
	}

	if (memcmp (pScan->pBack, pScan->pData, ulSize) != 0)
	{
		return not_ok (pScan, "the test data was damaged on the way back", "");
	}

	return TRY_OK;
}

/* Try the speed nBaud. At the end, the bootloader is waiting at the start speed (except for TRY_FAILED) */
static TTryResult try_speed (TScan *pScan, unsigned nBaud)
{
	TLink *pLink = pScan->pLink;

	/* If the PC turns out not to support the speed after the bootloader has switched, there is no way back */
	if (serial_check_baud (pLink->pSerial, nBaud) != 0)
	{
		return not_ok (pScan, "this PC or adapter cannot use it", "");
	}

	TSwitchResult Switch = loader_switch_baud (pLink, CMD_CHECK_BAUD, nBaud);
	if (Switch == SWITCH_NO_ANSWER)
	{
		/* 'K' crossed with the restart signal */
		if (back_to_boot_baud (pScan, nBaud) != 0)
		{
			return TRY_FAILED;
		}

		Switch = loader_switch_baud (pLink, CMD_CHECK_BAUD, nBaud);
	}

	TTryResult Result;
	switch (Switch)
	{
	case SWITCH_OK:
		Result = try_echo (pScan, nBaud);
		break;

	case SWITCH_REFUSED:
		Result = not_ok (pScan, "the bootloader refused it (" LOADER_BAUD_REFUSED_WHY ")", "");
		break;

	case SWITCH_NO_CONFIRM:
		Result = not_ok (pScan, "no answer after the switch (the adapter may not make this speed)", "");
		break;

	case SWITCH_NO_ANSWER:
		Result = not_ok (pScan, "the bootloader did not answer the switch", "");
		break;

	case SWITCH_INCOMPATIBLE:
		loader_report_incompatible (pLink, NULL);
		return TRY_FAILED;

	default:
		return TRY_FAILED;
	}

	if (Result == TRY_FAILED || back_to_boot_baud (pScan, nBaud) != 0)
	{
		return TRY_FAILED;
	}

	return Result;
}

/* Try the speeds from the slowest to the fastest and print one line of result for each. Stores the fastest speed
 * that passed (0 if none) in *pnFastest. Returns -1 if it cannot go on (already printed) */
static int try_speeds (TScan *pScan, unsigned *pnFastest)
{
	/* Only speeds from which the restart signal can bring the bootloader back to the start speed */
	size_t ulFirst = 0;
	while (ulFirst < SPEED_COUNT - 1 && !loader_can_restart_from (Speeds[ulFirst], pScan->nBootBaud))
	{
		ulFirst++;
	}

	printf ("Trying %u to %u baud: switching, then sending data (0.25 s worth) and having it echoed back\n",
	        Speeds[ulFirst], BAUDSCAN_MAX_BAUD);
	fflush (stdout);

	*pnFastest = 0;
	for (size_t i = ulFirst; i < SPEED_COUNT; i++)
	{
		printf ("  %7u baud: ", Speeds[i]);
		fflush (stdout);

		switch (try_speed (pScan, Speeds[i]))
		{
		case TRY_OK:
			printf ("ok\n");
			*pnFastest = Speeds[i];
			break;

		case TRY_NOT_OK:
			printf ("%s\n", pScan->Reason);
			break;

		default:
			printf ("\n");
			return -1;
		}
		fflush (stdout);
	}

	return 0;
}

int baudscan_run (TLink *pLink, unsigned nBootBaud)
{
	TScan Scan = {pLink, nBootBaud, malloc (ECHO_LIMIT), malloc (ECHO_LIMIT), ""};
	if (!Scan.pData || !Scan.pBack)
	{
		msg_error ("Not enough memory\n");
		free (Scan.pData);
		free (Scan.pBack);
		return -1;
	}
	fill_pattern (Scan.pData, ECHO_LIMIT);

	unsigned nFastest;
	int nResult = try_speeds (&Scan, &nFastest);
	free (Scan.pData);
	free (Scan.pBack);

	/* "0" ends the speed check of the bootloader (failures get their usual lines in the log on the screen again) */
	if (nResult != 0 || loader_send (pLink, CMD_CHECK_BAUD, "0") != 0)
	{
		return -1;
	}

	if (nFastest != 0)
	{
		printf ("Fastest that worked: %u baud (--xferbaud:%u)\n", nFastest, nFastest);
	}
	else
	{
		printf ("No speed worked; transfers stay at %u baud\n", nBootBaud);
	}
	fflush (stdout);

	return 0;
}
