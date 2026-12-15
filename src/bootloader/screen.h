/*
 * screen.h - Shows the state on the HDMI screen
 *
 * The screen shows the header, the status line, the progress bar and the log. The data cache is not used, so drawing is
 * slow. For this reason, the bootloader calls these functions only where no data is coming in (before the ready mark,
 * after switching the speed, after the EOF record, on an error, and before starting a kernel). The exceptions are
 * screen_progress () and screen_size (): screen_progress () only decides what to show, and it is drawn little by little
 * while uart_getc () waits; screen_size () only keeps its values, which are written to the log at the end of the
 * transfer.
 *
 * By default, the log contains only what the user looks at or acts on (the results of operations that changed the Pi,
 * errors and warnings). After --verbose of gantry (the command 'V') has been received, until the next ready mark, it
 * also contains the commands received, the results of operations that only read, and values such as addresses, CRCs,
 * speeds and the number of bytes before an error (the verbose log).
 * The restart ('R') and the break at the beginning of a run of gantry are received while the bootloader is still in the
 * previous run, so they are only kept, and written when 'V' is received after the ready mark (they are discarded when
 * anything else is received).
 * The log lines are also sent to gantry ("#LOG:<line>"; error and warning lines are not sent).
 * They are sent before the start of the next response (screen_reply ()), so the line with a result is always written
 * before the response.
 * If the screen cannot be allocated, nothing is drawn, but the log lines are still made and sent to gantry.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef SCREEN_H
#define SCREEN_H

#include "board.h"
#include "io.h"
#include "ihex.h"
#include "protocol.h"

/* The maximum for 'B' while the screen is on: a speed at which the receive FIFO (16 characters; about 107 us at
 * 1500000, about 53 us at 3000000) does not overflow during one step of drawing. For the 64-bit images for the Pi 3
 * and 4, where one step of drawing and the handling of a record have been measured, it is 3000000, the upper limit
 * of the PL011 (48 MHz / 16); for the other images, it is 1500000. It also decides how many columns are kept free
 * for the speed at the right edge of the title line */
#if AARCH == 64 && (RASPPI == 3 || RASPPI == 4)
#define SCREEN_MAX_BAUD			SCREEN_MAX_BAUD_FAST
#else
#define SCREEN_MAX_BAUD			SCREEN_MAX_BAUD_SLOW
#endif

/*
 * Call it after uart_init (). Shows nLoaderDelayMillis (loaderdelay in cmdline.txt) on the screen. nBootBaud is the
 * start speed (shown as "boot <speed> baud" on the settings line, and the initial value of the current speed at the
 * right edge of the title line)
 */
void screen_init (unsigned nLoaderDelayMillis, unsigned nBootBaud);

/* Waiting for gantry (only the columns of the status line that changed are redrawn; screen_baud () shows the current
 * speed at the right edge of the title line) */
void screen_waiting (void);

/* Send the board line (the first line of the header after the title, read at start) to gantry as a log line before
 * the next response (it is not added to the screen; it goes with the answer to 'I') */
void screen_send_board (void);

/* If there was a power problem (such as low voltage) at start, send "Warning: the Pi reports <problem>, ..." to
 * gantry as a log line before the next response (the screen shows it on the health line). Call it after the first
 * ready mark, so that it is not lost by sending it with a ready mark when there is no gantry */
void screen_report_power (void);

/*
 * Countdown. Decide the text with screen_delay_waiting () or screen_app_waiting () (which do not draw yet), and call
 * screen_countdown () repeatedly while waiting. <seconds> in the text is the time left, redrawn every 0.1 seconds
 */

/* Set the status line to "Ready for gantry in <seconds> s" (loaderdelay in cmdline.txt) */
void screen_delay_waiting (void);

/* Set the status line to "Waiting <seconds> s for gantry, then starting <pPath>" (loaderapp in cmdline.txt; call it
 * after screen_waiting ()) */
void screen_app_waiting (const char *pPath);

/* Show the time left (which must be less than 10 seconds) on the status line. Each call does only one small step of
 * drawing, so it can be called between checks for input */
void screen_countdown (unsigned nRemainingMicros);

/* The application cannot be started: write the error line "Error: loaderapp: <error text>: <pPath>" to the log, and
 * set the status line in the same way as screen_error () (it is not sent to gantry) */
void screen_app_failed (const TLoaderError *pError, const char *pPath);

/* Tell gantry that the application could not be started, with the log line "loaderapp: <error text>: <pPath>" before
 * the next response (it happens before gantry connects, so there is no error response). Call it after the first
 * ready mark, so that it is not lost by sending it with a ready mark when there is no gantry */
void screen_app_report (const TLoaderError *pError, const char *pPath);

/* gantry has connected, so the application is not started: set the status line back to "Waiting for gantry" (drawn
 * while waiting for input, because characters are being received) */
void screen_app_skipped (void);

/* Whether to write the verbose log (bOn). Set it to 0 before sending the ready mark, and to 1 when 'V' is received
 * (which writes the 'R' and the break that were kept, with the times when they were received) */
void screen_verbose (int bOn);

/*
 * Verbose log: add the received command cCommand to the log as "Command <cCommand>: <pText>[ <pPath>][ -> <pTo>]"
 * (pPath and pTo are left out if NULL). Call it where no data follows the command. 'R' is only kept. Commands other
 * than 'R' and 'V' discard the 'R' and the break that were kept
 */
void screen_command (char cCommand, const char *pText, const char *pPath, const char *pTo);

/* screen_command () for a command without an answer ('K' 0). The log line is not sent to gantry (in the send queue
 * it would stay until the next response, and reach the next run of gantry) */
void screen_command_unanswered (char cCommand, const char *pText);

/* Verbose log: add the received command as "Command <cCommand>: <pBefore><nValue><pAfter>" */
void screen_command_dec (char cCommand, const char *pBefore, unsigned nValue, const char *pAfter);

/*
 * 'Z' with the size to be sent (cCommand; also 'E') was received. pName (the name of 'Z', which is not empty; empty
 * for 'E') must be kept unchanged until the next 'Z' or 'E'. If bFile, it is a file to write to the SD card ('Z' after
 * 'P'). While receiving, the status line is "Loading <pName>" for a kernel (pairs with "Loaded, waiting to start" at
 * the end), "Receiving <pName>" if bFile (pairs with "Received, waiting to write"), and "Checking the speed" for 'E'.
 * Verbose log: the data follows right away, so only the time and the size are kept, and "Command Z: receive <nSize>
 * bytes[ of <pName>]" ("Command E: echo <nSize> bytes" for 'E') is written at the end of the transfer
 * (screen_loaded (), screen_echoed () or screen_error ())
 */
void screen_size (char cCommand, unsigned nSize, const char *pName, int bFile);

#define SCREEN_BAUD_OK			0	/* switched to the new speed */
#define SCREEN_BAUD_NO_CONFIRM	1	/* the confirmation did not arrive; went back to the previous speed */
#define SCREEN_BAUD_BAD			2	/* the speed cannot be made */
#define SCREEN_BAUD_BREAK		3	/* a break was received; went back to the speed after a reset */
#define SCREEN_BAUD_TOO_FAST	4	/* too fast for showing the screen (the receive FIFO could overflow) */

/* Redraw the speed on the title line. Failures are written to the log (OK and BREAK only to the verbose log; BREAK
 * is kept like 'R') */
void screen_baud (unsigned nOldBaud, unsigned nNewBaud, int nResult);

/* Call it for each record (the display is updated every 0.1 seconds) */
void screen_progress (const TTransferStats *pStats);

/* Write an error (its name and value) to the log as "Error: <text>" (the text comes from error_describe ()). If
 * pPath is NULL, it is a transfer error: the verbose log adds " after <N> bytes" (the number of data bytes written
 * to memory before the error), and after 'Z' has been received (screen_size ()), ": <name>" is added. If it is not
 * NULL, it is an error of an SD card command, and ": <path>" is added (nothing if it is empty; ": <path> -> <pTo>"
 * if pTo is given: it is not known which of the two paths the error is about, so both are shown).
 * The status line is "Error, waiting for gantry" */
void screen_error (const TLoaderError *pError, const TTransferStats *pStats, const char *pPath, const char *pTo);

/* A receive error (a garbled character, a lost character, or a break) was found: make the RX lamp on the title line
 * red */
void screen_rx_error (void);

/* Update the lamps for receiving and sending to the current state. Call it repeatedly during long work that does not
 * wait for characters (such as reading and writing the SD card). The lamps are turned off while waiting for
 * characters (uart_getc ()), so without this they would stay lit during the work even after the communication has
 * ended */
void screen_update_lamps (void);

/* Call it before sending the screen: finishes what is being drawn, and lights the TX lamp. After this, the screen
 * does not change until it has been sent (so that it matches the CRC-32 computed before sending) */
void screen_before_capture (void);

/* Is the screen in use (it could be allocated)? Nonzero if it is */
int screen_is_active (void);

/* Send pHead, the start of a response (such as "#EOF:ok "). Before that, the log lines in the send queue are sent as
 * "#LOG:<line>\r\n" (and "#LOG:(<N> more lines not sent)" if some did not fit). The first line of every response is
 * sent with this */
void screen_reply (const char *pHead);

/* The EOF record was received. If bFile, it is a file to write to the SD card ('P'), and 'W' comes next. "Loaded
 * ..." in the log has the name, the size and the time (the address, the speed and the longest drawing step only in
 * the verbose log); "Received ..." (bFile) is only in the verbose log. The status line is "Loaded, waiting to start
 * <name>" ("Received, waiting to write <name>" if bFile) */
void screen_loaded (const TTransferStats *pStats, unsigned nBaud, int bFile);

/*
 * Speed check ('K'; --baudscan of gantry). If nBaud is not 0, the check of that speed starts: failures after this
 * (failures of the switch, and errors) are written as a single yellow line "Speed check failed at <nBaud> baud:
 * <reason>" instead of the usual red or yellow lines, and the errors that follow (such as garbled characters) are not
 * written. If a break brings it back after the switch but before the speed has passed, the reason is "gantry gave up
 * after the switch". screen_echoed () ends the line for that speed. 0 ends the check
 */
void screen_speed_check (unsigned nBaud);

/* All nSize bytes of the data of 'E' were received (before sending them back). Adds "Echoed <nSize> bytes at <nBaud>
 * baud in <seconds> s" to the log in gray (during a speed check, "Speed check data echoed at <nBaud> baud", and in
 * the verbose log also " (<nSize> bytes in <seconds> s)"; the longest drawing step is only in the verbose log), and
 * sets the status line back to waiting. nStartMicros is when reception started */
void screen_echoed (unsigned nSize, unsigned nBaud, unsigned nStartMicros);

/* Before jumping to the kernel (the address it jumps to is only in the verbose log) */
void screen_start (uptr ulEntry);

#if KERNEL32

/* Before jumping to a 32-bit kernel (kernel32.c). Adds to the log, one by one, the cores that did not move to
 * secondary32 (nNotMoved) and the cores that did not drop to the waiting code (nNotParked) (both are bits of the
 * core numbers; nothing is added for 0) */
void screen_kernel32_cores (u32 nNotMoved, u32 nNotParked);

#endif

/* Reading and writing the SD card. All of these are called where nothing is being received, and draw at once */

#define SCREEN_SD_BUSY			0	/* reading or sending */
#define SCREEN_SD_WRITING		1	/* writing (stands out, so that the power is not turned off) */

/* Set the status line to "<pAction> <pPath>" (if bFolder, a '/' is added to a path that does not end with one; nKind
 * is SCREEN_SD_*) */
void screen_sd_status (const char *pAction, const char *pPath, int bFolder, int nKind);

/* Set the status line to "<pAction> <pPath>", and the bar and the percentage to its left to nDone / nTotal (every
 * 0.1 seconds; the start and the end are always drawn) */
void screen_sd_progress (const char *pAction, const char *pPath, unsigned nDone, unsigned nTotal, int nKind);

/* Add "<pText> <pPath> (<nCount> <pUnit>) CRC-32 0x<nCRC>" to the log (Created, Replaced, Read, Listed; pText is
 * padded to align the columns, and if bFolder, a '/' is added to pPath; pUnit is "bytes" or "entries" ("entry" for
 * 1); without the CRC-32 if bCRC is 0; the CRC-32 is only in the verbose log, in gray) */
void screen_sd_log (const char *pText, const char *pPath, int bFolder, unsigned nCount, const char *pUnit, int bCRC,
                    u32 nCRC);

/* Add "<pText> <pPath>" to the log ("<pText> <pPath> -> <pTo>" if pTo is given; for deleting, moving and making a
 * folder; pText is padded to align the columns, and if bFolder, a '/' is added to the paths) */
void screen_sd_done (const char *pText, const char *pPath, const char *pTo, int bFolder);

/* There is a file or folder for 'T': add "Found     <pPath> (<nSize> bytes)" ("Found     <pPath>/" if bFolder) to the
 * verbose log in gray */
void screen_sd_found (const char *pPath, unsigned nSize, int bFolder);

/* There is no file for 'T': set the status line to waiting for a restart (not to the red of an error). Adds "Not
 * found <pPath>" to the verbose log in gray ("Not found" decides the width of the aligned columns) */
void screen_sd_absent (const char *pPath);

/* Add the information about the card to the log (the result of --sdinfo) */
void screen_sd_info (const char *pType, unsigned nClusterBytes, unsigned nClusters, unsigned nFreeClusters);

#endif
