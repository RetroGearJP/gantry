/*
 * sdput.h - Writes a file to the SD card (--sdput)
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef SDPUT_H
#define SDPUT_H

#include "options.h"
#include "link.h"
#include "file.h"
#include <stddef.h>

/* State kept while the operations are done in the order given (made by sdops_run ()) */
typedef struct
{
	TLink	*pLink;
	int		bRebootNeeded;		/* a file that takes effect after a reboot was written */
}
TSdSession;

/*
 * Read pLocalName, the file on the PC to write, into pFile (call file_free () later). Refuses the path pRemote if it
 * cannot be written on the SD card, and checks the contents if it is a kernel*.img in the root folder (with --force, it
 * gives a warning and writes it). Returns 0 on success, or prints the error and returns -1. If bSkipEmpty (when writing
 * a folder), an empty file gets a warning and the return value is 1. Unless it succeeds, pFile is left empty.
 * pOption is the option that writes the file ("--sdput" or "--sdsync"), used to print an error
 */
int sdput_prepare (TFileData *pFile, const TOptions *pOptions, const char *pOption, const char *pLocalName,
                   const char *pRemote, int bSkipEmpty);

/*
 * Write pFile (the contents of the file pLocalName on the PC) to pRemote on the SD card (--sdput:LOCAL=REMOTE). Nothing
 * is written if pRemote already has the same contents. If pRemote does not exist, it is made. An existing file is
 * replaced after the bootloader has checked the new contents (no backup is made; if you need one, read the file with
 * --sdget first). If the file takes effect after a reboot, pSession->bRebootNeeded is set to 1. Returns 0 on success,
 * or prints the error and returns -1
 */
int sdput_put (TSdSession *pSession, const char *pLocalName, const char *pRemote, const TFileData *pFile);

#endif
