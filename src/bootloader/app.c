/*
 * app.c - Starting the application given by loaderapp in cmdline.txt. See app.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "app.h"
#include "board.h"
#include "card.h"
#include "cmdline.h"
#include "kernel.h"
#include "screen.h"
#include "timer.h"
#include "uart.h"
#include "protocol.h"

#define APP_OPTION		"loaderapp"
#define APP_WAIT_MS		2000				/* how long to wait for gantry before starting the application */

static char s_Path[SD_PATH_MAX + 1];		/* empty if there is none */
static uptr s_ulBase;						/* the address where the application is placed and started */
static int s_bFailed;						/* app_check () did not pass */
static TLoaderError s_Error;				/* the error in that case */

/* Check the size of the application. Returns 0 if it fits its place (from s_ulBase to below the bootloader) */
static int check_size (unsigned nSize, TLoaderError *pError)
{
	if (nSize == 0)
	{
		*pError = error_plain ("empty");
		return -1;
	}

	if (nSize > LOADER_BASE - s_ulBase)
	{
		*pError = error_dec ("large", nSize);
		return -1;
	}

	return 0;
}

/* Check that the file of the application exists and has a size that can be read (does not read it) */
static int check_file (TLoaderError *pError)
{
	screen_sd_status ("Checking", s_Path, 0, SCREEN_SD_BUSY);

	FILINFO Info;
	if (card_open (pError) != 0 || card_check (f_stat (s_Path, &Info), pError) != 0)
	{
		return -1;
	}

	card_close ();

	if ((Info.fattrib & AM_DIR) != 0)
	{
		*pError = error_plain ("nofile");		/* the same as f_open () in load_file () */
		return -1;
	}

	return check_size ((unsigned) Info.fsize, pError);
}

/* Read the application to s_ulBase, and write "Loaded" to the log */
static int load_file (TLoaderError *pError)
{
	screen_sd_status ("Loading", s_Path, 0, SCREEN_SD_BUSY);

	FIL File;
	if (card_open_file (&File, s_Path, pError) != 0)
	{
		return -1;
	}

	unsigned nSize = f_size (&File);
	if (check_size (nSize, pError) != 0)
	{
		f_close (&File);
		card_close ();

		return -1;
	}

	/* The CRC-32 is not computed (it is added to the log line only in the verbose log, and there is no verbose log
	 * when the application is started) */
	if (card_read_file (&File, (u8 *) s_ulBase, "Loading", s_Path, 0, pError) != 0)
	{
		return -1;
	}

	screen_sd_log ("Loaded", s_Path, 0, nSize, "bytes", 0, 0);

	return 0;
}

void app_check (void)
{
	if (cmdline_get_text (APP_OPTION, s_Path, sizeof s_Path) == 0)
	{
		return;
	}

	s_ulBase = kernel_load_base (s_Path);
	s_bFailed =    kernel_check_name (s_Path, &s_Error) != 0
	            || kernel_check_entry (s_ulBase, &s_Error) != 0
	            || check_file (&s_Error) != 0;
	if (s_bFailed)
	{
		screen_app_failed (&s_Error, s_Path);
	}
}

/* Returns 1 if no character arrives within APP_WAIT_MS. The time left is shown on the status line */
static int wait_for_no_gantry (void)
{
	screen_app_waiting (s_Path);

	unsigned nStart = timer_micros ();
	unsigned nElapsed;
	while ((nElapsed = timer_micros () - nStart) < APP_WAIT_MS * 1000U)
	{
		if (uart_rx_ready ())
		{
			screen_app_skipped ();
			return 0;
		}

		screen_countdown (APP_WAIT_MS * 1000U - nElapsed);
	}

	return 1;
}

void app_start (void)
{
	if (s_Path[0] == '\0')
	{
		return;
	}

	if (s_bFailed)
	{
		screen_app_report (&s_Error, s_Path);
		return;
	}

	if (!wait_for_no_gantry ())
	{
		return;
	}

	if (load_file (&s_Error) != 0)
	{
		screen_app_failed (&s_Error, s_Path);
		screen_app_report (&s_Error, s_Path);
		return;
	}

	screen_start (s_ulBase);
	kernel_start (s_ulBase);
}
