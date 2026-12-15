/*
 * screen.c - Shows the state on the HDMI screen
 *
 * Layout:  from row 0       the header (header.c); the number of rows depends on the columns of the screen
 *          after 1 row      the status line (the progress while receiving) and the progress bar (status.c)
 *          after 1 row      the log (log.c), to the bottom of the screen
 *
 * For the status line and the progress bar, only what to draw is decided, and screen_idle (), which is called while
 * uart_getc () waits for characters, draws it little by little (status.c). For the progress during reception,
 * computing the width of the bar and the percentage, and turning them into what to draw, are also separate steps of
 * screen_idle () (draw_step ()). Outside a transfer, the same is done all at once (draw_all ()). The log is always
 * drawn at once. Where the functions may be called, and which log lines belong to the verbose log, is described in
 * screen.h.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "screen.h"
#include "fb.h"
#include "line.h"
#include "log.h"
#include "header.h"
#include "status.h"
#include "lamp.h"
#include "health.h"
#include "uart.h"
#include "timer.h"
#include "kernel32.h"
#include "protocol.h"

/* Positions counted from the row after the header */
#define ROW_STATUS				1
#define ROW_BAR					2
#define ROW_LOG					4
#define ROWS_AFTER_HEADER		(ROW_LOG + 2)	/* the screen is not used unless this many rows (including 2 rows of
												 * the log) are left after the header */

#define PROGRESS_INTERVAL_US	100000

static int s_bActive;					/* the screen is in use */
static unsigned s_nMaxStepMicros;		/* longest time of one step of screen_idle () */
static int s_bVerbose;					/* write the verbose log (until the next ready mark) */

/* Speed check (screen_speed_check ()) */
static struct
{
	unsigned			nBaud;			/* the speed being checked (0 if none) */
	int					bDone;			/* the line for that speed has been written (passed or failed) */
}
s_SpeedCheck;

/* The 'Z' or 'E' received (its line in the verbose log is written at the end of the transfer) */
static struct
{
	int					bPending;
	char				cCommand;
	unsigned			nSize;
	unsigned			nMicros;		/* timer_micros () when it was received (the time in the log) */
}
s_SizeCommand;

/* The name received with 'Z' (a string held by the caller of screen_size (), unchanged until the next 'Z'). Empty
 * for 'E' */
static const char *s_pTransferName = "";

/* The start of the status line while receiving (followed by s_pTransferName). For 'Z', "Loading " for a kernel and
 * "Receiving " for a file to write to the SD card; for 'E', "Checking the speed" (the name is empty) */
static const char *s_pProgressHead = "";

/*
 * The restart ('R') and the break received at the beginning of a run of gantry. They are received while the bootloader
 * is still in the previous run, so s_bVerbose at that moment does not decide; their times are kept instead. They are
 * written if 'V' is received after the ready mark, and discarded on any other command
 */
static struct
{
	const char			*pRestartText;	/* pText of screen_command () for 'R' (a string constant); 0 if there is none */
	unsigned			nRestartMicros;
	int					bBreak;
	unsigned			nBreakBaud;
	unsigned			nBreakMicros;
}
s_Opening;

/* Progress while receiving. screen_progress () only keeps the amount; draw_step () computes the width of the bar and
 * the percentage */
#define PROGRESS_NONE			0
#define PROGRESS_TAKEN			1		/* the amount is kept; the width of the bar and the percentage are not
										 * computed yet */
#define PROGRESS_COMPUTED		2		/* computed, but not yet set as what to draw for the status line and the bar */

static struct
{
	int					bStarted;		/* if 0, the next progress is drawn regardless of the interval */
	unsigned			nLastMicros;	/* timer_micros () when the amount was last kept */
	int					nPending;		/* PROGRESS_*; if something is left, draw_all () overwrites the status line,
										 * so set it to PROGRESS_NONE before changing to another display */
	unsigned			nReceivedSize;
	unsigned			nTotalSize;
	unsigned			nBarWidth;
	unsigned			nPercent;
}
s_Progress;

/* The text of the countdown (screen_countdown ()). status.c copies it little by little, so it is kept while it is
 * drawn */
static struct
{
	TLine				Line;
	unsigned			nColumn;		/* start of <seconds> ("0.0") in Line */
	unsigned			nTenths;		/* the time left that is shown (in units of 0.1 seconds); 0 if not shown yet */
	u32					nColor;
}
s_Countdown;

/* Drawing */

/* nPart * nScale / nWhole, at most nScale (nWhole must not be 0) */
static unsigned scaled (unsigned nPart, unsigned nWhole, unsigned nScale)
{
	if (nPart >= nWhole)
	{
		return nScale;
	}

	return (unsigned) ((unsigned long long) nPart * nScale / nWhole);
}

/* Compute the width of the bar and the percentage from the same kept progress */
static void compute_progress (void)
{
	s_Progress.nBarWidth = scaled (s_Progress.nReceivedSize, s_Progress.nTotalSize, status_bar_full_width ());
	s_Progress.nPercent = scaled (s_Progress.nReceivedSize, s_Progress.nTotalSize, 100);
}

/* Set the computed progress as what to draw for the status line and the bar */
static void set_progress (void)
{
	/* The status line is "<head> <name>". It is copied little by little, including the name (status.c). A long name
	 * runs off the screen */
	status_set_texts (s_pProgressHead, s_pTransferName, COLOR_WHITE);

	status_set_bar (s_Progress.nBarWidth, (int) s_Progress.nPercent);
}

/*
 * Do one small step of drawing. Returns 0 if there is nothing to do. For the progress, computing the width of the bar
 * and the percentage, and setting them as what to draw, are separate steps (doing both at once would be the longest
 * single step during a transfer)
 */
static int draw_step (void)
{
	/* What to draw is changed only after the character being drawn is finished */
	if (s_Progress.nPending == PROGRESS_COMPUTED && !status_is_drawing ())
	{
		s_Progress.nPending = PROGRESS_NONE;
		set_progress ();

		return 1;
	}

	if (s_Progress.nPending == PROGRESS_TAKEN && !status_is_drawing ())
	{
		s_Progress.nPending = PROGRESS_COMPUTED;
		compute_progress ();

		return 1;
	}

	if (status_draw_step ())
	{
		return 1;
	}

	if (lamp_draw_step ())
	{
		return 1;
	}

	return health_draw_step ();
}

/* Called while uart_getc () waits. Measures the longest time of one step */
static void screen_idle (void)
{
	unsigned nStart = timer_micros ();

	if (draw_step ())
	{
		unsigned nMicros = timer_micros () - nStart;
		if (nMicros > s_nMaxStepMicros)
		{
			s_nMaxStepMicros = nMicros;
		}
	}
}

static void draw_all (void)
{
	while (draw_step ())
	{
		/* continue */
	}
}

/* Set the status and draw it at once */
static void show_status (const char *pText, u32 nColor)
{
	if (!s_bActive)
	{
		return;
	}

	status_set_text (pText, nColor);
	draw_all ();
}

/* Discard the progress, and clear the bar and the percentage (they are drawn by the next show_status ()) */
static void clear_progress (void)
{
	s_Progress.nPending = PROGRESS_NONE;
	if (s_bActive)
	{
		status_set_bar (0, -1);
	}
}

static void show_waiting (void)
{
	clear_progress ();
	show_status ("Waiting for gantry", COLOR_CYAN);
}

/* Write an error line to the log in red (it is not sent to gantry), and set the status line and the bar to the error
 * state */
static void show_error (const TLine *pLine)
{
	s_Progress.nPending = PROGRESS_NONE;

	log_event (pLine->Text, COLOR_RED);

	/* The status line only says that there was an error (the log line says which one) */
	show_status ("Error, waiting for gantry", COLOR_RED);

	if (s_bActive)
	{
		status_paint_bar (COLOR_RED);			/* the bar and the percentage up to where it stopped become red
												 * (show_status has finished drawing them) */
	}
}

/* Writing to the log */

/* Start a line with a result with the past-tense word pVerb. It is padded with spaces to RESULT_VERB_WIDTH columns,
 * so that the paths that follow are aligned, and one more space is added */
#define RESULT_VERB_WIDTH	9				/* the longest one, "Not found" */

static void init_result (TLine *pLine, const char *pVerb)
{
	line_init (pLine, pVerb);
	while (pLine->nLength < RESULT_VERB_WIDTH + 1)
	{
		line_char (pLine, ' ');
	}
}

/* Start the line for a received command with "Command <cCommand>: " */
static void init_command (TLine *pLine, char cCommand)
{
	line_init (pLine, "Command ");
	line_char (pLine, cCommand);
	line_str (pLine, ": ");
}

/* " (<nCount> <pUnit>)" */
static void add_count (TLine *pLine, unsigned nCount, const char *pUnit)
{
	line_str (pLine, " (");
	line_dec (pLine, nCount);
	line_char (pLine, ' ');
	line_str (pLine, pUnit);
	line_char (pLine, ')');
}

/* " in <seconds> s" */
static void add_elapsed (TLine *pLine, unsigned nMicros)
{
	line_str (pLine, " in ");
	line_seconds (pLine, nMicros, 2);
	line_str (pLine, " s");
}

/* " (drawing step <= <N> us)": the longest drawing step */
static void add_drawing_step (TLine *pLine)
{
	line_str (pLine, " (drawing step <= ");
	line_dec (pLine, s_nMaxStepMicros);
	line_str (pLine, " us)");
}

/* "<pPath>[ -> <pTo>]" (only pPath if pTo is NULL; if bFolder, a '/' is added to both). '>' cannot be used in FAT
 * names, so this can be told apart even from names that contain spaces or "to" */
static void add_paths (TLine *pLine, const char *pPath, const char *pTo, int bFolder)
{
	line_path (pLine, pPath, bFolder);
	if (pTo)
	{
		line_str (pLine, " -> ");
		line_path (pLine, pTo, bFolder);
	}
}

/* Write the line for a received command, "Command <cCommand>: <pText>[ <pPath>][ -> <pTo>]", with the time nMicros
 * (timer_micros () when it was received) (the arguments are the same as for screen_command (); the paths are written
 * as received) */
static void write_command (char cCommand, const char *pText, const char *pPath, const char *pTo, unsigned nMicros)
{
	TLine Line;
	init_command (&Line, cCommand);
	line_str (&Line, pText);
	if (pPath)
	{
		line_char (&Line, ' ');
		line_str (&Line, pPath);
	}
	if (pTo)
	{
		line_str (&Line, " -> ");
		line_str (&Line, pTo);
	}

	log_line (Line.Text, COLOR_CYAN, ~0U, nMicros);
}

/* Write the kept line for 'Z' or 'E' with the time when it was received (at the end of a transfer, and on an error) */
static void write_size_command (void)
{
	if (!s_SizeCommand.bPending)
	{
		return;
	}
	s_SizeCommand.bPending = 0;

	TLine Line;
	init_command (&Line, s_SizeCommand.cCommand);
	line_str (&Line, s_SizeCommand.cCommand == CMD_ECHO ? "echo " : "receive ");
	line_dec (&Line, s_SizeCommand.nSize);
	line_str (&Line, " bytes");
	if (s_SizeCommand.cCommand == CMD_SIZE)
	{
		line_str (&Line, " of ");
		line_str (&Line, s_pTransferName);
	}

	log_line (Line.Text, COLOR_CYAN, ~0U, s_SizeCommand.nMicros);
}

/* Write "Switched to <nBaud> baud" ("Back to <nBaud> baud by a break" if bBreak) */
static void write_baud (unsigned nBaud, int bBreak, unsigned nMicros)
{
	TLine Line;
	line_init (&Line, bBreak ? "Back to " : "Switched to ");
	line_dec (&Line, nBaud);
	line_str (&Line, bBreak ? " baud by a break" : " baud");

	/* Both are steps in the middle of a transfer, not the result of a requested operation, so they are gray */
	log_line (Line.Text, COLOR_GRAY, ~0U, nMicros);
}

static void forget_opening (void)
{
	s_Opening.pRestartText = 0;
	s_Opening.bBreak = 0;
}

/*
 * Write the kept break and 'R' with the times when they were received. The break comes first (the run of 0x80 from
 * gantry becomes a break and brings back the start speed, and then 'R' arrives; a break after an 'R' is followed by
 * another 'R')
 */
static void write_opening (void)
{
	if (s_Opening.bBreak)
	{
		write_baud (s_Opening.nBreakBaud, 1, s_Opening.nBreakMicros);
	}
	if (s_Opening.pRestartText)
	{
		write_command (CMD_RESTART, s_Opening.pRestartText, 0, 0, s_Opening.nRestartMicros);
	}

	forget_opening ();
}

/* During a speed check, write the yellow line "Speed check failed at <speed> baud: <pReason>", unless the line for
 * that speed has already been written, and return 1. Returns 0 if there is no check (the usual line is written) */
static int write_speed_check_failure (const char *pReason)
{
	if (s_SpeedCheck.nBaud == 0)
	{
		return 0;
	}

	if (!s_SpeedCheck.bDone)
	{
		s_SpeedCheck.bDone = 1;

		TLine Line;
		line_init (&Line, "Speed check failed at ");
		line_dec (&Line, s_SpeedCheck.nBaud);
		line_str (&Line, " baud: ");
		line_str (&Line, pReason);

		log_event (Line.Text, COLOR_YELLOW);
	}

	return 1;
}

/* Functions called from outside */

void screen_init (unsigned nLoaderDelayMillis, unsigned nBootBaud)
{
	header_read_board ();

	unsigned nRows = 0;
	if (fb_init () == 0)
	{
		nRows = header_init (nLoaderDelayMillis, nBootBaud, ROWS_AFTER_HEADER);
	}
	if (nRows != 0)
	{
		status_init (nRows + ROW_STATUS, nRows + ROW_BAR);
		log_init (nRows + ROW_LOG);
		s_bActive = 1;

		uart_set_idle_handler (screen_idle);
	}

	log_event ("Loader started", COLOR_WHITE);
}

int screen_is_active (void)
{
	return s_bActive;
}

void screen_waiting (void)
{
	s_pTransferName = "";		/* do not add the name of the previous transfer to error lines after this */
	s_Progress.bStarted = 0;
	s_nMaxStepMicros = 0;

	show_waiting ();
}

void screen_send_board (void)
{
	log_send_later (header_board ());
}

void screen_report_power (void)
{
	TLine Line;
	if (header_power_warning (&Line))
	{
		log_send_later (Line.Text);
	}
}

void screen_reply (const char *pHead)
{
	lamp_sending ();
	log_send ();
	uart_puts (pHead);
}

void screen_rx_error (void)
{
	lamp_rx_error ();
}

void screen_update_lamps (void)
{
	while (lamp_draw_step ())
	{
		/* continue */
	}
}

void screen_before_capture (void)
{
	lamp_sending ();
	draw_all ();
}

/* Countdown */

/* Start the text with pBefore, and keep room for <seconds> (screen_countdown () puts in the digits) */
static void begin_countdown (const char *pBefore, u32 nColor)
{
	line_init (&s_Countdown.Line, pBefore);
	s_Countdown.nColumn = s_Countdown.Line.nLength;
	line_str (&s_Countdown.Line, "0.0 s");

	s_Countdown.nColor = nColor;
	s_Countdown.nTenths = 0;
}

void screen_delay_waiting (void)
{
	begin_countdown ("Ready for gantry in ", COLOR_WHITE);
}

void screen_app_waiting (const char *pPath)
{
	begin_countdown ("Waiting ", COLOR_CYAN);
	line_str (&s_Countdown.Line, " for gantry, then starting ");
	line_path (&s_Countdown.Line, pPath, 0);
}

void screen_countdown (unsigned nRemainingMicros)
{
	if (!s_bActive)
	{
		return;
	}

	/* Round up (so that it does not show 0.0 while waiting) */
	unsigned nTenths = (nRemainingMicros + 99999) / 100000;
	if (nTenths == s_Countdown.nTenths || status_is_drawing ())
	{
		draw_step ();
		return;
	}

	/* status.c has finished copying the text, so only the digits can be rewritten (making the text again would leave
	 * a gap in checking for input if the path is long) */
	s_Countdown.nTenths = nTenths;
	s_Countdown.Line.Text[s_Countdown.nColumn] = '0' + nTenths / 10;
	s_Countdown.Line.Text[s_Countdown.nColumn + 2] = '0' + nTenths % 10;
	status_set_text (s_Countdown.Line.Text, s_Countdown.nColor);
}

/* The application to start (loaderapp) */

/* "loaderapp: <error text>: <pPath>" */
static void add_app_error (TLine *pLine, const TLoaderError *pError, const char *pPath)
{
	line_str (pLine, "loaderapp: ");
	error_describe (pLine, pError);
	line_str (pLine, ": ");
	line_path (pLine, pPath, 0);
}

void screen_app_failed (const TLoaderError *pError, const char *pPath)
{
	TLine Line;
	line_init (&Line, "Error: ");
	add_app_error (&Line, pError, pPath);
	show_error (&Line);
}

void screen_app_report (const TLoaderError *pError, const char *pPath)
{
	TLine Line;
	line_init (&Line, "");
	add_app_error (&Line, pError, pPath);
	log_send_later (Line.Text);
}

void screen_app_skipped (void)
{
	if (s_bActive)
	{
		status_set_text ("Waiting for gantry", COLOR_CYAN);
	}
}

/* Received commands */

void screen_verbose (int bOn)
{
	s_bVerbose = bOn;
	s_SizeCommand.bPending = 0;

	if (bOn)
	{
		write_opening ();
	}
}

void screen_command (char cCommand, const char *pText, const char *pPath, const char *pTo)
{
	/* The 'R' at the beginning of a run (it has no path) is written once 'V' comes after the ready mark */
	if (cCommand == CMD_RESTART)
	{
		s_Opening.pRestartText = pText;
		s_Opening.nRestartMicros = timer_micros ();
		return;
	}
	forget_opening ();

	if (s_bVerbose)
	{
		write_command (cCommand, pText, pPath, pTo, timer_micros ());
	}
}

void screen_command_unanswered (char cCommand, const char *pText)
{
	log_hold (1);
	screen_command (cCommand, pText, 0, 0);
	log_hold (0);
}

void screen_command_dec (char cCommand, const char *pBefore, unsigned nValue, const char *pAfter)
{
	forget_opening ();

	if (!s_bVerbose)
	{
		return;
	}

	TLine Line;
	init_command (&Line, cCommand);
	line_str (&Line, pBefore);
	line_dec (&Line, nValue);
	line_str (&Line, pAfter);

	log_event (Line.Text, COLOR_CYAN);
}

void screen_size (char cCommand, unsigned nSize, const char *pName, int bFile)
{
	forget_opening ();
	s_pTransferName = pName;
	s_pProgressHead = cCommand == CMD_ECHO ? "Checking the speed" : bFile ? "Receiving " : "Loading ";

	if (!s_bVerbose)
	{
		return;
	}

	/* Nothing is drawn here (records follow right away) */
	s_SizeCommand.bPending = 1;
	s_SizeCommand.cCommand = cCommand;
	s_SizeCommand.nSize = nSize;
	s_SizeCommand.nMicros = timer_micros ();
}

/* Switching the speed */

/* Words for each failure of the switch (SCREEN_BAUD_*). The log line is "<pBefore><requested speed><pAfter><previous
 * speed> baud" */
static const struct
{
	const char			*pReason;		/* reason for a failure of the speed check ('K') */
	const char			*pBefore;
	const char			*pAfter;
}
BaudFailures[] =
{
	[SCREEN_BAUD_NO_CONFIRM]	= {"no confirmation", "No confirmation at ", " baud, back to "},
	[SCREEN_BAUD_BAD]			= {"cannot generate it", "Cannot generate ", " baud, staying at "},
	[SCREEN_BAUD_TOO_FAST]		= {"too fast for the screen", "Too fast for the screen: ", " baud, staying at "}
};

void screen_baud (unsigned nOldBaud, unsigned nNewBaud, int nResult)
{
	/* A switch that worked, and going back by a break, are only in the verbose log (the current speed is shown at
	 * the right edge of the title line, and gantry also prints the speed it switched to) */
	if (nResult == SCREEN_BAUD_OK)
	{
		header_draw_baud (nNewBaud);
		if (s_bVerbose)
		{
			write_baud (nNewBaud, 0, timer_micros ());
		}

		return;
	}

	if (nResult == SCREEN_BAUD_BREAK)
	{
		header_draw_baud (nNewBaud);

		/* During a speed check, the confirmation of the switch arrived, but gantry decided that there was no
		 * communication and brought it back with a break (when the PC could not receive the answer of the
		 * bootloader, for example). If the speed has not passed, it is written as a failure */
		write_speed_check_failure ("gantry gave up after the switch");

		/* The break comes at the beginning of a run, so it is kept like 'R' */
		s_Opening.bBreak = 1;
		s_Opening.nBreakBaud = nNewBaud;
		s_Opening.nBreakMicros = timer_micros ();

		return;
	}

	/* Only failures are written, in yellow. A failure of the speed check puts its reason into one line */
	if (!write_speed_check_failure (BaudFailures[nResult].pReason))
	{
		TLine Line;
		line_init (&Line, BaudFailures[nResult].pBefore);
		line_dec (&Line, nNewBaud);
		line_str (&Line, BaudFailures[nResult].pAfter);
		line_dec (&Line, nOldBaud);
		line_str (&Line, " baud");

		log_event (Line.Text, COLOR_YELLOW);
	}

	header_draw_baud (nOldBaud);
}

void screen_speed_check (unsigned nBaud)
{
	s_SpeedCheck.nBaud = nBaud;
	s_SpeedCheck.bDone = 0;
}

/* Transfer */

void screen_progress (const TTransferStats *pStats)
{
	if (!s_bActive)
	{
		return;
	}

	unsigned nNow = timer_micros ();
	if (s_Progress.bStarted && nNow - s_Progress.nLastMicros < PROGRESS_INTERVAL_US)
	{
		return;
	}
	s_Progress.bStarted = 1;
	s_Progress.nLastMicros = nNow;

	s_Progress.nReceivedSize = pStats->nReceivedSize;
	s_Progress.nTotalSize = pStats->nTotalSize;
	s_Progress.nPending = PROGRESS_TAKEN;
}

void screen_error (const TLoaderError *pError, const TTransferStats *pStats, const char *pPath, const char *pTo)
{
	log_hold (1);				/* this is after the error response, so the lines made here are not sent (and not
								 * left for the next run) */
	write_size_command ();		/* the 'Z' received before an error in the middle of a transfer */
	log_hold (0);

	TLine Reason;				/* the text of the error */
	line_init (&Reason, "");
	error_describe (&Reason, pError);

	/*
	 * During a speed check ('K'), the log gets just one yellow line (the errors of garbled characters that follow are
	 * not written). In --baudscan, it is normal that some speeds do not work, and turning off the power does no harm,
	 * so the status line has the white of work in progress (yellow is only for while the SD card is being changed). The
	 * bar and the percentage that stopped in the middle look as if it were still receiving, so they are cleared (the
	 * next speed starts from 0%)
	 */
	if (write_speed_check_failure (Reason.Text))
	{
		clear_progress ();
		show_status ("Speed check failed, waiting for gantry", COLOR_WHITE);
		return;
	}

	/* "Error: <text>[ after <N> bytes][: <name> | : <path>[ -> <path>]]" */
	TLine Line;
	line_init (&Line, "Error: ");
	line_str (&Line, Reason.Text);
	if (!pPath)
	{
		/* The number of data bytes written before the error is only in the verbose log, and only after 'Z' has been
		 * received and the transfer has started */
		if (s_bVerbose && pStats->nTotalSize != 0)
		{
			line_str (&Line, " after ");
			line_dec (&Line, pStats->nDataBytes);
			line_str (&Line, " bytes");
		}

		/* After 'Z' has been received, what is being sent */
		if (*s_pTransferName != '\0')
		{
			line_str (&Line, ": ");
			line_str (&Line, s_pTransferName);
		}
	}
	else if (*pPath != '\0')
	{
		line_str (&Line, ": ");
		add_paths (&Line, pPath, pTo, 0);
	}

	show_error (&Line);
}

void screen_loaded (const TTransferStats *pStats, unsigned nBaud, int bFile)
{
	unsigned nMicros = timer_micros () - pStats->nStartMicros;

	write_size_command ();

	/* Default: "Loaded    <name> (<N> bytes) in <seconds> s" (the same form as the result lines of the SD card).
	 * Verbose log: the address, the speed and the longest drawing step, and the line "Received ..." */
	TLine Line;
	init_result (&Line, bFile ? "Received" : "Loaded");	/* the same words as on the status line */
	line_str (&Line, s_pTransferName);			/* the name of 'Z' (not empty) */
	add_count (&Line, pStats->nDataBytes, "bytes");
	if (s_bVerbose)
	{
		line_str (&Line, " to ");
		line_hex (&Line, pStats->ulDataStart);
		line_char (&Line, '-');
		line_hex (&Line, pStats->ulDataEnd - 1);
	}
	add_elapsed (&Line, nMicros);
	unsigned nGrayFrom = ~0U;
	if (s_bVerbose)
	{
		line_str (&Line, " at ");
		line_dec (&Line, nBaud);
		line_str (&Line, " baud");

		nGrayFrom = Line.nLength;				/* what follows are values for development, so it is gray */
		add_drawing_step (&Line);
	}

	s_Progress.nPending = PROGRESS_NONE;		/* replaced by the last line */

	/* A file to write to the SD card has only been received and not written yet (its result is Created or Replaced
	 * of 'W'), so it is gray */
	if (!bFile)
	{
		log_line (Line.Text, COLOR_GREEN, nGrayFrom, timer_micros ());
	}
	else if (s_bVerbose)
	{
		log_event (Line.Text, COLOR_GRAY);
	}

	if (s_bActive)
	{
		status_set_bar (status_bar_full_width (), 100);	/* the last progress is from a little earlier */
	}
	/* Both are intermediate stages that wait for the next command, so they have the white of work in progress (green
	 * is only for "Started", which stays after the start) */
	line_init (&Line, bFile ? "Received, waiting to write " : "Loaded, waiting to start ");
	line_str (&Line, s_pTransferName);			/* the name of 'Z' (not empty) */
	show_status (Line.Text, COLOR_WHITE);
}

void screen_echoed (unsigned nSize, unsigned nBaud, unsigned nStartMicros)
{
	write_size_command ();

	/* An intermediate step that --baudscan of gantry asks for at each speed, so it is gray (gantry prints the
	 * result) */
	unsigned nMicros = timer_micros () - nStartMicros;
	TLine Line;
	if (s_SpeedCheck.nBaud != 0 && !s_SpeedCheck.bDone)
	{
		/* This ends the line for that speed. Errors that follow (garbled characters while going back by a break) are
		 * not written. Whether the data is undamaged is compared by gantry, so it does not say that the speed passed */
		s_SpeedCheck.bDone = 1;

		line_init (&Line, "Speed check data echoed at ");
		line_dec (&Line, nBaud);
		line_str (&Line, " baud");
		if (s_bVerbose)
		{
			line_str (&Line, " (");
			line_dec (&Line, nSize);
			line_str (&Line, " bytes");
			add_elapsed (&Line, nMicros);
			line_char (&Line, ')');
		}
	}
	else
	{
		line_init (&Line, "Echoed ");
		line_dec (&Line, nSize);
		line_str (&Line, " bytes at ");
		line_dec (&Line, nBaud);
		line_str (&Line, " baud");
		add_elapsed (&Line, nMicros);
	}
	if (s_bVerbose)
	{
		add_drawing_step (&Line);
	}

	log_event (Line.Text, COLOR_GRAY);

	screen_waiting ();
}

/* Starting the kernel */

void screen_start (uptr ulEntry)
{
	TLine Line;
#if KERNEL32
	line_init (&Line, kernel32_entry (ulEntry) ? "Starting the 32-bit kernel" : "Starting the kernel");
#else
	line_init (&Line, "Starting the kernel");
#endif
	if (s_bVerbose)
	{
		line_str (&Line, " at ");
		line_hex (&Line, ulEntry);
	}

	log_event (Line.Text, COLOR_WHITE);
	show_status ("Started", COLOR_GREEN);		/* the state that stays after everything went well */
	lamp_stop ();
	health_stop ();

	uart_set_idle_handler (0);
}

#if KERNEL32

void screen_kernel32_cores (u32 nNotMoved, u32 nNotParked)
{
	for (unsigned nCore = 1; nCore < KERNEL32_CORES; nCore++)
	{
		const char *pWhat =   (nNotMoved & (1U << nCore)) != 0 ? " did not move"
		                    : (nNotParked & (1U << nCore)) != 0 ? " did not park" : 0;
		if (!pWhat)
		{
			continue;
		}

		TLine Line;
		line_init (&Line, "Core ");
		line_dec (&Line, nCore);
		line_str (&Line, pWhat);

		/* The start goes on, so it has the yellow of a warning, not the red of an error */
		log_event (Line.Text, COLOR_YELLOW);
	}
}

#endif

/* SD card */

/* Set the status line to "<pAction> <pPath>" and draw it at once. Operations that change the card have the yellow of
 * a warning (red is only for errors), and operations that read have the white of work in progress */
static void show_sd_action (const char *pAction, const char *pPath, int bFolder, int nKind)
{
	TLine Line;
	line_init (&Line, pAction);
	line_char (&Line, ' ');
	line_path (&Line, pPath, bFolder);

	show_status (Line.Text, nKind == SCREEN_SD_WRITING ? COLOR_YELLOW : COLOR_WHITE);
}

void screen_sd_status (const char *pAction, const char *pPath, int bFolder, int nKind)
{
	clear_progress ();
	show_sd_action (pAction, pPath, bFolder, nKind);
}

void screen_sd_progress (const char *pAction, const char *pPath, unsigned nDone, unsigned nTotal, int nKind)
{
	if (!s_bActive)
	{
		return;
	}

	/*
	 * s_Progress is for the progress of reception, and is not in use during SD card commands.
	 * The start (0) and the end are drawn regardless of the interval (so that 0% right after the 100% of the previous
	 * operation is not skipped)
	 */
	unsigned nNow = timer_micros ();
	if (   s_Progress.bStarted
	    && nNow - s_Progress.nLastMicros < PROGRESS_INTERVAL_US
	    && nDone != 0
	    && nDone < nTotal)
	{
		return;
	}
	s_Progress.bStarted = 1;
	s_Progress.nLastMicros = nNow;

	/* The percentage is shown only to the left of the bar (it is not written on the status line) */
	unsigned nFullWidth = status_bar_full_width ();
	status_set_bar (nTotal != 0 ? scaled (nDone, nTotal, nFullWidth) : nFullWidth,
	                nTotal != 0 ? (int) scaled (nDone, nTotal, 100) : 100);
	show_sd_action (pAction, pPath, 0, nKind);
}

void screen_sd_log (const char *pText, const char *pPath, int bFolder, unsigned nCount, const char *pUnit, int bCRC,
                    u32 nCRC)
{
	s_Progress.bStarted = 0;

	TLine Line;
	init_result (&Line, pText);
	line_path (&Line, pPath, bFolder);
	add_count (&Line, nCount, pUnit);

	/* The CRC-32 is a value for development, so it is added after the parentheses in gray (the line without
	 * --verbose stays as it is at the start) */
	unsigned nGrayFrom = ~0U;
	if (bCRC && s_bVerbose)
	{
		line_char (&Line, ' ');
		nGrayFrom = Line.nLength;
		line_str (&Line, "CRC-32 ");
		line_crc (&Line, nCRC);
	}

	log_line (Line.Text, COLOR_GREEN, nGrayFrom, timer_micros ());
}

void screen_sd_done (const char *pText, const char *pPath, const char *pTo, int bFolder)
{
	s_Progress.bStarted = 0;

	TLine Line;
	init_result (&Line, pText);
	add_paths (&Line, pPath, pTo, bFolder);

	log_event (Line.Text, COLOR_GREEN);
}

void screen_sd_found (const char *pPath, unsigned nSize, int bFolder)
{
	if (!s_bVerbose)
	{
		return;
	}

	TLine Line;
	init_result (&Line, "Found");
	line_path (&Line, pPath, bFolder);
	if (!bFolder)
	{
		add_count (&Line, nSize, "bytes");
	}

	log_event (Line.Text, COLOR_GRAY);			/* the answer to a query */
}

void screen_sd_absent (const char *pPath)
{
	/* Not written by default (when gantry checks for a file of the same name before writing, the answer shows in the
	 * Created or Replaced after writing). It is the answer to a query, so it is gray */
	if (s_bVerbose)
	{
		TLine Line;
		init_result (&Line, "Not found");
		line_path (&Line, pPath, 0);

		log_event (Line.Text, COLOR_GRAY);
	}

	show_waiting ();			/* the same as when it exists (the user does not need to know about the restart) */
}

void screen_sd_info (const char *pType, unsigned nClusterBytes, unsigned nClusters, unsigned nFreeClusters)
{
	TLine Line;
	line_init (&Line, "SD card: ");
	line_str (&Line, pType);
	line_str (&Line, ", cluster ");
	if (nClusterBytes % 1024 == 0)
	{
		line_dec (&Line, nClusterBytes / 1024);
		line_str (&Line, " KB, ");
	}
	else
	{
		line_dec (&Line, nClusterBytes);	/* 512 bytes */
		line_str (&Line, " bytes, ");
	}
	/* MB is cut off, the same as in gantry */
	line_dec (&Line, (unsigned) (((unsigned long long) nFreeClusters * nClusterBytes) >> 20));
	line_str (&Line, " MB free of ");
	line_dec (&Line, (unsigned) (((unsigned long long) nClusters * nClusterBytes) >> 20));
	line_str (&Line, " MB");

	/* --sdinfo ('I') is the result of a requested operation, so it is green */
	log_event (Line.Text, COLOR_GREEN);
}
