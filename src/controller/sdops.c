/*
 * sdops.c - SD card operations. See sdops.h
 *
 * Writing (--sdput) is in sdput.c, reading (--sdget) in sdget.c, --sdput and --sdget of folders and --sdsync in
 * sdtree.c, --screenshot in screenshot.c, sending commands and checking responses in sdlink.c, and telling paths apart
 * in sdpath.c.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "sdops.h"
#include "protocol.h"
#include "loader.h"
#include "sdlink.h"
#include "sdput.h"
#include "sdget.h"
#include "sdpath.h"
#include "sys.h"
#include "screenshot.h"
#include "msg.h"
#include <stdio.h>
#include <string.h>

/* LOCAL of --sdsync must be a folder on the PC, and REMOTE must not be the root folder (because everything on the
 * card that is not on the PC would be deleted). Returns 0 if it is all right, or prints the error and returns -1 */
static int check_sync (const TSdOp *pOp)
{
	if (!sys_is_folder (pOp->Local))
	{
		msg_error ("--sdsync: %s is not a folder on this PC (use --sdput for a file)\n", pOp->Local);
		return -1;
	}

	if (strspn (pOp->Remote, "/") == strlen (pOp->Remote))
	{
		msg_error ("--sdsync: not allowed for the root folder, where it could delete the boot files (use --sdput)\n");
		return -1;
	}

	return 0;
}

/* Read and check the PC side of one operation (does nothing except for --sdput and --sdsync). Returns 0 on success */
static int prepare_op (const TOptions *pOptions, const TSdOp *pOp, TSdLocal *pLocal)
{
	if (pOp->Type != SDOP_PUT && pOp->Type != SDOP_SYNC)
	{
		return 0;
	}

	if (pOp->Type == SDOP_SYNC && check_sync (pOp) != 0)
	{
		return -1;
	}

	/* If LOCAL is a folder, everything in it */
	if (sys_is_folder (pOp->Local))
	{
		return sdtree_prepare (&pLocal->Tree, pOptions, pOp);
	}

	return sdput_prepare (&pLocal->File, pOptions, "--sdput", pOp->Local, pOp->Remote, 0);
}

int sdops_prepare (const TOptions *pOptions, TSdLocal *pLocals)
{
	memset (pLocals, 0, SD_OPS_MAX * sizeof *pLocals);

	int nResult = 0;
	for (unsigned i = 0; nResult == 0 && i < pOptions->nSdOps; i++)
	{
		nResult = prepare_op (pOptions, &pOptions->SdOps[i], &pLocals[i]);
	}

	return nResult;
}

void sdops_free (TSdLocal *pLocals)
{
	for (unsigned i = 0; i < SD_OPS_MAX; i++)
	{
		file_free (&pLocals[i].File);
		sdtree_free (&pLocals[i].Tree);
	}
}

/* --sdinfo. What is shown is the log line that the bootloader sends before the response (the value of "#INFO:" is
 * not used) */
static int do_info (TLink *pLink)
{
	return sdlink_command (pLink, CMD_SD_INFO, NULL, "#INFO:", SD_COMMAND_TIMEOUT_MS, NULL, 0, "SD card info", "");
}

/*
 * Write the FAT date ulDate and time ulTime to pBuffer as "YYYY-MM-DD hh:mm:ss". If the date is 0 (made by a tool that
 * does not set it), "---------- --:--:--" of the same width
 */
static void format_fat_time (char *pBuffer, size_t ulSize, unsigned long ulDate, unsigned long ulTime)
{
	if (ulDate == 0)
	{
		snprintf (pBuffer, ulSize, "---------- --:--:--");
		return;
	}

	snprintf (pBuffer, ulSize, "%04lu-%02lu-%02lu %02lu:%02lu:%02lu",
	          1980 + ((ulDate >> 9) & 127), (ulDate >> 5) & 15, ulDate & 31,
	          (ulTime >> 11) & 31, (ulTime >> 5) & 63, (ulTime & 31) * 2);
}

/* Write the FAT attributes nAttrib to pBuffer as 5 characters in the order of Mode in PowerShell (d a r h s, '-' for
 * those that are not set) */
static void format_attributes (char *pBuffer, unsigned nAttrib)
{
	pBuffer[0] = nAttrib & SD_ATTR_DIR ? 'd' : '-';
	pBuffer[1] = nAttrib & SD_ATTR_ARCHIVE ? 'a' : '-';
	pBuffer[2] = nAttrib & SD_ATTR_READ_ONLY ? 'r' : '-';
	pBuffer[3] = nAttrib & SD_ATTR_HIDDEN ? 'h' : '-';
	pBuffer[4] = nAttrib & SD_ATTR_SYSTEM ? 's' : '-';
	pBuffer[5] = '\0';
}

/* One line of --sdls (date and time, attributes, size or the folder mark, name) */
static int print_entry (void *pContext, const TSdEntry *pEntry)
{
	(void) pContext;

	char Time[20];
	char Attributes[6];
	format_fat_time (Time, sizeof Time, pEntry->ulDate, pEntry->ulTime);
	format_attributes (Attributes, pEntry->nAttrib);

	if (pEntry->nAttrib & SD_ATTR_DIR)
	{
		printf ("  %s  %s  %10s  %s/\n", Time, Attributes, "<DIR>", pEntry->pName);
	}
	else
	{
		printf ("  %s  %s  %10lu  %s\n", Time, Attributes, pEntry->ulSize, pEntry->pName);
	}

	return 0;
}

/* --sdls[:REMOTE] */
static int do_list (TLink *pLink, const TSdOp *pOp)
{
	int nResult = sdlink_list (pLink, pOp->Remote, 1, print_entry, NULL);
	fflush (stdout);

	return nResult;
}

/*
 * --sdget:REMOTE[=LOCAL]. First uses 'T' to see whether REMOTE is a file or a folder (for a folder, everything in it is
 * read). The line with the result ("Read ...") is printed after LOCAL has been written
 */
static int do_get (TLink *pLink, const TSdOp *pOp)
{
	/* The root folder is always a folder ('T' rejects "/" with "path") */
	TSdRemoteState State = SD_REMOTE_FOLDER;
	if (strcmp (pOp->Remote, "/") != 0 && sdlink_probe (pLink, pOp->Remote, &State, "SD card read") != 0)
	{
		return -1;
	}

	switch (State)
	{
	case SD_REMOTE_FILE:
		return sdget_file (pLink, pOp->Remote, pOp->Local);

	case SD_REMOTE_FOLDER:
		if (strcmp (pOp->Local, SDGET_SHOW) == 0)
		{
			msg_error ("Cannot show %s: it is a folder (--sdls lists it)\n", pOp->Remote);
			return -1;
		}
		return sdtree_get (pLink, pOp->Remote, pOp->Local);

	default:
		msg_error ("SD card read: no such file or folder: %s\n", pOp->Remote);
		return -1;
	}
}

/* --sddel:REMOTE. A boot file is refused without --force. No backup is made (if you need a copy, use --sdget first).
 * If it does not exist, 'D' returns "#ERR:nofile" */
static int do_delete (TLink *pLink, const TSdOp *pOp, int bForce)
{
	if (sdpath_is_boot_file (pOp->Remote) && !bForce)
	{
		msg_error ("Not deleting %s: the Pi may need it to start (--force deletes it anyway)\n",
		           pOp->Remote);
		return -1;
	}

	return sdlink_delete (pLink, pOp->Remote);
}

/* --sdmv:OLD=NEW. Renames within the same card (including a move to another folder).
 * There is no backup, because the contents do not change */
static int do_rename (TLink *pLink, const TSdOp *pOp, int bForce)
{
	if (sdpath_is_boot_file (pOp->Remote) && !bForce)
	{
		msg_error ("Not moving %s: the Pi may need it to start (--force moves it anyway)\n",
		           pOp->Remote);
		return -1;
	}

	/* Also refused if the new name is a boot file (it would be used to boot without its contents having been
	 * checked) */
	if (sdpath_is_boot_file (pOp->Remote2) && !bForce)
	{
		msg_error ("Not moving %s to %s: the Pi may use it to start (--force moves it anyway)\n", pOp->Remote,
		           pOp->Remote2);
		return -1;
	}

	/* The bootloader reads "old\nnew\n", split at the line feeds (loader_send adds the last '\n') */
	char Argument[2 * SD_PATH_MAX + 4];
	snprintf (Argument, sizeof Argument, "%s\n%s", pOp->Remote, pOp->Remote2);

	if (loader_send (pLink, CMD_SD_RENAME, Argument) != 0)
	{
		return -1;
	}

	/* "exist" is about the new name. For the other errors (including "nofile", which also comes when the folder of
	 * the new name does not exist), it is not known which name is meant, so both are shown (in the same form as the
	 * error line on the screen) */
	TLinkResult Result = link_wait_reply (pLink, "#REN:ok", SD_COMMAND_TIMEOUT_MS, NULL, 0);
	char Both[2 * SD_PATH_MAX + 8];
	snprintf (Both, sizeof Both, "%s -> %s", pOp->Remote, pOp->Remote2);
	const char *pShown = Both;
	if (Result == LINK_REJECTED && strcmp (pLink->ErrorName, "exist") == 0)
	{
		pShown = pOp->Remote2;
	}

	return sdlink_check (Result, pLink, "SD card rename", pShown);
}

/* --sdput:LOCAL=REMOTE (if LOCAL is a folder, everything in it) */
static int do_put (TSdSession *pSession, const TSdOp *pOp, const TSdLocal *pLocal)
{
	return pLocal->Tree.ulCount > 0 ? sdtree_put (pSession, &pLocal->Tree)
	                                : sdput_put (pSession, pOp->Local, pOp->Remote, &pLocal->File);
}

/* --sdsync:LOCAL=REMOTE. Writes first, then deletes what is not on the PC */
static int do_sync (TSdSession *pSession, const TSdLocal *pLocal)
{
	return sdtree_put (pSession, &pLocal->Tree) == 0 ? sdtree_prune (pSession->pLink, &pLocal->Tree) : -1;
}

/* Do one operation. Returns 0 on success, or prints the error and returns -1 */
static int run_op (TSdSession *pSession, const TSdOp *pOp, int bForce, const TSdLocal *pLocal)
{
	TLink *pLink = pSession->pLink;

	switch (pOp->Type)
	{
	case SDOP_INFO:			return do_info (pLink);
	case SDOP_LIST:			return do_list (pLink, pOp);
	case SDOP_GET:			return do_get (pLink, pOp);
	case SDOP_PUT:			return do_put (pSession, pOp, pLocal);
	case SDOP_SYNC:			return do_sync (pSession, pLocal);
	case SDOP_DELETE:		return do_delete (pLink, pOp, bForce);
	case SDOP_RENAME:		return do_rename (pLink, pOp, bForce);
	case SDOP_MKDIR:		return sdlink_make_folder (pLink, pOp->Remote);
	case SDOP_SCREENSHOT:	return screenshot_take (pLink, pOp->Local);
	}

	return -1;
}

int sdops_run (TLink *pLink, const TOptions *pOptions, const TSdLocal *pLocals)
{
	TSdSession Session = {pLink, 0};

	for (unsigned i = 0; i < pOptions->nSdOps; i++)
	{
		if (run_op (&Session, &pOptions->SdOps[i], pOptions->bForce, &pLocals[i]) != 0)
		{
			return -1;
		}
	}

	if (Session.bRebootNeeded)
	{
		printf ("The new config.txt, cmdline.txt or kernel*.img takes effect after the Pi is reset"
		        " (by --reset, or by turning its power off and on)\n");
		fflush (stdout);
	}

	return 0;
}
