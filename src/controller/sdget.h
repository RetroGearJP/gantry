/*
 * sdget.h - Reads a file on the SD card (--sdget)
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef SDGET_H
#define SDGET_H

#include "link.h"

#define SDGET_SHOW		"-"		/* LOCAL: print the contents instead of writing them to a file */

/*
 * Read the file pRemote on the SD card ('G') and write it to the file pLocal on the PC. The line with the result ("Read
 * ...") is printed after the file has been written. If pLocal is SDGET_SHOW, the contents are printed as they are after
 * the line with the result (with a line feed added if they do not end with one). Returns 0 on success, or prints the
 * error and returns -1
 */
int sdget_file (TLink *pLink, const char *pRemote, const char *pLocal);

#endif
