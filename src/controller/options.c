/*
 * options.c - The command line. See options.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "options.h"
#include "protocol.h"
#include "loader.h"
#include "baudscan.h"
#include "path.h"
#include "sdpath.h"
#include "text.h"
#include "msg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stddef.h>
#include <limits.h>

#define MAX_BAUD	4000000

/* The default of --bootbaud (the default of --xferbaud is --bootbaud). The Makefile passes it from BOOTBAUD_DEFAULT
 * in config.mk (make BOOTBAUD=n) */
#ifndef DEFAULT_BOOT_BAUD
#error DEFAULT_BOOT_BAUD must be given (the Makefile takes it from config.mk)
#endif

/* The version shown in the usage. The Makefile passes it from git describe */
#ifndef GANTRY_VERSION
#error GANTRY_VERSION must be given (the Makefile takes it from git describe)
#endif

/* A line is at most 79 columns (so that it does not wrap on an 80-column terminal) */
static const char Usage[] =
	"Usage: gantry PORT [SDOPERATION...] [KERNEL] [OPTION...]\n"
	"Works with files on the SD card of a Raspberry Pi that runs the Gantry\n"
	"bootloader, then sends KERNEL (Intel HEX or kernel*.img) and starts it.\n"
	"Example: gantry COM3 kernel8.img --reset --xferbaud:921600\n"
	"\n"
	"Options:\n"
	"--reset[:dtr|rts]       Reset the Pi first (its RUN pin wired to DTR or RTS)\n"
	"--xferbaud:BAUD         Transfer speed (default: the same as --bootbaud)\n"
	"--bootbaud:BAUD         Speed the bootloader starts at (default: " TEXT_OF_VALUE (DEFAULT_BOOT_BAUD) ")\n"
	"--baudscan              Only find the fastest speed for --xferbaud\n"
	"--monitor[:SECONDS]     Show the kernel's output (until Ctrl+C by default)\n"
	"\n"
	"SD card operations, done in order (REMOTE is on the card, LOCAL on this PC):\n"
	"--sdinfo                Show the Pi model, and the card's size and free space\n"
	"--sdls[:REMOTE]         List a folder (default: the root)\n"
	"--sdget:REMOTE[=LOCAL]  Copy a file or folder to this PC (=- prints a file)\n"
	"--sdput:LOCAL=REMOTE    Copy a file, or a folder's contents, to the card\n"
	"--sdsync:LOCAL=REMOTE   Same for a folder, then delete what is not in LOCAL\n"
	"--sddel:REMOTE          Delete a file or an empty folder\n"
	"--sdmv:OLD=NEW          Rename or move a file or folder\n"
	"--sdmkdir:REMOTE        Make a folder\n"
	"--force                 Allow operations that could stop the Pi from starting\n"
	"\n"
	"Details: docs/controller.md of Gantry\n"
	"Version: gantry " GANTRY_VERSION " (protocol " PROTOCOL_VERSION ")\n";

typedef enum
{
	OPTION_FLAG,	/* takes no value */
	OPTION_NUMBER,	/* decimal number */
	OPTION_LINE		/* "dtr" or "rts" (not case-sensitive), or no value for DTR */
}
TOptionType;

#define NO_ALSO_SET		((size_t) -1)

typedef struct
{
	const char			*pName;
	TOptionType			Type;
	size_t				ulOffset;		/* the value in TOptions (int, unsigned or TSerialLine) */
	int					bValueOptional;	/* OPTION_NUMBER: nDefault if the value is left out */
	unsigned			nDefault;
	unsigned			nMin;			/* range for OPTION_NUMBER */
	unsigned			nMax;
	size_t				ulAlsoSet;		/* an int to set to 1 (none if NO_ALSO_SET) */
}
TOptionSpec;

#define OFFSET(member)	offsetof (TOptions, member)

static const TOptionSpec Specs[] =
{
	{"bootbaud",		OPTION_NUMBER,	OFFSET (nBootBaud),		0, 0,	1, MAX_BAUD,	NO_ALSO_SET},
	{"xferbaud",		OPTION_NUMBER,	OFFSET (nXferBaud),		0, 0,	1, MAX_BAUD,	NO_ALSO_SET},
	{"reset",			OPTION_LINE,	OFFSET (ResetLine),		0, 0,	0, 0,			OFFSET (bReset)},
	/* 0 is used only for "until Ctrl+C" (when the value is left out), and --monitor:0 is an error (it is easily
	 * misread as "0 seconds"). There is no upper limit (other than what fits in unsigned) */
	{"monitor",			OPTION_NUMBER,	OFFSET (nMonitorSecs),	1, 0,	1, UINT_MAX,	OFFSET (bMonitor)},
	{"force",			OPTION_FLAG,	OFFSET (bForce),		0, 0,	0, 0,			NO_ALSO_SET},
	{"verbose",			OPTION_FLAG,	OFFSET (bVerbose),		0, 0,	0, 0,			NO_ALSO_SET},
	{"baudscan",		OPTION_FLAG,	OFFSET (bBaudScan),		0, 0,	0, 0,			NO_ALSO_SET},
};

/* Options for SD card operations (read separately from Specs) */
typedef struct
{
	const char			*pName;
	TSdOpType			Type;
}
TSdOpSpec;

static const TSdOpSpec SdOpSpecs[] =
{
	{"sdinfo",			SDOP_INFO},
	{"sdls",			SDOP_LIST},
	{"sdget",			SDOP_GET},
	{"sdput",			SDOP_PUT},
	{"sdsync",			SDOP_SYNC},
	{"sddel",			SDOP_DELETE},
	{"sdmv",			SDOP_RENAME},
	{"sdmkdir",			SDOP_MKDIR},
	{"screenshot",		SDOP_SCREENSHOT},
};

/*
 * Copy a path on the SD card to pDest ("SD card operations" in docs/controller.md: 1 to 255 characters from 0x20 to
 * 0x7E; may be empty if bEmptyOk). '\' is changed to '/', and a path that does not start with '/' gets one in front
 * (every path starts from the root folder; this makes the path sent, the name for 'Z' and the messages the same, and
 * tells them apart from the name of a kernel). If it is not valid, prints that and returns -1
 */
static int copy_remote (char *pDest, const char *pSource, size_t ulLength, int bEmptyOk, const char *pOption)
{
	if (ulLength == 0 && !bEmptyOk)
	{
		msg_error ("--%s needs a path on the SD card\n", pOption);
		return -1;
	}

	size_t ulRoot = ulLength > 0 && !path_is_separator (pSource[0]) ? 1 : 0;	/* the '/' to add */
	if (ulRoot + ulLength > SD_PATH_MAX)
	{
		msg_error ("--%s: the path on the SD card is longer than %u characters\n", pOption, SD_PATH_MAX);
		return -1;
	}

	if (!text_is_printable (pSource, ulLength))
	{
		msg_error ("--%s: a path on the SD card can have only ASCII characters\n", pOption);
		return -1;
	}

	if (ulRoot != 0)
	{
		*pDest++ = '/';
	}
	for (size_t i = 0; i < ulLength; i++)
	{
		pDest[i] = path_is_separator (pSource[i]) ? '/' : pSource[i];
	}
	pDest[ulLength] = '\0';

	return 0;
}

/*
 * The same as copy_remote, for a file or folder to delete, rename or make: also removes the separators at the end (so
 * that "kernel8.img/" is protected in the same way as kernel8.img) and checks the names
 */
static int copy_remote_entry (char *pDest, const char *pSource, size_t ulLength, const char *pOption)
{
	if (copy_remote (pDest, pSource, ulLength, 0, pOption) != 0)
	{
		return -1;
	}

	size_t ulEnd = strlen (pDest);
	while (ulEnd > 1 && path_is_separator (pDest[ulEnd - 1]))
	{
		pDest[--ulEnd] = '\0';
	}

	char Option[16];
	snprintf (Option, sizeof Option, "--%s", pOption);

	return sdpath_check_names (Option, pDest);
}

/* Copy a path on the PC to pDest. If it is too long, prints that and returns -1 */
static int copy_local (char *pDest, const char *pSource, size_t ulLength, const char *pOption)
{
	if (ulLength == 0)
	{
		msg_error ("--%s needs a path on this PC\n", pOption);
		return -1;
	}

	if (ulLength > SD_LOCAL_MAX)
	{
		msg_error ("--%s: the path on this PC is too long\n", pOption);
		return -1;
	}

	memcpy (pDest, pSource, ulLength);
	pDest[ulLength] = '\0';

	return 0;
}

/* Add an SD card operation (pValue is what follows ':', or NULL if there is none). Returns 0 on success */
static int add_sd_op (TOptions *pOptions, const TSdOpSpec *pSpec, const char *pValue)
{
	if (pOptions->nSdOps >= SD_OPS_MAX)
	{
		msg_error ("Too many SD card operations (max. %u)\n", SD_OPS_MAX);
		return -1;
	}

	TSdOp *pOp = &pOptions->SdOps[pOptions->nSdOps];
	memset (pOp, 0, sizeof *pOp);
	pOp->Type = pSpec->Type;

	switch (pSpec->Type)
	{
	case SDOP_INFO:
		if (pValue)
		{
			msg_error ("--%s takes no value\n", pSpec->pName);
			return -1;
		}
		break;

	case SDOP_LIST:
		if (pValue && copy_remote (pOp->Remote, pValue, strlen (pValue), 1, pSpec->pName) != 0)
		{
			return -1;
		}
		break;

	case SDOP_GET:
	{
		/* REMOTE[=LOCAL] (the first '='; if LOCAL is left out, it is the file name of REMOTE) */
		if (!pValue)
		{
			msg_error ("--sdget needs a value (--sdget:REMOTE[=LOCAL])\n");
			return -1;
		}

		const char *pEqual = strchr (pValue, '=');
		size_t ulRemoteLength = pEqual ? (size_t) (pEqual - pValue) : strlen (pValue);
		if (copy_remote (pOp->Remote, pValue, ulRemoteLength, 0, pSpec->pName) != 0)
		{
			return -1;
		}

		/* If LOCAL is left out, the file name part of REMOTE */
		const char *pLocal = pEqual ? pEqual + 1 : path_name_part (pOp->Remote);
		if (*pLocal == '\0')
		{
			msg_error ("--sdget needs a path on this PC (--sdget:REMOTE=LOCAL)\n");
			return -1;
		}

		if (copy_local (pOp->Local, pLocal, strlen (pLocal), pSpec->pName) != 0)
		{
			return -1;
		}
		break;
	}

	case SDOP_DELETE:
	case SDOP_MKDIR:
		if (!pValue)
		{
			msg_error ("--%s needs a value (--%s:REMOTE)\n", pSpec->pName, pSpec->pName);
			return -1;
		}
		if (copy_remote_entry (pOp->Remote, pValue, strlen (pValue), pSpec->pName) != 0)
		{
			return -1;
		}
		break;

	case SDOP_SCREENSHOT:
		/* When the value is missing or empty, only one line is printed, here (when it is too long, copy_local prints
		 * it) */
		if (!pValue || *pValue == '\0')
		{
			msg_error ("--screenshot needs a file (--screenshot:FILE)\n");
			return -1;
		}
		if (copy_local (pOp->Local, pValue, strlen (pValue), pSpec->pName) != 0)
		{
			return -1;
		}
		break;

	case SDOP_RENAME:
	{
		/* OLD=NEW (the first '='; assumes that paths on the SD card do not contain '=') */
		const char *pEqual = pValue ? strchr (pValue, '=') : NULL;
		if (!pEqual)
		{
			msg_error ("--sdmv needs a value (--sdmv:OLD=NEW)\n");
			return -1;
		}

		if (   copy_remote_entry (pOp->Remote, pValue, (size_t) (pEqual - pValue), pSpec->pName) != 0
		    || copy_remote_entry (pOp->Remote2, pEqual + 1, strlen (pEqual + 1), pSpec->pName) != 0)
		{
			return -1;
		}
		break;
	}

	case SDOP_PUT:
	case SDOP_SYNC:
	{
		/* LOCAL=REMOTE (the last '='; the separator is '=' because Windows paths contain ':') */
		const char *pEqual = pValue ? strrchr (pValue, '=') : NULL;
		if (!pEqual)
		{
			msg_error ("--%s needs a value (--%s:LOCAL=REMOTE)\n", pSpec->pName, pSpec->pName);
			return -1;
		}

		if (   copy_local (pOp->Local, pValue, (size_t) (pEqual - pValue), pSpec->pName) != 0
		    || copy_remote (pOp->Remote, pEqual + 1, strlen (pEqual + 1), 0, pSpec->pName) != 0)
		{
			return -1;
		}
		break;
	}
	}

	pOptions->nSdOps++;

	return 0;
}

/* Read a decimal number. Returns -1 if it is not a number or is out of range */
static int parse_number (const char *pValue, unsigned nMin, unsigned nMax, unsigned *pnNumber)
{
	size_t ulLength = strlen (pValue);
	if (   ulLength == 0
	    || ulLength > 10
	    || strspn (pValue, "0123456789") != ulLength)
	{
		return -1;
	}

	unsigned long long ullNumber = strtoull (pValue, NULL, 10);
	if (ullNumber < nMin || ullNumber > nMax)
	{
		return -1;
	}

	*pnNumber = (unsigned) ullNumber;

	return 0;
}

/* After an error in the form of the command line, tell how to show the usage */
static void show_usage_hint (void)
{
	msg_error ("Run gantry without arguments to see the options\n");
}

/* 1 if the option name pName is the same as the first ulLength characters of pArg (not case-sensitive) */
static int is_name (const char *pName, const char *pArg, size_t ulLength)
{
	return strlen (pName) == ulLength && strncasecmp (pName, pArg, ulLength) == 0;
}

/* Read and store the value pValue of the option pSpec (what follows ':', or NULL if there is none). Returns 0 on
 * success */
static int set_option (TOptions *pOptions, const TOptionSpec *pSpec, const char *pValue)
{
	char *pField = (char *) pOptions + pSpec->ulOffset;

	switch (pSpec->Type)
	{
	case OPTION_FLAG:
		if (pValue)
		{
			msg_error ("--%s takes no value\n", pSpec->pName);
			return -1;
		}

		*(int *) pField = 1;
		break;

	case OPTION_NUMBER:
		if (!pValue)
		{
			if (!pSpec->bValueOptional)
			{
				msg_error ("--%s needs a value (--%s:VALUE)\n", pSpec->pName, pSpec->pName);
				return -1;
			}

			*(unsigned *) pField = pSpec->nDefault;
		}
		else if (parse_number (pValue, pSpec->nMin, pSpec->nMax, (unsigned *) pField) != 0)
		{
			msg_error ("Invalid value for --%s: \"%s\" (%u to %u)\n",
			           pSpec->pName, pValue, pSpec->nMin, pSpec->nMax);
			if (pSpec->ulOffset == OFFSET (nMonitorSecs))
			{
				msg_error ("To monitor until Ctrl+C, give --monitor without a number\n");
			}
			return -1;
		}
		break;

	case OPTION_LINE:
		if (!pValue || strcasecmp (pValue, "dtr") == 0)
		{
			*(TSerialLine *) pField = SERIAL_DTR;
		}
		else if (strcasecmp (pValue, "rts") == 0)
		{
			*(TSerialLine *) pField = SERIAL_RTS;
		}
		else
		{
			msg_error ("Invalid value for --%s: \"%s\" (dtr or rts)\n", pSpec->pName, pValue);
			return -1;
		}
		break;
	}

	if (pSpec->ulAlsoSet != NO_ALSO_SET)
	{
		*(int *) ((char *) pOptions + pSpec->ulAlsoSet) = 1;
	}

	return 0;
}

/* Read pArg, which follows "--" ("NAME" or "NAME:VALUE"). Returns 0 on success */
static int parse_option (TOptions *pOptions, const char *pArg)
{
	const char *pColon = strchr (pArg, ':');
	size_t ulNameLength = pColon ? (size_t) (pColon - pArg) : strlen (pArg);
	const char *pValue = pColon ? pColon + 1 : NULL;

	for (size_t i = 0; i < sizeof SdOpSpecs / sizeof SdOpSpecs[0]; i++)
	{
		if (is_name (SdOpSpecs[i].pName, pArg, ulNameLength))
		{
			return add_sd_op (pOptions, &SdOpSpecs[i], pValue);
		}
	}

	for (size_t i = 0; i < sizeof Specs / sizeof Specs[0]; i++)
	{
		if (is_name (Specs[i].pName, pArg, ulNameLength))
		{
			return set_option (pOptions, &Specs[i], pValue);
		}
	}

	msg_error ("Unknown option: --%s\n", pArg);
	show_usage_hint ();

	return -1;
}

/* Read the arguments in order. Returns 0 on success */
static int parse_arguments (TOptions *pOptions, int nArgC, char **ppArgV)
{
	for (int i = 0; i < nArgC; i++)
	{
		const char *pArg = ppArgV[i];

		if (pArg[0] == '-' && pArg[1] == '-')
		{
			if (parse_option (pOptions, pArg + 2) != 0)
			{
				return -1;
			}
		}
		else if (pArg[0] == '-' || pArg[0] == '\0')
		{
			msg_error ("Invalid argument: \"%s\" (options start with \"--\")\n", pArg);
			show_usage_hint ();
			return -1;
		}
		else if (!pOptions->pSerialPort)
		{
			pOptions->pSerialPort = pArg;
		}
		else if (!pOptions->pKernelFile)
		{
			pOptions->pKernelFile = pArg;
		}
		else
		{
			msg_error ("Unexpected argument: \"%s\" (only one kernel; put a path with spaces in quotes)\n", pArg);
			show_usage_hint ();
			return -1;
		}
	}

	if (!pOptions->pSerialPort)
	{
		msg_error ("No serial port given\n");
		show_usage_hint ();
		return -1;
	}

	return 0;
}

/* Check that nothing is given that cannot be used with --baudscan (it only checks speeds, so there is no kernel and
 * no SD card operation, and it switches the speed itself each time). Returns 0 if it is all right */
static int check_baudscan (const TOptions *pOptions)
{
	const char *pWith = pOptions->pKernelFile ? "a kernel"
	                  : pOptions->nSdOps > 0 ? "SD card operations"
	                  : pOptions->bMonitor ? "--monitor"
	                  : pOptions->nXferBaud != 0 ? "--xferbaud" : NULL;
	if (pWith)
	{
		msg_error ("--baudscan cannot be used with %s\n", pWith);
		return -1;
	}

	/* Only speeds from which the restart signal can bring the bootloader back to --bootbaud are tried (baudscan.h) */
	if (!loader_can_restart_from (BAUDSCAN_MAX_BAUD, pOptions->nBootBaud))
	{
		msg_error ("--bootbaud %u is too fast for --baudscan, which tries speeds up to %u\n", pOptions->nBootBaud,
		           BAUDSCAN_MAX_BAUD);
		return -1;
	}

	return 0;
}

/*
 * An --xferbaud from which the restart signal of the next gantry cannot bring the bootloader back to the start speed is
 * accepted, for slow lines, but with a warning. This does not apply when a kernel is started, because the bootloader
 * goes back to the start speed before it jumps
 */
static void warn_slow_xfer_baud (const TOptions *pOptions)
{
	unsigned nBootBaud = pOptions->nBootBaud;
	if (pOptions->nXferBaud != nBootBaud && !loader_can_restart_from (pOptions->nXferBaud, nBootBaud))
	{
		msg_error ("Warning: after --xferbaud %u, the next gantry may need --reset (not with a speed above %u)\n",
		           pOptions->nXferBaud, (unsigned) ((unsigned long long) nBootBaud * 5 / 4));
	}
}

int options_parse (TOptions *pOptions, int nArgC, char **ppArgV)
{
	memset (pOptions, 0, sizeof *pOptions);
	pOptions->nBootBaud = DEFAULT_BOOT_BAUD;

	if (nArgC == 0)
	{
		printf ("%s", Usage);
		return -1;
	}

	if (   parse_arguments (pOptions, nArgC, ppArgV) != 0
	    || (pOptions->bBaudScan && check_baudscan (pOptions) != 0))
	{
		return -1;
	}

	if (pOptions->nXferBaud == 0)
	{
		pOptions->nXferBaud = pOptions->nBootBaud;
	}
	warn_slow_xfer_baud (pOptions);

	/* With none of these, there is nothing to do. The bootloader starts a kernel only after the end of it (the EOF
	 * record) */
	if (!options_use_loader (pOptions) && !pOptions->bReset && !pOptions->bMonitor)
	{
		msg_error ("Nothing to do: give a kernel, an SD card operation, --baudscan, --monitor or --reset\n");
		show_usage_hint ();
		return -1;
	}

	/* With SD card operations that do not start a kernel, --monitor does nothing */
	if (pOptions->nSdOps > 0 && !pOptions->pKernelFile)
	{
		pOptions->bMonitor = 0;
	}

	return 0;
}

int options_use_loader (const TOptions *pOptions)
{
	return pOptions->pKernelFile || pOptions->nSdOps > 0 || pOptions->bBaudScan;
}
