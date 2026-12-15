/*
 * sdtree.h - --sdput and --sdget of folders, and --sdsync
 *
 * If LOCAL of --sdput is a folder on the PC, its contents are written to the folder REMOTE with the same structure
 * (folders that do not exist are made). If REMOTE of --sdget is a folder on the SD card, its contents are read into the
 * folder LOCAL with the same structure. Each file is written and read in the same way as --sdput and --sdget of a file.
 * --sdsync writes in the same way as --sdput of a folder, and then deletes the files and folders under REMOTE that are
 * not on the PC.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef SDTREE_H
#define SDTREE_H

#include "options.h"
#include "link.h"
#include "sdput.h"
#include <stddef.h>

/* One entry to write */
typedef struct
{
	int				bFolder;		/* a folder (made if it does not exist); otherwise a file */
	int				bSkipped;		/* a file that is not written because it is empty (--sdsync does not delete the
									 * same name on the SD card) */
	char			*pLocal;		/* path on the PC */
	char			*pRemote;		/* path on the SD card */
}
TSdTreeEntry;

/* A folder to write: the entries in the order to write; the first one is the folder REMOTE */
typedef struct
{
	TSdTreeEntry	*pEntries;
	size_t			ulCount;
	size_t			ulAllocated;
}
TSdTree;

/*
 * Before touching the Pi, walk through everything in the folder pOp->Local on the PC, and store the entries in the
 * order to write in pTree, which must be empty (by name within a folder; empty files are skipped with a warning). Each
 * file is read and checked (sdput_prepare ()), but its contents are not kept. Returns 0 on success, or prints the error
 * and returns -1 (call sdtree_free () later in both cases)
 */
int sdtree_prepare (TSdTree *pTree, const TOptions *pOptions, const TSdOp *pOp);

/* Discard the entries and leave it empty */
void sdtree_free (TSdTree *pTree);

/* In the order of the entries, make the folders (nothing is done if they exist), and read the files again and write
 * them. Returns 0 on success */
int sdtree_put (TSdSession *pSession, const TSdTree *pTree);

/*
 * The second half of --sdsync: after sdtree_put (), delete the files and folders under the folder REMOTE that are not
 * in pTree (a folder after its contents). Names with characters other than printable ASCII, and read-only or system
 * ones, are not deleted but get a warning (the folders that contain them also stay). Returns 0 on success
 */
int sdtree_prune (TLink *pLink, const TSdTree *pTree);

/* Read the contents of the folder pRemote on the SD card into the folder pLocal on the PC (made if it does not
 * exist). Returns 0 on success */
int sdtree_get (TLink *pLink, const char *pRemote, const char *pLocal);

#endif
