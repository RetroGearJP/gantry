/*
 * sdlink.h - Sends SD card commands and checks the responses (used by the --sd... operations and --screenshot)
 *
 * Functions that return an error print it before they return -1 (for "#ERR:" of the bootloader, with an explanation for
 * each name).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef SDLINK_H
#define SDLINK_H

#include "link.h"
#include "protocol.h"			/* SD_BUFFER_SIZE, the maximum size of a file */
#include <stddef.h>

#define SD_COMMAND_TIMEOUT_MS	10000	/* responses to 'I', 'L', 'P', 'D', 'N', 'M' and 'T' (including the
										 * initialization and the mount) */
#define SD_FILE_TIMEOUT_MS		180000	/* responses to 'G' and 'C' (the bootloader reads the whole file before it
										 * answers) */
#define SD_DATA_GAP_MS			5000	/* longest gap while the contents of 'G' and 'S' arrive */

/* FAT attributes (AM_* of FatFs) */
#define SD_ATTR_READ_ONLY		0x01
#define SD_ATTR_HIDDEN			0x02
#define SD_ATTR_SYSTEM			0x04
#define SD_ATTR_DIR				0x10	/* folder */
#define SD_ATTR_ARCHIVE			0x20

/* Print the result of a response (pWhat is the name of the operation, pRemote is the path). Does nothing and returns
 * 0 for LINK_OK */
int sdlink_check (TLinkResult Result, const TLink *pLink, const char *pWhat, const char *pRemote);

/*
 * Send cCommand with the argument pArgument, and wait up to nMillis for a response that starts with pReply. The value
 * of the response is stored in pValue (discarded if NULL). Returns 0 on success (pWhat and pRemote are used to print an
 * error)
 */
int sdlink_command (TLink *pLink, char cCommand, const char *pArgument, const char *pReply, unsigned nMillis,
                    char *pValue, size_t ulValueSize, const char *pWhat, const char *pRemote);

/* After an error ("#ERR:"), wait for the ready mark that the bootloader sends when it restarts (pWhat is used to
 * print an error). Returns 0 on success */
int sdlink_restart (TLink *pLink, const char *pWhat);

/* One file or folder on the SD card (an entry of 'L', or the answer to 'T') */
typedef struct
{
	unsigned long	ulSize;
	unsigned		nAttrib;		/* SD_ATTR_* */
	unsigned long	ulDate;			/* FAT date and time (0 if not set) */
	unsigned long	ulTime;
	const char		*pName;			/* the name in the folder for 'L' (NULL for 'T') */
}
TSdEntry;

/* Read the value of "#STAT:" (pWhat is the name of the operation, used to print an error). Returns 0 on success */
int sdlink_parse_stat (const char *pValue, TSdEntry *pEntry, const char *pWhat);

/* What 'T' found at a path on the SD card */
typedef enum
{
	SD_REMOTE_FILE,				/* there is a file */
	SD_REMOTE_FOLDER,			/* there is a folder */
	SD_REMOTE_MISSING			/* there is nothing ("nofile") */
}
TSdRemoteState;

/*
 * Use 'T' to check whether pRemote exists, and store the result in *pState. If it does not exist, this is after an
 * error, so it waits for the restart before it returns ('T' for a missing file leaves a line in the log on the screen
 * only with --verbose). Returns 0 on success. Other errors are printed (pWhat is the name of the operation that needs
 * the result), and it returns -1
 */
int sdlink_probe (TLink *pLink, const char *pRemote, TSdRemoteState *pState, const char *pWhat);

/* Called by sdlink_list () for each entry. If it returns a value other than 0, the rest of the entries are skipped
 * and sdlink_list () returns that value */
typedef int TSdEntryHandler (void *pContext, const TSdEntry *pEntry);

/*
 * Read the contents of the folder pRemote (the root folder if empty) with 'L', and call pHandler for each entry. The
 * line with the result ("Listed ...") is printed if bShowLog, and discarded if not (other log lines are printed).
 * Returns 0 on success, or prints the error and returns -1 (a value from pHandler is returned as it is)
 */
int sdlink_list (TLink *pLink, const char *pRemote, int bShowLog, TSdEntryHandler *pHandler, void *pContext);

/* Make the folder pRemote ('M'; the time of the PC is sent for its date and time). Returns 0 on success */
int sdlink_make_folder (TLink *pLink, const char *pRemote);

/* Delete the file or empty folder pRemote ('D'). Returns 0 on success */
int sdlink_delete (TLink *pLink, const char *pRemote);

/* The current time as a FAT date and time (date << 16 | time; sent with 'W' and 'M') */
unsigned long sdlink_fat_time (void);

#endif
