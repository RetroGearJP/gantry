/*
 * loader.c - The requesting side of the connection to the bootloader. See loader.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "loader.h"
#include "error.h"
#include "crc32.h"
#include "msg.h"
#include <stdio.h>
#include <string.h>

#define RESTART_INTERVAL_MS		100		/* how often the restart signal is sent */
#define WAIT_NOTE_MS			1000	/* after this, "Waiting for device ..." is shown */
#define WAIT_NOTE				"Waiting for device ... "

/* Confirming a new speed (sending BAUD_CONFIRM_TOKEN of protocol.h). The bootloader waits 1 second */
#define BAUD_REPLY_TIMEOUT_MS	1000	/* wait for "#BAUD:ok" to 'B' */
#define BAUD_CONFIRM_INTERVAL_MS		50
#define BAUD_CONFIRM_TRIES		10

/* All confirmations are sent before the bootloader goes back to the previous speed */
_Static_assert (BAUD_CONFIRM_TRIES * BAUD_CONFIRM_INTERVAL_MS < BAUD_CONFIRM_TIMEOUT_MS,
                "the baud confirmation must end before the bootloader gives up");

#define REPLY_TIMEOUT_MS		2000	/* wait for "#EOF:ok", "#GO:", "#VERBOSE:ok" and "#ECHO:ok" (goes on as soon
										 * as it arrives) */
#define ECHO_GAP_MS				1000	/* give up the data sent back for 'E' if nothing arrives for this long */

/* Restart */

TLinkResult loader_restart (TLink *pLink, unsigned nTimeoutMillis)
{
	static char s_Signal[RESTART_FLUSH_COUNT + 1];
	memset (s_Signal, RESTART_FLUSH, RESTART_FLUSH_COUNT);
	s_Signal[RESTART_FLUSH_COUNT] = CMD_RESTART;

	link_clear (pLink);

	TLinkResult Result;
	int bNoteShown = 0;
	unsigned long long ullStart = sys_now_millis ();
	for (;;)
	{
		if (serial_write (pLink->pSerial, s_Signal, sizeof s_Signal) != 0)
		{
			Result = LINK_FAILED;
			break;
		}

		serial_drain (pLink->pSerial);

		Result = link_wait_banner (pLink, RESTART_INTERVAL_MS, 1);
		if (Result != LINK_TIMEOUT)
		{
			break;
		}

		unsigned long long ullWaited = sys_now_millis () - ullStart;
		if (!bNoteShown && ullWaited >= WAIT_NOTE_MS)
		{
			msg_progress (WAIT_NOTE);
			bNoteShown = 1;
		}

		if (ullWaited >= nTimeoutMillis)
		{
			break;				/* Result is LINK_TIMEOUT */
		}
	}

	if (bNoteShown)
	{
		msg_progress_clear ();
	}

	return Result;
}

int loader_can_restart_from (unsigned nBaud, unsigned nBootBaud)
{
	return (unsigned long long) nBaud * 4 > (unsigned long long) nBootBaud * 5;
}

void loader_report_incompatible (const TLink *pLink, const char *pWhat)
{
	const char *pVersion = pLink->Version;		/* empty if the ready mark has none */
	msg_error ("%s%s gantry (%s) does not work with %s%s (protocol %s and %s)\n", pWhat ? pWhat : "",
	           pWhat ? ": this" : "This", GANTRY_VERSION, pVersion[0] ? "bootloader " : "this bootloader", pVersion, PROTOCOL_VERSION,
	           pLink->Protocol);

	/*
	 * How to fix it. This gantry cannot talk to the bootloader, so replacing the bootloader on the SD card takes the SD
	 * card inserted in the PC, or a gantry of the same version as the bootloader
	 */
	msg_error ("Copy the kernel*.img of %s to the SD card on a PC, or use %s%s\n", GANTRY_VERSION,
	           pVersion[0] ? "gantry " : "the gantry that came with the bootloader", pVersion);
}

/* Commands */

/*
 * --verbose: before the first command after a ready mark, send 'V' and wait for "#VERBOSE:ok" (the bootloader writes
 * the verbose log to the log on the screen until the next ready mark). It is not sent right after the ready mark: if it
 * were also sent after the last ready mark of a run, the verbose log would go on until the start of the next run of
 * gantry (the break and the restart signal). Returns LINK_OK if it is not the time to send it. Prints nothing
 */
static TLinkResult ask_details (TLink *pLink)
{
	if (!pLink->bDetailsDue)
	{
		return LINK_OK;
	}
	pLink->bDetailsDue = 0;

	static const char cCommand = CMD_VERBOSE;
	if (serial_write (pLink->pSerial, &cCommand, 1) != 0)
	{
		return LINK_FAILED;
	}

	serial_drain (pLink->pSerial);

	return link_wait_reply (pLink, "#VERBOSE:ok", REPLY_TIMEOUT_MS, NULL, 0);
}

/* Call ask_details (), and if there is no answer or it is rejected, print that and return -1. Returns 0 on success,
 * or if it is not the time to send it */
static int ask_details_if_due (TLink *pLink)
{
	switch (ask_details (pLink))
	{
	case LINK_OK:
		return 0;

	case LINK_REJECTED:
		msg_error ("--verbose: the bootloader refused it: %s\n", error_describe (pLink->ErrorName));
		return -1;

	case LINK_TIMEOUT:
		msg_error ("--verbose: no answer from the bootloader\n");
		return -1;

	default:
		return -1;
	}
}

int loader_send (TLink *pLink, char cCommand, const char *pArgument)
{
	/* 'R' only restarts (the verbose log is requested after the ready mark that follows) */
	if (cCommand != CMD_RESTART && ask_details_if_due (pLink) != 0)
	{
		return -1;
	}

	link_clear (pLink);

	if (serial_write (pLink->pSerial, &cCommand, 1) != 0)
	{
		return -1;
	}

	if (   pArgument
	    && (   serial_write (pLink->pSerial, pArgument, strlen (pArgument)) != 0
	        || serial_write (pLink->pSerial, "\n", 1) != 0))
	{
		return -1;
	}

	serial_drain (pLink->pSerial);

	return 0;
}

/* Send the command character, a decimal number and '\n' ('B', 'K', 'Z', 'E'; what was collected is not discarded).
 * Returns 0 on success */
static int send_number (TLink *pLink, char cCommand, unsigned long ulValue)
{
	if (ask_details_if_due (pLink) != 0)
	{
		return -1;
	}

	char Command[24];
	snprintf (Command, sizeof Command, "%c%lu\n", cCommand, ulValue);

	return serial_write (pLink->pSerial, Command, strlen (Command));
}

/* Wait for the pOk line and store the "0x<hex>" after it in *pulCRC32 (LINK_REJECTED if there is none) */
static TLinkResult wait_crc_reply (TLink *pLink, const char *pOk, unsigned long *pulCRC32)
{
	char CRC[32];
	TLinkResult Result = link_wait_reply (pLink, pOk, REPLY_TIMEOUT_MS, CRC, sizeof CRC);
	if (Result == LINK_OK && crc32_parse (CRC, pulCRC32) != 0)
	{
		snprintf (pLink->ErrorName, sizeof pLink->ErrorName, "no CRC-32 in the reply");
		Result = LINK_REJECTED;
	}

	return Result;
}

/* Speed */

/* Send the confirmation on the port, already set to the new speed, and wait for the ready mark. Returns LINK_TIMEOUT
 * if it does not arrive */
static TLinkResult confirm_baud (TLink *pLink)
{
	for (unsigned i = 0; i < BAUD_CONFIRM_TRIES; i++)
	{
		if (serial_write (pLink->pSerial, BAUD_CONFIRM_TOKEN, strlen (BAUD_CONFIRM_TOKEN)) != 0)
		{
			return LINK_FAILED;
		}

		serial_drain (pLink->pSerial);

		TLinkResult Result = link_wait_banner (pLink, BAUD_CONFIRM_INTERVAL_MS, 0);
		if (Result != LINK_TIMEOUT)
		{
			return Result;
		}
	}

	return LINK_TIMEOUT;
}

TSwitchResult loader_switch_baud (TLink *pLink, char cCommand, unsigned nBaud)
{
	unsigned nOldBaud = pLink->nBaud;
	if (send_number (pLink, cCommand, nBaud) != 0)
	{
		return SWITCH_FAILED;
	}

	serial_drain (pLink->pSerial);

	switch (link_wait_reply (pLink, "#BAUD:ok", BAUD_REPLY_TIMEOUT_MS, NULL, 0))
	{
	case LINK_OK:
		break;

	case LINK_REJECTED:
		/* Anything other than "#ERR:baud" is an error state from before 'B' */
		return strcmp (pLink->ErrorName, "baud") == 0 ? SWITCH_REFUSED : SWITCH_NO_ANSWER;

	case LINK_TIMEOUT:
		return SWITCH_NO_ANSWER;

	default:
		return SWITCH_FAILED;
	}

	/*
	 * The bootloader switches after it has finished sending "#BAUD:ok\r\n". The rest is discarded. If the port refuses
	 * a speed that was checked before (link_set_baud () prints it), wait at the previous speed without sending the
	 * confirmation (the bootloader does not get it, and goes back after 1 second)
	 */
	TLinkResult Result = LINK_TIMEOUT;
	if (link_set_baud (pLink, nBaud) == 0)
	{
		Result = confirm_baud (pLink);
	}

	switch (Result)
	{
	case LINK_OK:
		return SWITCH_OK;

	case LINK_INCOMPATIBLE:
		return SWITCH_INCOMPATIBLE;

	case LINK_TIMEOUT:
		return link_set_baud (pLink, nOldBaud) == 0 ? SWITCH_NO_CONFIRM : SWITCH_FAILED;

	default:
		return SWITCH_FAILED;
	}
}

/* Transfer and start */

/* The size of a packet (how much is sent between checks for an error response). nBaud is the sending speed */
static size_t packet_size (unsigned nBaud)
{
#ifndef __APPLE__
	/* 0.1 seconds of data (10 bits per byte), to notice an error early. At a speed below 100, still send 1 byte
	 * (with 0, it would never finish) */
	return nBaud >= 100 ? nBaud / 100 : 1;
#else
	/* Large writes are said to fail at times on macOS (from a comment in cflashy of Circle), so keep it small. Not
	 * tested on macOS */
	(void) nBaud;

	return 32;
#endif
}

/* Send ulSize bytes of pData in packets. Between packets it checks for "#ERR:", and shows "Uploading <pProgressName>
 * ... N%" if pProgressName is not NULL (cleared at the end). Returns LINK_OK if all was sent */
static TLinkResult send_packets (TLink *pLink, const unsigned char *pData, size_t ulSize, const char *pProgressName)
{
	size_t ulPacketSize = packet_size (pLink->nBaud);
	TLinkResult Result = LINK_OK;
	size_t ulSent = 0;
	while (ulSent < ulSize)
	{
		/* Did the previous packet cause an error? */
		Result = link_check_error (pLink);
		if (Result != LINK_OK)
		{
			break;
		}

		if (pProgressName)
		{
			msg_progress_percent ("Uploading", pProgressName, ulSent, ulSize);
		}

		size_t ulPacket = ulSize - ulSent < ulPacketSize ? ulSize - ulSent : ulPacketSize;
		if (serial_write (pLink->pSerial, pData + ulSent, ulPacket) != 0)
		{
			Result = LINK_FAILED;
			break;
		}

		serial_drain (pLink->pSerial);

		ulSent += ulPacket;
	}

	if (pProgressName)
	{
		msg_progress_clear ();
	}

	return Result;
}

/* Make the name line of 'Z' (including '\n') from pName in pLine. Characters that are not printable ASCII are
 * replaced with '?', and the name is cut at TRANSFER_NAME_MAX characters */
static void make_name_line (char *pLine, const char *pName)
{
	size_t i = 0;
	for (; i < TRANSFER_NAME_MAX && pName[i] != '\0'; i++)
	{
		pLine[i] = text_char_is_printable (pName[i]) ? pName[i] : '?';
	}
	pLine[i++] = '\n';
	pLine[i] = '\0';
}

TLinkResult loader_upload (TLink *pLink, const TRecords *pRecords, const char *pName, unsigned long *pulCRC32)
{
	char Name[TRANSFER_NAME_MAX + 2];
	make_name_line (Name, pName);

	if (   send_number (pLink, CMD_SIZE, (unsigned long) pRecords->ulSize) != 0
	    || serial_write (pLink->pSerial, Name, strlen (Name)) != 0)
	{
		return LINK_FAILED;
	}

	TLinkResult Result = send_packets (pLink, pRecords->pData, pRecords->ulSize, pName);

	/* An error in the last packet is first seen here */
	return Result == LINK_OK ? wait_crc_reply (pLink, "#EOF:ok", pulCRC32) : Result;
}

TLinkResult loader_go (TLink *pLink)
{
	if (loader_send (pLink, CMD_JUMP, NULL) != 0)
	{
		return LINK_FAILED;
	}

	/* If there was a receive error before 'J', the bootloader returns "#ERR:<name>" and does not start the kernel */
	return link_wait_reply (pLink, "#GO:", REPLY_TIMEOUT_MS, NULL, 0);
}

TLinkResult loader_echo (TLink *pLink, const unsigned char *pData, size_t ulSize, unsigned char *pBack,
                         unsigned long *pulCRC32)
{
	/* With --verbose, 'V' is the first thing sent at the speed being checked, so its error is returned as a failure
	 * of the check */
	TLinkResult Result = ask_details (pLink);
	if (Result != LINK_OK)
	{
		return Result;
	}

	if (send_number (pLink, CMD_ECHO, (unsigned long) ulSize) != 0)
	{
		return LINK_FAILED;
	}

	/* An error in the last packet arrives instead of "#ECHO:ok" */
	Result = send_packets (pLink, pData, ulSize, NULL);
	if (Result == LINK_OK)
	{
		Result = wait_crc_reply (pLink, "#ECHO:ok", pulCRC32);
	}

	return Result == LINK_OK ? link_read_raw (pLink, pBack, ulSize, ECHO_GAP_MS, NULL) : Result;
}
