/*
 * gantry.c - The Gantry controller, the command-line tool for the PC (main part)
 *
 * It talks only to the Gantry bootloader. It is inspired by cflashy of Circle (by R. Stange, after Flashy v1 by Brad
 * Robinson) but contains no code from it. The form of the command line and the basic idea of the protocol follow
 * cflashy. make flash of Circle can call gantry if the flash rule in Rules.mk is modified (see "Using make flash of
 * Circle" in docs/controller.md).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "options.h"
#include "hexfile.h"
#include "path.h"
#include "connect.h"
#include "loader.h"
#include "error.h"
#include "crc32.h"
#include "sdops.h"
#include "monitor.h"
#include "baudscan.h"
#include "sys.h"
#include "msg.h"
#include <string.h>

/* Files on the PC, read and checked before touching the Pi */
typedef struct
{
	TSdLocal	SdLocals[SD_OPS_MAX];	/* the PC side of each SD card operation */
	TRecords	Kernel;					/* the kernel in the form to send (empty if there is none) */
}
TLocalFiles;

/* Send the kernel and compare the CRC-32 in "#EOF:ok" with that of the data sent (if they differ, the kernel is not
 * started, and the bootloader waits for the next restart). The status line of the bootloader shows the file name
 * part of pFileName. Returns 0 on success */
static int upload_kernel (TLink *pLink, const TRecords *pKernel, const char *pFileName)
{
	unsigned long ulCRC32 = 0;
	switch (loader_upload (pLink, pKernel, path_name_part (pFileName), &ulCRC32))
	{
	case LINK_OK:
		if (ulCRC32 != pKernel->ulCRC32)
		{
			msg_error ("Transfer error: the data was damaged on the way%s\n",
			           crc32_mismatch_note (pLink->bVerbose, ulCRC32, "gantry sent", pKernel->ulCRC32));
			return -1;
		}
		return 0;

	case LINK_REJECTED:
	{
		msg_error ("Transfer error: %s\n", error_describe (pLink->ErrorName));
		const char *pExplanation = error_explain_kernel (pLink->ErrorName);
		if (pExplanation)
		{
			msg_error ("%s\n", pExplanation);
		}
		return -1;
	}

	case LINK_TIMEOUT:
		msg_error ("Transfer error: no answer from the bootloader\n");
		return -1;

	default:
		return -1;
	}
}

/* Start the kernel that was sent. Returns 0 on success */
static int start_kernel (TLink *pLink)
{
	switch (loader_go (pLink))
	{
	case LINK_OK:
		return 0;

	case LINK_REJECTED:
		msg_error ("Start failed: %s\n", error_describe (pLink->ErrorName));
		return -1;

	case LINK_TIMEOUT:
		msg_error ("Start failed: no answer from the bootloader\n");
		return -1;

	default:
		return -1;
	}
}

/* Connect to the bootloader, then either check the speeds (--baudscan), or run the SD card operations (first, if
 * any) and start the kernel (if any). Returns 0 on success */
static int run_with_loader (TSerial *pSerial, const TOptions *pOptions, const TLocalFiles *pFiles)
{
	TLink Link;
	if (connect_loader (&Link, pSerial, pOptions) != 0)
	{
		return -1;
	}

	if (pOptions->bBaudScan)
	{
		Link.bShowLog = 0;		/* gantry prints the result for each speed as a table (so the log lines "Speed check
								 * ..." are not printed) */
		return baudscan_run (&Link, pOptions->nBootBaud);
	}

	if (pOptions->nSdOps > 0 && sdops_run (&Link, pOptions, pFiles->SdLocals) != 0)
	{
		return -1;
	}

	if (!pOptions->pKernelFile)
	{
		return 0;
	}

	if (   upload_kernel (&Link, &pFiles->Kernel, pOptions->pKernelFile) != 0
	    || start_kernel (&Link) != 0)
	{
		return -1;
	}

	/* The output of the started program (--monitor) is read at the speed of the application */
	if (pOptions->bMonitor && Link.nBaud != pOptions->nBootBaud)
	{
		return serial_set_baud (pSerial, pOptions->nBootBaud);
	}

	return 0;
}

/* Open the port at --bootbaud and do the work. Returns 0 on success */
static int run (const TOptions *pOptions, const TLocalFiles *pFiles)
{
	TSerial *pSerial = serial_open (pOptions->pSerialPort, pOptions->nBootBaud);
	if (!pSerial)
	{
		return -1;
	}

	/* If there is nothing to ask of the bootloader, only --reset and --monitor are done */
	int nResult = 0;
	if (options_use_loader (pOptions))
	{
		nResult = run_with_loader (pSerial, pOptions, pFiles);
	}
	else if (pOptions->bReset)
	{
		nResult = connect_reset (pSerial, pOptions->ResetLine);
	}

	if (nResult == 0 && pOptions->bMonitor)
	{
		serial_purge_input (pSerial);	/* discard what is left of the input received at the transfer speed */
		nResult = monitor_output (pSerial, pOptions->nMonitorSecs);
	}

	serial_close (pSerial);

	return nResult;
}

/* Read and check the kernel and the files for --sdput and --sdsync before touching the Pi. Returns 0 on success, or
 * prints the error and returns -1 (call free_files () later in both cases) */
static int read_files (const TOptions *pOptions, TLocalFiles *pFiles)
{
	if (sdops_prepare (pOptions, pFiles->SdLocals) != 0)
	{
		return -1;
	}

	return pOptions->pKernelFile ? hex_load (&pFiles->Kernel, pOptions->pKernelFile) : 0;
}

static void free_files (TLocalFiles *pFiles)
{
	records_free (&pFiles->Kernel);
	sdops_free (pFiles->SdLocals);
}

int main (int nArgC, char **ppArgV)
{
	msg_set_program_name (nArgC > 0 ? ppArgV[0] : NULL);

	/* Both are large, so they are not placed on the stack */
	static TOptions s_Options;
	static TLocalFiles s_Files;

	if (options_parse (&s_Options, nArgC > 0 ? nArgC - 1 : 0, ppArgV + 1) != 0)
	{
		return 1;
	}

	int nResult = read_files (&s_Options, &s_Files);
	if (nResult == 0)
	{
		nResult = run (&s_Options, &s_Files);
	}
	free_files (&s_Files);

	return nResult == 0 ? 0 : 1;
}
