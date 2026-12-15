/*
 * errtext.h - The text for each error name (the log on the bootloader's screen and the output of gantry use the same
 * text)
 *
 * Only the two error.c files, one in the bootloader and one in gantry, include this file. The tables are static const,
 * so any other file that includes it gets warnings about unused tables.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef ERRTEXT_H
#define ERRTEXT_H

#include "protocol.h"

/*
 * The text for each error name ("#ERR:<name>"). In the text, "%v" is replaced with the value of the error, and "%c"
 * with the value of the command character, followed by " ('<character>')" if it is printable
 */
typedef struct
{
	const char		*pName;
	const char		*pText;
}
TErrorText;

static const TErrorText ErrorTexts[] =
{
	/* Transfer */
	{"checksum",	"bad record checksum"},
	{"record",		"bad record of type %v"},
	{"address",		"address %v not writable"},
	{"size",		"received %v bytes, not the announced size"},
	{"empty",		"no data"},
	{"entry",		"start address %v outside the data"},

	/* Start (happens only when a 64-bit image starts a 32-bit kernel, but every image has it) */
	{"el",			"32-bit kernel needs EL2, not EL%v"},

	/* loaderapp in cmdline.txt, and 'Z' for a kernel whose name tells its bitness */
	{"bits",		"this bootloader cannot start a %v-bit kernel"},

	/* Commands */
	{"command",		"unexpected command %c"},
	{"number",		"bad number for command %c"},
	{"name",		"bad name for command %c"},

	/* UART */
	{"overrun",		"characters lost (overrun)"},
	{"framing",		"framing error (baud mismatch?)"},
	{"break",		"break received"},

	/* SD card */
	{"nofile",		"no such file or folder"},
	{"path",		"invalid path"},
	{"exist",		"already exists"},
	{"denied",		"folder not empty, read-only, or no room"},
	{"sd",			"SD card error %v"},
	{"fs",			"file system error %v"},
	{"large",		"file too large (%v bytes)"},
	{"layout",		"data not contiguous"},
	{"verify",		"read-back differs (CRC-32 %v)"},
};

/* Words added after the text (only for common error values) */

/* For "sd", by the kind of error (the hundreds digit of the number; SD_ERROR_* in protocol.h) */
static const char *const SdErrorKinds[] =
{
	[SD_ERROR_NO_CARD]			= " (no card)",
	[SD_ERROR_CMD_TIMEOUT]		= " (card did not answer)",
	[SD_ERROR_CMD]				= " (command error)",
	[SD_ERROR_DATA]				= " (data error)",
	[SD_ERROR_NOT_READY]		= " (card not ready)",
};

/* FS_ERROR_NO_FILESYSTEM for "fs" */
#define FS_NO_FILESYSTEM_TEXT	" (no FAT file system)"

#endif
