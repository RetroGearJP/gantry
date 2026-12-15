/*
 * options.h - The command line
 *
 * gantry (shows the usage)
 * gantry PORT [ --sd...[:VALUE] ... ] [ KERNEL ] [ --NAME[:VALUE] ... ] (the SD card operations are done first)
 * gantry PORT --baudscan ... (checks which speeds work; cannot be used with a kernel or SD card operations)
 * gantry PORT [ --reset[:dtr|rts] ] [ --monitor[:SECONDS] ] ... (without a kernel or SD card operations)
 * --verbose and --screenshot are for development and tests, and are not in the usage or docs/.
 * Option names are not case-sensitive.
 * PORT and KERNEL can be anywhere before or after the options (in this order).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef OPTIONS_H
#define OPTIONS_H

#include "protocol.h"		/* SD_PATH_MAX, the maximum length of a path on the SD card */
#include "sys.h"			/* TSerialLine */

#define SD_LOCAL_MAX	1023	/* maximum length of a path on the PC */
#define SD_OPS_MAX		32

/* SD card operations (--sd...; done in the order given) */
typedef enum
{
	SDOP_INFO,				/* --sdinfo */
	SDOP_LIST,				/* --sdls[:REMOTE] */
	SDOP_GET,				/* --sdget:REMOTE[=LOCAL] */
	SDOP_PUT,				/* --sdput:LOCAL=REMOTE */
	SDOP_SYNC,				/* --sdsync:LOCAL=REMOTE (writes like --sdput of a folder, and deletes what is not on the
							 * PC) */
	SDOP_DELETE,			/* --sddel:REMOTE */
	SDOP_RENAME,			/* --sdmv:OLD=NEW */
	SDOP_MKDIR,				/* --sdmkdir:REMOTE */
	SDOP_SCREENSHOT			/* --screenshot:FILE (saves the screen as PNG; does not use the SD card) */
}
TSdOpType;

typedef struct
{
	TSdOpType			Type;
	char				Remote[SD_PATH_MAX + 1];	/* path on the SD card (for SDOP_LIST, empty means the root
													 * folder) */
	char				Local[SD_LOCAL_MAX + 1];	/* file on the PC (GET, PUT, SYNC, SCREENSHOT) */
	char				Remote2[SD_PATH_MAX + 1];	/* destination of SDOP_RENAME */
}
TSdOp;

typedef struct
{
	const char			*pSerialPort;
	const char			*pKernelFile;	/* the kernel (hex or kernel*.img), or NULL if there is none */
	TSdOp				SdOps[SD_OPS_MAX];
	unsigned			nSdOps;
	int					bForce;			/* do not check kernel*.img, and delete or move boot files too */
	unsigned			nBootBaud;		/* --bootbaud: the speed of the bootloader after a reset, and of the
										 * application */
	unsigned			nXferBaud;		/* --xferbaud: the transfer speed (nBootBaud if not given; no switch if it is
										 * the same) */
	int					bReset;			/* --reset: reset the Pi first */
	TSerialLine			ResetLine;		/* the line that is wired to its RUN pin (DTR if not given) */
	int					bMonitor;		/* --monitor: show the output of the started program */
	unsigned			nMonitorSecs;	/* 0: does not end */
	int					bVerbose;		/* --verbose: make the bootloader write the verbose log to the log on the
										 * screen */
	int					bBaudScan;		/* --baudscan: check which speeds work (baudscan.h) */
}
TOptions;

/* Read and check the command line (nArgC and ppArgV without the program name). Returns 0 on success. On error, it
 * prints the error, or the usage if there are no arguments, and returns -1 */
int options_parse (TOptions *pOptions, int nArgC, char **ppArgV);

/* 1 if there is something to ask of the bootloader (a kernel, SD card operations, or --baudscan). If not, only
 * --reset and --monitor are done */
int options_use_loader (const TOptions *pOptions);

#endif
