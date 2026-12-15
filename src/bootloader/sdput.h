/*
 * sdput.h - The commands that write a file to the SD card ('P' and 'W')
 *
 * 'P' decides the file to write, 'Z' and the records bring the data to SD_BUFFER_BASE, and 'W' writes it. The rules for
 * responses and errors are the same as in sdcmd.h.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef SDPUT_H
#define SDPUT_H

#include "io.h"
#include "error.h"
#include "ihex.h"

/* 'P': check whether the file exists (if not, 'W' makes it), return "#PUT:ready" (the address, the current size, the
 * free space), and keep the path (up to SD_PATH_MAX characters) */
int sdput_prepare (const char *pPath, TLoaderError *pError);

/* At the EOF of the transfer: check that the data received is continuous from SD_BUFFER_BASE, without gaps */
int sdput_check (const TTransferStats *pStats, TLoaderError *pError);

/* The path of the file of 'P' (used for errors in the log on the screen) */
const char *sdput_path (void);

/* 'W': write the data received to the file of 'P' with the date and time nFatTime (making it if it does not exist),
 * and read it back to check it.
 * If this fails, a file that was made is deleted. An existing file is replaced like this: the data is written to a
 * temporary file (SD_TEMP_NAME) in the same folder and checked, the old file is deleted, and the temporary file is
 * renamed (if it fails before the deletion, the old file stays) */
int sdput_write (const TTransferStats *pStats, u32 nFatTime, TLoaderError *pError);

#endif
