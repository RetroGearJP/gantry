/*
 * link.h - The receiving side of the connection to the bootloader: waits for responses, the ready mark, log lines and
 * data
 *
 * It talks only to the bootloader of Gantry (protocol version PROTOCOL_VERSION; the values are in
 * ../common/protocol.h).
 *
 * What arrives is collected in TLink and searched there, so a response that is split over two reads is not missed.
 *
 * The lines with the result of an operation ("Loaded ...", "Created ..." and so on) are log lines ("#LOG:") that the
 * bootloader sends before its response. The functions that wait for the response print them as they are (bShowLog), so
 * the caller does not print the result itself.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef LINK_H
#define LINK_H

#include "sys.h"
#include "protocol.h"
#include <stddef.h>

#define LINK_RX_SIZE			4096	/* large enough for the log lines ("#LOG:") that arrive together before a
										 * response */

typedef struct
{
	TSerial		*pSerial;
	unsigned	nBaud;					/* current speed of the port (changed by link_set_baud ()) */
	char		Protocol[16];			/* protocol version in the last ready mark received */
	char		Version[64];			/* version of the bootloader in the last ready mark received */
	char		ErrorName[64];			/* for LINK_REJECTED, the name after "#ERR:" */
	int			bVerbose;				/* --verbose: send 'V' before the first command after a ready mark (loader.c) */
	int			bDetailsDue;			/* a ready mark was received and 'V' has not been sent yet (when bVerbose) */
	int			bShowLog;				/* print the log lines ("#LOG:") received to standard output (link_init ()
										 * sets it to 1; they are removed from what was received even when not
										 * printed) */

	/* What was received. Used only by link.c */
	char		Rx[LINK_RX_SIZE];		/* ends with '\0'; a received '\0' is stored as 0x01 */
	char		RxRaw[LINK_RX_SIZE];	/* the bytes as received, at the same positions as in Rx (for the contents of
										 * 'G') */
	size_t		ulRxLength;

	/* The log lines held during link_hold_log () (each ends with '\n'; a line that does not fit is printed at once).
	 * The size is LOG_SEND_SIZE, the same as the send queue of the bootloader, so that all the lines that arrive
	 * before one response fit (and no line that does not fit is printed ahead of the held ones). Used only by link.c */
	int			bHoldLog;
	char		HeldLog[LOG_SEND_SIZE];
	size_t		ulHeldLogLength;
}
TLink;

typedef enum
{
	LINK_OK,
	LINK_TIMEOUT,				/* no answer */
	LINK_REJECTED,				/* "#ERR:<name>" was received (ErrorName) */
	LINK_INCOMPATIBLE,			/* the ready mark has a different protocol version (Protocol) */
	LINK_FAILED					/* port error (already printed) */
}
TLinkResult;

/* Prepare to use pSerial, opened at the speed nBaud */
void link_init (TLink *pLink, TSerial *pSerial, unsigned nBaud, int bVerbose);

/* Discard what was collected */
void link_clear (TLink *pLink);

/* Change the speed of the port and discard what was received at the previous speed. Returns 0 on success, or prints
 * the error and returns -1 */
int link_set_baud (TLink *pLink, unsigned nBaud);

/*
 * Wait up to nMillis for the ready mark "#READY:<protocol> <version>" (it does not send the restart signal). When it
 * arrives, its values are stored in Protocol and Version, and the result is LINK_OK if the protocol version matches, or
 * LINK_INCOMPATIBLE if not.
 * If bLastInWindow, it waits for the whole nMillis even after a mark arrives, and uses the last one received. Use this
 * after the restart signal: the bootloader may send a mark because of an 'R' before the signal, or because it started
 * after a reset, and then restart once more because of the 'R' of the signal. It discards its input at that point, so a
 * command sent right after the early mark would be lost
 */
TLinkResult link_wait_banner (TLink *pLink, unsigned nMillis, int bLastInWindow);

/*
 * Wait up to nMillis for a line that starts with pOk or an "#ERR:<name>" line, whichever arrives first, and discard it
 * together with everything that arrived before it. For a pOk line, the part from after pOk to the end of the line is
 * copied to pValue (discarded if NULL). What follows the line stays collected
 */
TLinkResult link_wait_reply (TLink *pLink, const char *pOk, unsigned nMillis, char *pValue, size_t ulValueSize);

/* Check, without waiting, whether an "#ERR:<name>" line is in what has arrived. Returns LINK_REJECTED if there is
 * one, LINK_OK if not */
TLinkResult link_check_error (TLink *pLink);

/* Wait up to nMillis for the next line (without CR and LF; empty lines are skipped) and copy it to pLine. Returns
 * LINK_REJECTED for an "#ERR:" line */
TLinkResult link_read_line (TLink *pLink, char *pLine, size_t ulLineSize, unsigned nMillis);

/* Read ulSize bytes as received, starting after the end ("\r\n") of the response line. Returns LINK_TIMEOUT if
 * nothing arrives for nGapMillis. If pProgressName is not NULL, "Reading <pProgressName> ... N%" is shown (and
 * cleared at the end) */
TLinkResult link_read_raw (TLink *pLink, unsigned char *pBuffer, size_t ulSize, unsigned nGapMillis,
                           const char *pProgressName);

/*
 * Start holding the log lines received instead of printing them (--sdget: the bootloader sends "Read ..." before
 * "#FILE:", but it must not be printed until the contents have been received and written to the file on the PC). This
 * lasts until link_show_held_log (pLink, 1) or link_drop_held_log ()
 */
void link_hold_log (TLink *pLink);

/* Print the held log lines. If bAll, all of them are printed and holding ends; if not, the last line is kept and
 * holding goes on */
void link_show_held_log (TLink *pLink, int bAll);

/* Discard the held log lines without printing them, and stop holding */
void link_drop_held_log (TLink *pLink);

#endif
