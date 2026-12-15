/*
 * card.h - Preparing to read and write files on the SD card (uses FatFs and sd.c together)
 *
 * card_open () opens and mounts the SD card, and card_close () closes it at the end (and sets the GPIO pins back).
 * Functions that take a TLoaderError return 0 on success; on an error, they close the SD card, store the error in
 * *pError and return -1.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef CARD_H
#define CARD_H

#include "board.h"
#include "io.h"
#include "error.h"
#include "ff.h"

#define CARD_BUFFER			((u8 *) SD_BUFFER_BASE)		/* where the contents of a file are placed (up to
														 * SD_BUFFER_SIZE) */
#define CARD_CHUNK_SIZE		0x10000		/* how much is read or written at a time; this is also how often the progress
										 * is drawn */

int card_open (TLoaderError *pError);
void card_close (void);

/* Check Result, the result of FatFs (0 for FR_OK) */
int card_check (FRESULT Result, TLoaderError *pError);

/* Size and free space (call it after opening) */
typedef struct
{
	const char	*pType;				/* "FAT32" and so on */
	unsigned	nClusterBytes;
	unsigned	nClusters;
	unsigned	nFreeClusters;
}
TCardSpace;

int card_get_space (TCardSpace *pSpace, TLoaderError *pError);

/* Call card_open (), and open the file pPath for reading */
int card_open_file (FIL *pFile, const char *pPath, TLoaderError *pError);

/*
 * Read the whole open file pFile from the start, and close the file and the SD card. The contents are placed at pKeep,
 * or discarded if it is NULL (the start of CARD_BUFFER is used). The progress (pAction, pPath) is drawn at each read.
 * If pnCRC is given, the CRC-32 of the contents is stored there
 */
int card_read_file (FIL *pFile, u8 *pKeep, const char *pAction, const char *pPath, u32 *pnCRC, TLoaderError *pError);

/* The date and time (in FAT form) for the files and folders written after this */
void card_set_time (u32 nFatTime);

#endif
