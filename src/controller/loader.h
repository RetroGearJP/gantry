/*
 * loader.h - The requesting side of the connection to the bootloader: restart, commands, switching the speed,
 * transferring data, starting a kernel, and the echo check
 *
 * Waiting for responses is in link.h.
 *
 * If bVerbose was passed to link_init (), the functions that send a command send 'V' before the first command after a
 * ready mark and wait for "#VERBOSE:ok" (the bootloader ends the verbose log at each ready mark). The exceptions are
 * 'R', and 'J' of loader_go (), which comes after 'Z', so 'V' has already been sent. If there is no answer or it is
 * rejected, they print that and return failure without sending the command (handled like a port error). Only
 * loader_echo () does not print it, and returns the result in the same way as an error of 'E' (because it is sent at
 * the speed that --baudscan is checking)
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef LOADER_H
#define LOADER_H

#include "link.h"
#include "records.h"
#include "text.h"
#include "protocol.h"
#include <stddef.h>

/*
 * Send the restart signal (RESTART_FLUSH in protocol.h) every 100 ms and wait for the ready mark (link_wait_banner ()).
 * After 1 second it shows "Waiting for device ... " (cleared when the mark arrives). Gives up after nTimeoutMillis
 */
TLinkResult loader_restart (TLink *pLink, unsigned nTimeoutMillis);

/*
 * 1 if a bootloader waiting at the speed nBaud can be brought back by the restart signal sent at nBootBaud (the start
 * speed). The signal looks like a break only to a bootloader waiting at more than 1.25 times nBootBaud (the reason is
 * at baud_back_on_break in src/bootloader/baud.h); at a lower speed, a reset is needed
 */
int loader_can_restart_from (unsigned nBaud, unsigned nBootBaud);

/* Print that the protocol version of the ready mark does not match (LINK_INCOMPATIBLE, SWITCH_INCOMPATIBLE). If
 * pWhat is NULL, it is the first ready mark; otherwise, it is the ready mark of a restart in the middle of pWhat */
void loader_report_incompatible (const TLink *pLink, const char *pWhat);

/* Discard what was collected, then send the command character cCommand. If pArgument is not NULL, it is sent next,
 * followed by '\n'. Returns 0 on success */
int loader_send (TLink *pLink, char cCommand, const char *pArgument);

typedef enum
{
	SWITCH_OK,					/* the ready mark at the new speed was received */
	SWITCH_NO_ANSWER,			/* no answer to 'B' (can be tried again after a restart) */
	SWITCH_REFUSED,				/* a speed that the bootloader cannot make ("#ERR:baud"; it restarts at the previous
								 * speed) */
	SWITCH_NO_CONFIRM,			/* no communication at the new speed; the port was set back to the previous speed
								 * (the bootloader also goes back after 1 second and sends the ready mark) */
	SWITCH_INCOMPATIBLE,		/* the ready mark at the new speed has a different protocol version (the same as
								 * LINK_INCOMPATIBLE) */
	SWITCH_FAILED				/* port error (already printed) */
}
TSwitchResult;

/* Call it right after the ready mark. Switches the bootloader and the port from the current speed to nBaud with
 * cCommand ('B', or 'K' for the speed check of --baudscan) */
TSwitchResult loader_switch_baud (TLink *pLink, char cCommand, unsigned nBaud);

/* The two reasons for SWITCH_REFUSED. Goes between "refused ... (" and ")" */
#define LOADER_BAUD_REFUSED_WHY	"the limit with an HDMI display is " \
                                TEXT_OF_VALUE (SCREEN_MAX_BAUD_SLOW) ", or " TEXT_OF_VALUE (SCREEN_MAX_BAUD_FAST) \
                                " on a 64-bit Pi 3 or 4"

/*
 * Call it right after the ready mark. Tells the size and the name pName with 'Z' (the name must not be empty; the
 * bootloader shows it on the status line; characters that cannot be shown are replaced with '?', and a name that is too
 * long is cut), sends pRecords, and waits for the "#EOF:ok" line. While sending, it checks for "#ERR:" and shows
 * "Uploading <pName> ... N%" (cleared at the end).
 * The CRC-32 after "#EOF:ok" ("0x<hex>") is stored in *pulCRC32 (LINK_REJECTED if there is none).
 */
TLinkResult loader_upload (TLink *pLink, const TRecords *pRecords, const char *pName, unsigned long *pulCRC32);

/* Send the start command 'J' and wait for the response "#GO:<address>" (the address to jump to is not used, because
 * it is also in the log line of the bootloader) */
TLinkResult loader_go (TLink *pLink);

/*
 * Call it right after the ready mark. Sends ulSize bytes of pData with 'E' (checking for "#ERR:" in between), stores
 * the CRC-32 of "#ECHO:ok 0x<CRC-32>" in *pulCRC32, and reads the data sent back into pBack (--baudscan)
 */
TLinkResult loader_echo (TLink *pLink, const unsigned char *pData, size_t ulSize, unsigned char *pBack,
                         unsigned long *pulCRC32);

#endif
