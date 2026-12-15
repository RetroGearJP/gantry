/*
 * sdlink.c - Sends SD card commands and checks the responses. See sdlink.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "sdlink.h"
#include "loader.h"
#include "error.h"
#include "sys.h"
#include "msg.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

#define BANNER_TIMEOUT_MS	3000	/* the ready mark after an error */
#define LINE_TIMEOUT_MS		5000	/* the next line of 'L' */

#define ENTRY_HEAD			"#ENT:"	/* start of an entry line of 'L' */

/* Print an error of the bootloader with the name of the operation (pWhat) */
static void report_reject (const TLink *pLink, const char *pWhat, const char *pRemote)
{
	/* Errors that show the path after the text */
	static const struct
	{
		const char	*pName;
		const char	*pText;
	}
	PathErrors[] =
	{
		{"nofile",	"no such file or folder"},
		{"path",	"the bootloader refused the path"},
		{"exist",	"already exists"},
		{"denied",	"refused (folder not empty, read-only, or no room)"},
	};

	const char *pName = pLink->ErrorName;

	for (size_t i = 0; i < sizeof PathErrors / sizeof PathErrors[0]; i++)
	{
		if (strcmp (pName, PathErrors[i].pName) == 0)
		{
			msg_error ("%s: %s: %s\n", pWhat, PathErrors[i].pText, pRemote);
			return;
		}
	}

	if (strcmp (pName, "noscreen") == 0)
	{
		msg_error ("%s: the bootloader has no screen (no display was found when it started)\n", pWhat);
	}
	else if (strncmp (pName, "large ", 6) == 0)
	{
		msg_error ("%s: too large (%s bytes; the limit is %u MB): %s\n", pWhat, pName + 6,
		           SD_BUFFER_SIZE / 0x100000, pRemote);
	}
	else if (strncmp (pName, "sd ", 3) == 0 || strncmp (pName, "fs ", 3) == 0)
	{
		msg_error ("%s: %s; see \"SD card error numbers\" in docs/bootloader.md\n", pWhat, error_describe (pName));
	}
	else
	{
		msg_error ("%s: %s\n", pWhat, error_describe (pName));
	}
}

int sdlink_check (TLinkResult Result, const TLink *pLink, const char *pWhat, const char *pRemote)
{
	switch (Result)
	{
	case LINK_OK:
		return 0;

	case LINK_REJECTED:
		report_reject (pLink, pWhat, pRemote);
		break;

	case LINK_TIMEOUT:
		msg_error ("%s: no answer from the bootloader\n", pWhat);
		break;

	case LINK_INCOMPATIBLE:
		/* The ready mark after the restart has a different protocol version (the bootloader was replaced in the
		 * middle, for example; this hardly ever happens) */
		loader_report_incompatible (pLink, pWhat);
		break;

	default:	/* LINK_FAILED: port error (already printed) */
		break;
	}

	return -1;
}

int sdlink_command (TLink *pLink, char cCommand, const char *pArgument, const char *pReply, unsigned nMillis,
                    char *pValue, size_t ulValueSize, const char *pWhat, const char *pRemote)
{
	if (loader_send (pLink, cCommand, pArgument) != 0)
	{
		return -1;
	}

	return sdlink_check (link_wait_reply (pLink, pReply, nMillis, pValue, ulValueSize), pLink, pWhat, pRemote);
}

int sdlink_restart (TLink *pLink, const char *pWhat)
{
	if (loader_restart (pLink, BANNER_TIMEOUT_MS) != LINK_OK)
	{
		msg_error ("%s: the bootloader did not start again after the error\n", pWhat);
		return -1;
	}

	return 0;
}

int sdlink_parse_stat (const char *pValue, TSdEntry *pEntry, const char *pWhat)
{
	pEntry->pName = NULL;
	if (sscanf (pValue, "%lu 0x%x %lu %lu", &pEntry->ulSize, &pEntry->nAttrib, &pEntry->ulDate, &pEntry->ulTime) != 4)
	{
		msg_error ("%s: unexpected answer \"#STAT:%s\"\n", pWhat, pValue);
		return -1;
	}

	return 0;
}

int sdlink_probe (TLink *pLink, const char *pRemote, TSdRemoteState *pState, const char *pWhat)
{
	if (loader_send (pLink, CMD_SD_STAT, pRemote) != 0)
	{
		return -1;
	}

	char Value[96];
	TLinkResult Result = link_wait_reply (pLink, "#STAT:", SD_COMMAND_TIMEOUT_MS, Value, sizeof Value);
	if (Result == LINK_REJECTED && strcmp (pLink->ErrorName, "nofile") == 0)
	{
		*pState = SD_REMOTE_MISSING;
		return sdlink_restart (pLink, pWhat);
	}

	TSdEntry Entry;
	if (sdlink_check (Result, pLink, pWhat, pRemote) != 0 || sdlink_parse_stat (Value, &Entry, pWhat) != 0)
	{
		return -1;
	}

	*pState = Entry.nAttrib & SD_ATTR_DIR ? SD_REMOTE_FOLDER : SD_REMOTE_FILE;

	return 0;
}

/* Read an entry line of 'L', "#ENT:<size> 0x<attributes> <date> <time> <name>" (pName points into pLine). Returns 0
 * on success, or -1 if the form is wrong (prints nothing) */
static int parse_entry (const char *pLine, TSdEntry *pEntry)
{
	const char *pValue = pLine + strlen (ENTRY_HEAD);
	int nNameAt = -1;
	if (   strncmp (pLine, ENTRY_HEAD, strlen (ENTRY_HEAD)) != 0
	    || sscanf (pValue, "%lu 0x%x %lu %lu %n", &pEntry->ulSize, &pEntry->nAttrib, &pEntry->ulDate,
	               &pEntry->ulTime, &nNameAt) < 4
	    || nNameAt < 0 || pValue[nNameAt] == '\0')
	{
		return -1;
	}

	pEntry->pName = pValue + nNameAt;

	return 0;
}

int sdlink_list (TLink *pLink, const char *pRemote, int bShowLog, TSdEntryHandler *pHandler, void *pContext)
{
	if (loader_send (pLink, CMD_SD_LIST, pRemote) != 0)
	{
		return -1;
	}

	/* The line with the result ("Listed ...") arrives last before "#LIST:ok". When it is not to be printed, hold the
	 * lines and discard just that one */
	if (!bShowLog)
	{
		link_hold_log (pLink);
	}

	int nResult = 0;
	unsigned nTimeout = SD_COMMAND_TIMEOUT_MS;
	for (;;)
	{
		char Line[SD_PATH_MAX + 64];
		if (sdlink_check (link_read_line (pLink, Line, sizeof Line, nTimeout), pLink, "SD card list",
		                  pRemote[0] ? pRemote : "/") != 0)
		{
			nResult = -1;
			break;
		}

		if (strncmp (Line, "#LIST:ok", 8) == 0)
		{
			break;
		}

		TSdEntry Entry;
		if (parse_entry (Line, &Entry) != 0)
		{
			msg_error ("SD card list: unexpected line \"%s\"\n", Line);
			nResult = -1;
			break;
		}

		/* After an error too, skip everything through "#LIST:ok" (so that it does not mix with the next command) */
		if (nResult == 0)
		{
			nResult = (*pHandler) (pContext, &Entry);
		}

		nTimeout = LINE_TIMEOUT_MS;
	}

	if (!bShowLog)
	{
		link_show_held_log (pLink, nResult != 0);	/* on error, print all of them ("Listed ..." has not arrived) */
		link_drop_held_log (pLink);
	}

	return nResult;
}

int sdlink_make_folder (TLink *pLink, const char *pRemote)
{
	char Argument[SD_PATH_MAX + 24];
	snprintf (Argument, sizeof Argument, "%s\n%lu", pRemote, sdlink_fat_time ());

	return sdlink_command (pLink, CMD_SD_MKDIR, Argument, "#MKD:ok", SD_COMMAND_TIMEOUT_MS, NULL, 0,
	                       "SD card make folder", pRemote);
}

int sdlink_delete (TLink *pLink, const char *pRemote)
{
	return sdlink_command (pLink, CMD_SD_DELETE, pRemote, "#DEL:ok", SD_COMMAND_TIMEOUT_MS, NULL, 0,
	                       "SD card delete", pRemote);
}

unsigned long sdlink_fat_time (void)
{
	struct tm Time = {0};
	sys_local_time (&Time);
	if (Time.tm_year < 80 || Time.tm_mday < 1)
	{
		return 0x00210000UL;	/* 1980-01-01 00:00:00 */
	}

	return   (unsigned long) (Time.tm_year - 80) << 25
	       | (unsigned long) (Time.tm_mon + 1) << 21
	       | (unsigned long) Time.tm_mday << 16
	       | (unsigned long) Time.tm_hour << 11
	       | (unsigned long) Time.tm_min << 5
	       | (unsigned long) Time.tm_sec / 2;
}
