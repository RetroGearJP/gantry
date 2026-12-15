/*
 * session.c - The session with gantry. See session.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "session.h"
#include "board.h"
#include "baud.h"
#include "capture.h"
#include "crc32.h"
#include "error.h"
#include "ihex.h"
#include "kernel.h"
#include "screen.h"
#include "sdcmd.h"
#include "sdput.h"
#include "timer.h"
#include "uart.h"
#include "protocol.h"

#define MAX_IMAGE_SIZE			0x10000000		/* maximum for 'Z' (larger than the RAM) */
#define ECHO_BASE				SD_BUFFER_BASE	/* where the data of 'E' is placed */
#define ECHO_PROGRESS_BYTES		16				/* how often the progress is reported while receiving 'E' (the same
												 * as a data record) */

/* The stages of a session. They accept different commands (is_accepted ()) */
typedef enum
{
	STAGE_COMMANDS,				/* before 'Z' */
	STAGE_RECORDS,				/* after 'Z' */
	STAGE_RECEIVED				/* after the EOF record */
}
TStage;

typedef struct
{
	TStage			Stage;
	int				bFile;		/* after 'P': what is received is not a kernel but a file to write to the SD card */
	TIHexLoader		Loader;
}
TSession;

/* What to do after processing one command */
typedef enum
{
	STEP_CONTINUE,				/* wait for the next command */
	STEP_RESTART				/* restart from the ready mark (after an error, once the restart signal has been
								 * received) */
}
TStep;

/* The name received with 'Z' (shown on the status line; screen.c keeps pointing to it until the next 'Z') */
static char s_TransferName[TRANSFER_NAME_MAX + 1];

/* Reading */

/*
 * Read the character of the next command ('\r', '\n' and 0x80 are skipped; 0x80 is the rest of a restart signal).
 * Returns -1 if a break was received and the speed went back to BOOT_BAUD (the caller restarts)
 */
static int read_command (void)
{
	for (;;)
	{
		unsigned char c = uart_getc ();
		if (baud_back_on_break ())
		{
			return -1;
		}

		if (c != '\r' && c != '\n' && c != RESTART_FLUSH)
		{
			return c;
		}
	}
}

/* Read a decimal number up to '\n' (the '\n' is read too). If it has 1 to 10 digits and is at most nMax, stores it
 * in *pnValue and returns 0; otherwise returns -1 (on an error, it has read up to the character where the error was
 * noticed) */
static int read_number (unsigned nMax, unsigned *pnValue)
{
	unsigned long long ullValue = 0;
	unsigned nDigits = 0;

	for (;;)
	{
		unsigned char c = uart_getc ();
		if (c == '\n')
		{
			break;
		}

		if (c < '0' || c > '9' || ++nDigits > 10)
		{
			return -1;
		}

		ullValue = ullValue * 10 + (c - '0');
	}

	if (nDigits == 0 || ullValue > nMax)
	{
		return -1;
	}

	*pnValue = (unsigned) ullValue;

	return 0;
}

/* Read a path or a name up to '\n' (the '\n' is read too). If it has 1 to nMax characters from 0x20 to 0x7E (or
 * none, if bEmptyOk), stores it in pPath, ended by '\0', and returns 0; otherwise returns -1 (it has read up to the
 * character where the error was noticed) */
static int read_path (char *pPath, unsigned nMax, int bEmptyOk)
{
	unsigned nLength = 0;
	for (;;)
	{
		unsigned char c = uart_getc ();
		if (c == '\n')
		{
			break;
		}

		if (c < 0x20 || c > 0x7E || nLength >= nMax)
		{
			return -1;
		}

		pPath[nLength++] = (char) c;
	}

	if (nLength == 0 && !bEmptyOk)
	{
		return -1;
	}

	pPath[nLength] = '\0';

	return 0;
}

/* Errors */

/* If there was a receive error since the last call, return its name and make the RX lamp red (0 if there was none) */
static const char *take_rx_error (void)
{
	unsigned nErrors = uart_take_rx_errors ();
	const char *pName =   (nErrors & UART_RX_OVERRUN) ? "overrun"	/* the FIFO overflowed and characters were lost */
	                    : (nErrors & UART_RX_BREAK) ? "break"
	                    : (nErrors & UART_RX_FRAMING) ? "framing" : 0;	/* often because the speeds do not match */
	if (pName)
	{
		screen_rx_error ();
	}

	return pName;
}

/*
 * Report an error ("#ERR:<name>" and its value). If there was a receive error, it is usually the cause, so that one is
 * reported instead.
 * pPath is the path if the error is from an SD card command (added to the log on the screen; NULL for a transfer
 * error), and pTo is the new path of 'N' (NULL for others).
 * If bAbsent, it is only that the file of 'T' does not exist, so it is not shown as an error on the screen ("Not found"
 * in the verbose log)
 */
static void report_error (const TSession *pSession, TLoaderError Error, const char *pPath, const char *pTo,
                          int bAbsent)
{
	const char *pRxError = take_rx_error ();
	if (pRxError)
	{
		Error = error_plain (pRxError);
		bAbsent = 0;
	}

	screen_reply ("#ERR:");
	uart_puts (Error.pName);
	if (Error.nValueFormat != ERROR_VALUE_NONE)
	{
		uart_putc (' ');
	}
	if (Error.nValueFormat == ERROR_VALUE_HEX)
	{
		uart_put_hex (Error.ulValue);
	}
	else if (Error.nValueFormat == ERROR_VALUE_CRC)
	{
		uart_put_crc ((u32) Error.ulValue);
	}
	else if (Error.nValueFormat == ERROR_VALUE_DEC)
	{
		uart_put_dec ((unsigned) Error.ulValue);
	}
	uart_puts ("\r\n");

	if (bAbsent)
	{
		screen_sd_absent (pPath);
		return;
	}

	screen_error (&Error, &pSession->Loader.Stats, pPath, pTo);
}

/*
 * Wait for a restart after an error. gantry keeps sending until it notices the error, and even after it stops, what is
 * left in the PC and the serial adapter keeps coming. If a 0x52 in that data were taken as 'R', restarts and errors
 * would repeat, so only an 'R' that comes right after at least RESTART_FLUSH_MIN of 0x80 is accepted (the restart
 * signal is RESTART_FLUSH in protocol.h)
 */
static void wait_for_restart (void)
{
	unsigned nFlushRun = 0;

	for (;;)
	{
		unsigned char c = uart_getc ();

		if (baud_back_on_break ())
		{
			return;
		}

		if (c == CMD_RESTART && nFlushRun >= RESTART_FLUSH_MIN)
		{
			screen_command (CMD_RESTART, "restart", 0, 0);
			return;
		}

		nFlushRun = c == RESTART_FLUSH ? nFlushRun + 1 : 0;
	}
}

/* Report an error and wait for the restart signal. Always returns STEP_RESTART (pPath and pTo are the same as for
 * report_error ()) */
static TStep fail_path (const TSession *pSession, TLoaderError Error, const char *pPath, const char *pTo)
{
	report_error (pSession, Error, pPath, pTo, 0);
	wait_for_restart ();

	return STEP_RESTART;
}

/* Report an error without a path and wait for the restart signal. Always returns STEP_RESTART */
static TStep fail (const TSession *pSession, TLoaderError Error)
{
	return fail_path (pSession, Error, 0, 0);
}

/* Reject the character (c) of a command that is not accepted at this point. Always returns STEP_RESTART */
static TStep refuse_command (const TSession *pSession, unsigned char c)
{
	return fail (pSession, error_hex ("command", c));
}

/* If there was a receive error, report it, wait for a restart, and return 1 (0 if there was none) */
static int fail_on_rx_error (const TSession *pSession)
{
	const char *pRxError = take_rx_error ();
	if (!pRxError)
	{
		return 0;
	}

	fail (pSession, error_plain (pRxError));

	return 1;
}

/* Read the number of the command cCommand. A garbled digit may have turned it into another value, so a receive error
 * makes it an error. Returns 0 if it was read. On an error, reports it, waits for a restart, and returns -1 */
static int read_argument (const TSession *pSession, char cCommand, unsigned nMax, unsigned *pnValue)
{
	if (read_number (nMax, pnValue) != 0)
	{
		fail (pSession, error_hex ("number", cCommand));
		return -1;
	}

	return fail_on_rx_error (pSession) ? -1 : 0;
}

/* Speed */

/* 'B' <decimal> '\n': switch the speed. Always restarts */
static TStep change_baud (const TSession *pSession)
{
	unsigned nBaud;
	if (read_argument (pSession, CMD_BAUD, ~0U, &nBaud) == 0)
	{
		screen_command_dec (CMD_BAUD, "switch to ", nBaud, " baud");
		baud_switch (nBaud);
	}

	return STEP_RESTART;
}

/*
 * 'K' <decimal> '\n': check a speed (--baudscan of gantry). If it is not 0, it switches in the same way as 'B', and
 * puts the failures at that speed into one yellow line of the log on the screen (screen_speed_check ()). If it is 0, it
 * ends the check and waits for the next command without answering
 */
static TStep check_speed (const TSession *pSession)
{
	unsigned nBaud;
	if (read_argument (pSession, CMD_CHECK_BAUD, ~0U, &nBaud) != 0)
	{
		return STEP_RESTART;
	}

	if (nBaud == 0)
	{
		screen_command_unanswered (CMD_CHECK_BAUD, "end the speed check");
		screen_speed_check (0);
		return STEP_CONTINUE;
	}

	screen_command_dec (CMD_CHECK_BAUD, "check ", nBaud, " baud");
	screen_speed_check (nBaud);
	baud_switch (nBaud);

	return STEP_RESTART;
}

/*
 * 'E' <decimal> '\n' <data>: receive the data as it is to ECHO_BASE, return "#ECHO:ok 0x<CRC-32>", and then send the
 * same data back (--baudscan of gantry checks both directions at each speed). While receiving, the progress is drawn as
 * in a transfer. A receive error is reported at once. If a break is received, goes back to BOOT_BAUD and restarts (it
 * is the restart signal of the next gantry after one that was stopped in the middle)
 */
static TStep echo_data (TSession *pSession)
{
	/* The bytes are counted in the same place as a transfer (the screen looks at it), and it is set back to its
	 * initial state at the end */
	TTransferStats *pStats = &pSession->Loader.Stats;
	if (read_argument (pSession, CMD_ECHO, ECHO_MAX_SIZE, &pStats->nTotalSize) != 0)
	{
		return STEP_RESTART;
	}
	if (pStats->nTotalSize == 0)
	{
		return fail (pSession, error_hex ("number", CMD_ECHO));
	}

	screen_size (CMD_ECHO, pStats->nTotalSize, "", 0);	/* The data follows right away, so the log is written after
														 * everything has been received */

	u8 *pBuffer = (u8 *) ECHO_BASE;
	unsigned nSize = pStats->nTotalSize;
	pStats->nStartMicros = timer_micros ();
	for (unsigned i = 0; i < nSize; i++)
	{
		pBuffer[i] = uart_getc ();
		if (baud_back_on_break ())
		{
			return STEP_RESTART;
		}

		/* Receive errors are checked every ECHO_PROGRESS_BYTES and at the end (so that UARTRSR is not cleared for
		 * every byte) */
		if ((i + 1) % ECHO_PROGRESS_BYTES == 0 || i + 1 == nSize)
		{
			pStats->nReceivedSize = i + 1;
			pStats->nDataBytes = i + 1;
			if (fail_on_rx_error (pSession))
			{
				return STEP_RESTART;
			}

			screen_progress (pStats);
		}
	}

	u32 nCRC = ~crc32_update (CRC32_INITIAL, pBuffer, nSize);
	screen_echoed (nSize, uart_get_baud (), pStats->nStartMicros);

	screen_reply ("#ECHO:ok ");
	uart_put_crc (nCRC);
	uart_puts ("\r\n");
	for (unsigned i = 0; i < nSize; i++)
	{
		uart_putc ((char) pBuffer[i]);
	}
	uart_flush ();

	ihex_init (&pSession->Loader);

	return STEP_CONTINUE;
}

/* Transfer and start */

/* 'Z' <decimal> '\n' <name> '\n': receive the size to be sent and the name to show on the status line */
static TStep receive_size (TSession *pSession)
{
	TTransferStats *pStats = &pSession->Loader.Stats;
	if (   read_number (MAX_IMAGE_SIZE, &pStats->nTotalSize) != 0
	    || pStats->nTotalSize == 0)
	{
		return fail (pSession, error_hex ("number", CMD_SIZE));
	}

	if (read_path (s_TransferName, TRANSFER_NAME_MAX, 0) != 0)
	{
		return fail (pSession, error_hex ("name", CMD_SIZE));
	}

	/* The records follow right away, so the log is written at the end of the transfer. Call it first, so that the
	 * error line below also gets the name */
	screen_size (CMD_SIZE, pStats->nTotalSize, s_TransferName, pSession->bFile);

	/* If the name has a bitness that cannot be started, reject it before receiving the records. A file to write to
	 * the SD card is not started, so it is not checked */
	TLoaderError Error;
	if (!pSession->bFile && kernel_check_name (s_TransferName, &Error) != 0)
	{
		return fail (pSession, Error);
	}

	pSession->Stage = STAGE_RECORDS;

	return STEP_CONTINUE;
}

/* Check the whole when the EOF record has been received. Returns 0 if it is all right; on an error, stores it in
 * *pError and returns -1 */
static int check_image (const TSession *pSession, TLoaderError *pError)
{
	const TTransferStats *pStats = &pSession->Loader.Stats;

	if (pStats->nReceivedSize != pStats->nTotalSize)
	{
		*pError = error_dec ("size", pStats->nReceivedSize);
		return -1;
	}

	if (pStats->nDataBytes == 0)
	{
		*pError = error_plain ("empty");
		return -1;
	}

	if (pSession->bFile)
	{
		return sdput_check (pStats, pError);	/* the start address is not used */
	}

	/* Is it between the lowest and the highest address written? (gaps in between are not checked) */
	uptr ulEntry = pSession->Loader.ulEntry;
	if (ulEntry < pStats->ulDataStart || ulEntry >= pStats->ulDataEnd)
	{
		*pError = error_hex ("entry", ulEntry);
		return -1;
	}

	return kernel_check_entry (ulEntry, pError);
}

/* The EOF record was received: check the whole, return "#EOF:ok", and wait for the start command (for a file for the
 * SD card, the write command) */
static TStep finish_image (TSession *pSession)
{
	TLoaderError Error;
	if (check_image (pSession, &Error) != 0)
	{
		return fail (pSession, Error);
	}

	const TTransferStats *pStats = &pSession->Loader.Stats;
	screen_loaded (pStats, uart_get_baud (), pSession->bFile);
	screen_reply ("#EOF:ok ");
	uart_put_crc (~pStats->nCRC32);
	uart_puts ("\r\n");

	pSession->Stage = STAGE_RECEIVED;

	return STEP_CONTINUE;
}

/* '=': receive one record */
static TStep receive_record (TSession *pSession)
{
	TTransferStats *pStats = &pSession->Loader.Stats;

	if (pStats->nRecords++ == 0)
	{
		pStats->nStartMicros = timer_micros ();
	}

	TIHexResult Result = ihex_read_record (&pSession->Loader);
	if (Result == IHEX_ERROR)
	{
		return fail (pSession, pSession->Loader.Error);
	}

	/* A lost character can also be in a record whose checksum is correct, or at the boundary to the next record, so
	 * stop if there was a receive error */
	if (fail_on_rx_error (pSession))
	{
		return STEP_RESTART;
	}

	if (pStats->nReceivedSize > pStats->nTotalSize)
	{
		return fail (pSession, error_dec ("size", pStats->nReceivedSize));
	}

	if (Result == IHEX_EOF)
	{
		return finish_image (pSession);
	}

	/* Only decides what to draw. It is drawn while waiting for data */
	screen_progress (pStats);

	return STEP_CONTINUE;
}

/* 'J': return the response for the start, and jump to the kernel. It returns only on an error */
static TStep start_kernel (const TSession *pSession)
{
	screen_command (CMD_JUMP, "start", 0, 0);

	/* A command may have been lost, so do not start the kernel if there was a receive error */
	if (fail_on_rx_error (pSession))
	{
		return STEP_RESTART;
	}

	uptr ulEntry = pSession->Loader.ulEntry;
	screen_start (ulEntry);

	screen_reply ("#GO:");
	uart_put_hex (ulEntry);
	uart_puts ("\r\n");
	baud_back_to_boot ();

	kernel_start (ulEntry);
}

/* SD card */

/* 'W' <decimal> '\n': write the received file to the SD card. Always restarts */
static TStep write_file (const TSession *pSession)
{
	unsigned nFatTime;
	if (read_argument (pSession, CMD_SD_WRITE, ~0U, &nFatTime) != 0)
	{
		return STEP_RESTART;
	}

	screen_command (CMD_SD_WRITE, "write", sdput_path (), 0);

	TLoaderError Error;
	if (sdput_write (&pSession->Loader.Stats, nFatTime, &Error) != 0)
	{
		return fail_path (pSession, Error, sdput_path (), 0);
	}

	return STEP_RESTART;
}

static int is_sd_command (int c)
{
	switch (c)
	{
	case CMD_SD_INFO:
	case CMD_SD_LIST:
	case CMD_SD_GET:
	case CMD_SD_PUT:
	case CMD_SD_DELETE:
	case CMD_SD_RENAME:
	case CMD_SD_MKDIR:
	case CMD_SD_STAT:
	case CMD_SD_COMPARE:
		return 1;

	default:
		return 0;
	}
}

/*
 * Read the arguments of the SD card command c ('I': none; 'L': a path that may be empty; 'N': the old and the new path;
 * 'M': a path and a decimal date and time (Numbers[0], the same FAT form as for 'W'); 'C': a path, a decimal size
 * (Numbers[0], 1 to SD_BUFFER_SIZE, what 'P' can write) and a CRC-32 (Numbers[1]); others: a path). Returns 0 if they
 * were read. On an error, stores it in *pError and returns -1
 */
static int read_sd_arguments (unsigned char c, char *pPath, char *pNewPath, unsigned Numbers[2], TLoaderError *pError)
{
	if (   (c != CMD_SD_INFO && read_path (pPath, SD_PATH_MAX, c == CMD_SD_LIST) != 0)
	    || (c == CMD_SD_RENAME && read_path (pNewPath, SD_PATH_MAX, 0) != 0))
	{
		*pError = error_plain ("path");
		return -1;
	}

	if (   (c == CMD_SD_MKDIR && read_number (~0U, &Numbers[0]) != 0)
	    || (   c == CMD_SD_COMPARE
	        && (   read_number (SD_BUFFER_SIZE, &Numbers[0]) != 0 || Numbers[0] == 0
	            || read_number (~0U, &Numbers[1]) != 0)))
	{
		*pError = error_hex ("number", c);
		return -1;
	}

	return 0;
}

/*
 * The SD card commands ('I', 'L' <path>, 'G' <path>, 'P' <path>, 'D' <path>, 'N' <old> <new>, 'M' <path> <decimal date
 * and time>, 'T' <path>, 'C' <path> <decimal size> <decimal CRC-32>). If 'P' succeeds, the next transfer is that file
 */
static TStep run_sd_command (TSession *pSession, unsigned char c)
{
	char Path[SD_PATH_MAX + 1] = "";
	char NewPath[SD_PATH_MAX + 1] = "";
	unsigned Numbers[2] = {0, 0};
	TLoaderError Error;
	if (read_sd_arguments (c, Path, NewPath, Numbers, &Error) != 0)
	{
		return fail (pSession, Error);
	}

	/* Characters of the path may have been garbled, so stop if there was a receive error */
	if (fail_on_rx_error (pSession))
	{
		return STEP_RESTART;
	}

	const char *pShownPath = c == CMD_SD_LIST && Path[0] == '\0' ? "/" : Path;
	int nResult;
	switch (c)
	{
	case CMD_SD_INFO:
		screen_command (c, "get SD card information", 0, 0);
		nResult = sdcmd_info (&Error);
		break;

	case CMD_SD_LIST:
		screen_command (c, "list", pShownPath, 0);
		nResult = sdcmd_list (Path, &Error);
		break;

	case CMD_SD_GET:
		screen_command (c, "read", Path, 0);
		nResult = sdcmd_get (Path, &Error);
		break;

	case CMD_SD_DELETE:
		screen_command (c, "delete", Path, 0);
		nResult = sdcmd_delete (Path, &Error);
		break;

	case CMD_SD_RENAME:
		screen_command (c, "rename", Path, NewPath);
		nResult = sdcmd_rename (Path, NewPath, &Error);
		break;

	case CMD_SD_MKDIR:
		screen_command (c, "make folder", Path, 0);
		nResult = sdcmd_mkdir (Path, Numbers[0], &Error);
		break;

	case CMD_SD_STAT:
		screen_command (c, "get status of", Path, 0);
		nResult = sdcmd_stat (Path, &Error);
		break;

	case CMD_SD_COMPARE:
		screen_command (c, "compare", Path, 0);
		nResult = sdcmd_compare (Path, Numbers[0], Numbers[1], &Error);
		break;

	case CMD_SD_PUT:
		screen_command (c, "prepare to write", Path, 0);
		nResult = sdput_prepare (Path, &Error);
		pSession->bFile = nResult == 0;
		break;

	default:					/* a character that is in is_sd_command () but not here (there is none now) */
		return refuse_command (pSession, c);
	}

	if (nResult > 0)
	{
		/* The file of 'T' does not exist. The response is the same as for an error, but it is not shown as an error
		 * on the screen */
		report_error (pSession, Error, Path, 0, 1);
		wait_for_restart ();

		return STEP_RESTART;
	}

	if (nResult != 0)
	{
		return fail_path (pSession, Error, pShownPath, c == CMD_SD_RENAME ? NewPath : 0);
	}

	return STEP_CONTINUE;
}

/* Others */

/* 'S': send the screen (capture.h). "noscreen" if there is no screen */
static TStep send_screen (const TSession *pSession)
{
	screen_command (CMD_SCREEN, "send the screen", 0, 0);

	if (capture_send () != 0)
	{
		return fail (pSession, error_plain ("noscreen"));
	}

	return STEP_CONTINUE;
}

/* 'V': write the verbose log to the log on the screen until the next ready mark */
static TStep turn_on_verbose (void)
{
	screen_verbose (1);
	screen_command (CMD_VERBOSE, "turn on verbose log", 0, 0);

	screen_reply ("#VERBOSE:ok\r\n");

	return STEP_CONTINUE;
}

/* Is the command accepted at the current stage? (run_command () rejects unknown characters) */
static int is_accepted (const TSession *pSession, int c)
{
	switch (pSession->Stage)
	{
	case STAGE_RECORDS:
		return c == RECORD_MARK;

	case STAGE_RECEIVED:
		return c == (pSession->bFile ? CMD_SD_WRITE : CMD_JUMP);	/* never jump into the data of a file */

	default:
		return pSession->bFile ? c == CMD_SIZE : c != RECORD_MARK && c != CMD_JUMP && c != CMD_SD_WRITE;
	}
}

static TStep run_command (TSession *pSession, int c)
{
	switch (c)
	{
	case RECORD_MARK:		return receive_record (pSession);
	case CMD_SIZE:			return receive_size (pSession);
	case CMD_JUMP:			return start_kernel (pSession);
	case CMD_VERBOSE:		return turn_on_verbose ();

	case CMD_BAUD:			return change_baud (pSession);
	case CMD_CHECK_BAUD:	return check_speed (pSession);
	case CMD_ECHO:			return echo_data (pSession);

	case CMD_SCREEN:		return send_screen (pSession);
	case CMD_SD_WRITE:		return write_file (pSession);

	default:
		return is_sd_command (c) ? run_sd_command (pSession, c) : refuse_command (pSession, c);
	}
}

void session_run (void)
{
	TSession Session;
	Session.Stage = STAGE_COMMANDS;
	Session.bFile = 0;
	ihex_init (&Session.Loader);

	TStep Step;
	do
	{
		int c = read_command ();
		if (c < 0)
		{
			return;
		}

		if (c == CMD_RESTART)
		{
			screen_command (CMD_RESTART, "restart", 0, 0);
			return;
		}

		/* Receiving the character of another valid command ends the speed check ('K') (so that the errors of the
		 * next gantry are still logged if --baudscan was stopped in the middle and 'K' 0 did not come). A garbled
		 * (unknown) character does not end it */
		if (c == CMD_SIZE || c == CMD_BAUD || c == CMD_SCREEN || is_sd_command (c))
		{
			screen_speed_check (0);
		}

		Step = is_accepted (&Session, c) ? run_command (&Session, c) : refuse_command (&Session, c);
	}
	while (Step == STEP_CONTINUE);
}
