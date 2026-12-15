/*
 * sd.h - The SD card (SDHCI; for the differences between models, see the top of sd.c)
 *
 * sd_open () initializes the card (for RASPPI 1 to 3, after switching the GPIO pins to the EMMC), and sd_close ()
 * resets the EMMC (for RASPPI 1 to 3, it also sets the GPIO pins back). Interrupts and DMA are not used. Blocks (512
 * bytes) are read one at a time, and consecutive blocks are written together (CMD25).
 *
 * An error number is the kind (SD_ERROR_*) x 100 + the number of the command where the error occurred ("#ERR:sd
 * <number>"; SD_ERROR_CODE).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef SD_H
#define SD_H

#include "io.h"
#include "protocol.h"	/* SD_ERROR_*, the kinds of errors */

#define SD_BLOCK_SIZE	512

/* The error number (from the kind nKind and nCommand, the number of the command where the error occurred) */
#define SD_ERROR_CODE(nKind, nCommand)	((nKind) * 100 + (nCommand))

/* Switch the GPIO pins to the EMMC and initialize the card. Returns 0 on success, or the error number (call
 * sd_close () later even after an error) */
int sd_open (void);

/* Reset the EMMC and set the GPIO pins back to their values before sd_open () (does nothing if it is not open) */
void sd_close (void);

int sd_is_open (void);			/* nonzero after sd_open () has succeeded */

/* Read one block (512 bytes), or write nCount blocks from nBlock on (waits until the card has finished writing).
 * pBuffer does not have to be 4-byte aligned. Returns 0 on success, or the error number */
int sd_read_block (u32 nBlock, u8 *pBuffer);
int sd_write_blocks (u32 nBlock, unsigned nCount, const u8 *pBuffer);

unsigned sd_last_error (void);	/* the last error number (0 if none) */

#endif
