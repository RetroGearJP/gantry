/*
 * sdops.h - SD card operations (--sdinfo, --sdls, --sdget, --sdput and others) and --screenshot
 *
 * For the options, see "SD card operations" in docs/controller.md.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef SDOPS_H
#define SDOPS_H

#include "options.h"
#include "link.h"
#include "file.h"
#include "sdtree.h"

/* The PC side of one operation, read and checked before touching the Pi (both are empty except for --sdput and
 * --sdsync) */
typedef struct
{
	TFileData	File;			/* the contents of LOCAL in --sdput:LOCAL */
	TSdTree		Tree;			/* if LOCAL is a folder (always for --sdsync), the entries in the order to write,
								 * instead of the contents */
}
TSdLocal;

/*
 * Before touching the Pi, read and check all the files on the PC for --sdput (the size, and the mark of the bootloader
 * for a kernel*.img in the root folder; if LOCAL is a folder, all the files in it). pLocals has SD_OPS_MAX elements.
 * Returns 0 on success, or prints the error and returns -1 (call sdops_free () later in both cases)
 */
int sdops_prepare (const TOptions *pOptions, TSdLocal *pLocals);

void sdops_free (TSdLocal *pLocals);

/* After the ready mark (and after switching the speed), do the operations in the order given. Returns 0 on success,
 * or prints the error and returns -1 (it stops there) */
int sdops_run (TLink *pLink, const TOptions *pOptions, const TSdLocal *pLocals);

#endif
