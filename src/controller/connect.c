/*
 * connect.c - Connecting to the bootloader. See connect.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "connect.h"
#include "protocol.h"
#include "loader.h"
#include "text.h"
#include "msg.h"
#include <stdio.h>

#define LOADER_TIMEOUT_MS	15000	/* wait for the ready mark (longer than MAX_LOADER_DELAY_MS, the maximum of
									 * loaderdelay) */
#define RESET_MS			100		/* how long --reset asserts DTR or RTS */

_Static_assert (MAX_LOADER_DELAY_MS < LOADER_TIMEOUT_MS, "the longest loaderdelay must end before gantry gives up");

int connect_reset (TSerial *pSerial, TSerialLine Line)
{
	msg_progress ("Resetting device ... ");

	if (serial_set_line (pSerial, Line, 1) != 0)
	{
		return -1;
	}

	sys_sleep_millis (RESET_MS);

	if (serial_set_line (pSerial, Line, 0) != 0)
	{
		return -1;
	}

	serial_purge_input (pSerial);

	msg_progress_clear ();

	return 0;
}

/* What to try first if the ready mark does not come (the line after the error) */
static const char *no_answer_hint (const TOptions *pOptions)
{
	if (pOptions->nBootBaud != DEFAULT_BOOT_BAUD)
	{
		return "--bootbaud must be the start speed of the bootloader (normally " TEXT_OF_VALUE (DEFAULT_BOOT_BAUD) ")";
	}

	/*
	 * Cases that a reset can recover from: the kernel that was sent last is still running; an earlier gantry was stopped
	 * in the middle, and the bootloader is still sending the rest (the contents of an SD card file, for example); or the
	 * bootloader is waiting at a slow --xferbaud of an earlier gantry (see the warning about --xferbaud in options.c)
	 */
	if (!pOptions->bReset)
	{
		return "A kernel may still be running: turn the Pi off and on (or use --reset), and try again";
	}

	/* gantry cannot tell which line is wired to the RUN pin */
	return pOptions->ResetLine == SERIAL_RTS
	       ? "If the Pi was not reset, check the wire from RTS to its RUN pin (for DTR, use --reset:dtr)"
	       : "If the Pi was not reset, check the wire from DTR to its RUN pin (for RTS, use --reset:rts)";
}

/* Wait for the ready mark at the start speed. bAfterSwitch is 1 after an attempt to switch to the transfer speed.
 * Returns 0 on success */
static int wait_for_loader (TLink *pLink, const TOptions *pOptions, int bAfterSwitch)
{
	switch (loader_restart (pLink, LOADER_TIMEOUT_MS))
	{
	case LINK_OK:
		return 0;

	case LINK_TIMEOUT:
		if (bAfterSwitch)
		{
			/* The ready mark was received once, so --bootbaud is right */
			msg_error ("No answer from the bootloader at %u baud after trying to switch to %u baud\n",
			           pOptions->nBootBaud, pOptions->nXferBaud);
			return -1;
		}

		msg_error ("No answer from the bootloader at %u baud\n", pOptions->nBootBaud);
		msg_error ("%s\n", no_answer_hint (pOptions));
		msg_error ("For more to check, see docs/troubleshooting.md\n");
		return -1;

	case LINK_INCOMPATIBLE:
		loader_report_incompatible (pLink, NULL);
		return -1;

	default:
		return -1;
	}
}

/*
 * Switch the bootloader and the port from the start speed to the transfer speed. Returns 1 if they switched, 0 with the
 * reason in pReason if they could not, and -1 if it cannot go on (already printed)
 */
static int try_xfer_baud (TLink *pLink, const TOptions *pOptions, char *pReason, size_t ulReasonSize)
{
	unsigned nXferBaud = pOptions->nXferBaud;

	/* If the PC turns out not to support the speed after the bootloader has switched, there is no way back */
	if (serial_check_baud (pLink->pSerial, nXferBaud) != 0)
	{
		snprintf (pReason, ulReasonSize, "this PC or adapter cannot use this speed");
		return 0;
	}

	TSwitchResult Result = loader_switch_baud (pLink, CMD_BAUD, nXferBaud);
	if (Result == SWITCH_NO_ANSWER)
	{
		/* The bootloader was waiting for a restart after an error, or 'B' crossed with the restart signal */
		if (wait_for_loader (pLink, pOptions, 1) != 0)
		{
			return -1;
		}

		Result = loader_switch_baud (pLink, CMD_BAUD, nXferBaud);
	}

	switch (Result)
	{
	case SWITCH_OK:
		return 1;

	case SWITCH_NO_ANSWER:
		snprintf (pReason, ulReasonSize, "the bootloader did not answer the switch");
		return 0;

	case SWITCH_REFUSED:
		snprintf (pReason, ulReasonSize, "the bootloader refused this speed (" LOADER_BAUD_REFUSED_WHY ")");
		return 0;

	case SWITCH_NO_CONFIRM:
		snprintf (pReason, ulReasonSize, "no answer at this speed");
		return 0;

	case SWITCH_INCOMPATIBLE:
		loader_report_incompatible (pLink, NULL);
		return -1;

	default:
		return -1;
	}
}

/* Switch to the transfer speed. If it cannot, print a warning and receive the ready mark again at the start speed.
 * Returns 0 on success */
static int switch_to_xfer_baud (TLink *pLink, const TOptions *pOptions)
{
	char Reason[200];
	int nSwitched = try_xfer_baud (pLink, pOptions, Reason, sizeof Reason);
	if (nSwitched < 0)
	{
		return -1;
	}

	if (nSwitched == 0)
	{
		msg_error ("Warning: transferring at %u baud instead of %u: %s\n", pOptions->nBootBaud, pOptions->nXferBaud,
		           Reason);
		return wait_for_loader (pLink, pOptions, 1);
	}

	/* With --verbose, the same line has arrived in the log of the bootloader */
	if (!pOptions->bVerbose)
	{
		printf ("Switched to %u baud\n", pOptions->nXferBaud);
		fflush (stdout);
	}

	return 0;
}

int connect_loader (TLink *pLink, TSerial *pSerial, const TOptions *pOptions)
{
	if (pOptions->bReset && connect_reset (pSerial, pOptions->ResetLine) != 0)
	{
		return -1;
	}

	link_init (pLink, pSerial, pOptions->nBootBaud, pOptions->bVerbose);

	if (wait_for_loader (pLink, pOptions, 0) != 0)
	{
		return -1;
	}

	printf ("Bootloader %s (protocol %s) at %u baud\n", pLink->Version[0] ? pLink->Version : "unknown",
	        pLink->Protocol, pOptions->nBootBaud);
	fflush (stdout);

	return pOptions->nXferBaud == pOptions->nBootBaud ? 0 : switch_to_xfer_baud (pLink, pOptions);
}
