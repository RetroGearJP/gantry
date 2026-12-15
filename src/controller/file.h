/*
 * file.h - Reads and writes whole files on the PC (hex files, LOCAL of --sdput and --sdget, the PNG of --screenshot)
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef FILE_H
#define FILE_H

#include <stddef.h>
#include <stdio.h>

/* The contents of a file that was read */
typedef struct
{
	unsigned char	*pData;			/* from malloc; one '\0' is added at the end (not counted in ulSize) */
	size_t			ulSize;
}
TFileData;

/*
 * Read all of pFileName into pFile (call file_free () later). If ulMaxSize is not 0, reading stops for a file larger
 * than that. Returns 0 on success, 1 if the file is larger than ulMaxSize (prints nothing), or prints the error and
 * returns -1. Unless it succeeds, pFile is left empty
 */
int file_read (TFileData *pFile, const char *pFileName, size_t ulMaxSize);

/* Discard the contents and leave it empty */
void file_free (TFileData *pFile);

/* Write to pFileName (an existing file is overwritten). Returns 0 on success; on error, deletes the partly written
 * file, prints the error and returns -1 */
int file_write (const char *pFileName, const unsigned char *pData, size_t ulSize);

/* Create pFileName for writing (an existing file is emptied). On error, prints it and returns NULL */
FILE *file_create (const char *pFileName);

/* Close the file from file_create (). If bOk (everything was written) is not set, or closing fails, deletes the
 * partly written file, prints the error and returns -1. Returns 0 on success */
int file_finish (FILE *pStream, const char *pFileName, int bOk);

#endif
