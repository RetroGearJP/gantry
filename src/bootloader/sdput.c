/*
 * sdput.c - The commands that write a file to the SD card. See sdput.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "sdput.h"
#include "card.h"
#include "crc32.h"
#include "path.h"
#include "screen.h"
#include "uart.h"
#include "protocol.h"

/* The file decided by 'P' */
static char s_Path[SD_PATH_MAX + 1];
static int s_bNew;							/* did not exist at 'P' (made by 'W') */

/* Replacing an existing file */
static char s_TempPath[SD_PATH_MAX + sizeof SD_TEMP_NAME];	/* temporary file (in the same folder) */
static char s_OldName[FF_LFN_BUF + 1];		/* name of the old file (read at the start of 'W') */

/* Write the first nLength characters of pPath followed by pName to pTarget (pTarget must be large enough) */
static void join_path (char *pTarget, const char *pPath, unsigned nLength, const char *pName)
{
	for (unsigned i = 0; i < nLength; i++)
	{
		*pTarget++ = pPath[i];
	}

	while (*pName != '\0')
	{
		*pTarget++ = *pName++;
	}

	*pTarget = '\0';
}

int sdput_prepare (const char *pPath, TLoaderError *pError)
{
	screen_sd_status ("Preparing to write", pPath, 0, SCREEN_SD_BUSY);

	/* Do not write to the name of the temporary file used for replacing */
	unsigned nFolderLength = path_folder_length (pPath);
	if (path_same_start (pPath + nFolderLength, SD_TEMP_NAME, sizeof SD_TEMP_NAME))
	{
		*pError = error_plain ("path");
		return -1;
	}

	if (card_open (pError) != 0)
	{
		return -1;
	}

	/* If the file does not exist, 'W' makes it (FR_NO_FILE; FR_NO_PATH, when the folder does not exist, is "nofile") */
	FILINFO Info;
	FRESULT Result = f_stat (pPath, &Info);
	int bNew = Result == FR_NO_FILE;
	if (bNew)
	{
		Info.fsize = 0;
		Info.fattrib = 0;
	}
	else if (card_check (Result, pError) != 0)
	{
		return -1;
	}

	/* gantry checks whether there is enough free space before it writes (the same values as 'I') */
	TCardSpace Space;
	if (card_get_space (&Space, pError) != 0)
	{
		return -1;
	}

	card_close ();

	if (Info.fattrib & AM_DIR)
	{
		*pError = error_plain ("nofile");
		return -1;
	}

	s_bNew = bNew;
	join_path (s_Path, "", 0, pPath);
	join_path (s_TempPath, pPath, nFolderLength, SD_TEMP_NAME);

	/* After the response, 'Z' and the records arrive at once, so draw first (sdcmd.h) */
	screen_sd_status ("Waiting for the data of", pPath, 0, SCREEN_SD_BUSY);

	screen_reply ("#PUT:ready ");
	uart_put_hex (SD_BUFFER_BASE);
	uart_putc (' ');
	uart_put_dec (Info.fsize);
	uart_putc (' ');
	uart_put_dec (Space.nClusterBytes);
	uart_putc (' ');
	uart_put_dec (Space.nFreeClusters);
	uart_puts (bNew ? " new\r\n" : "\r\n");

	return 0;
}

int sdput_check (const TTransferStats *pStats, TLoaderError *pError)
{
	if (   pStats->ulDataStart != SD_BUFFER_BASE
	    || pStats->ulDataEnd > SD_BUFFER_BASE + SD_BUFFER_SIZE
	    || pStats->ulDataEnd - pStats->ulDataStart != pStats->nDataBytes)
	{
		*pError = error_plain ("layout");
		return -1;
	}

	return 0;
}

const char *sdput_path (void)
{
	return s_Path;
}

/* CRC-32 of the data received (nSize bytes in CARD_BUFFER). For a large file it takes time, so the lamps are updated
 * meanwhile */
static u32 received_crc (unsigned nSize)
{
	u32 nCRC = CRC32_INITIAL;
	for (unsigned nDone = 0; nDone < nSize; )
	{
		unsigned nChunk = nSize - nDone < CARD_CHUNK_SIZE ? nSize - nDone : CARD_CHUNK_SIZE;
		nCRC = crc32_update (nCRC, CARD_BUFFER + nDone, nChunk);
		nDone += nChunk;
		screen_update_lamps ();
	}

	return ~nCRC;
}

/* Prepare to replace an existing file (after card_open ()): keep its name, and delete a temporary file that was left */
static int prepare_replace (TLoaderError *pError)
{
	/* After replacing, the upper and lower case and the long name stay as they are now. It is an error if the file
	 * has disappeared since 'P'. If it is read-only, reject it before writing (it cannot be deleted, so it cannot be
	 * replaced) */
	FILINFO Info;
	FRESULT Result = f_stat (s_Path, &Info);
	if (Result == FR_OK && (Info.fattrib & (AM_DIR | AM_RDO)) != 0)
	{
		Result = Info.fattrib & AM_DIR ? FR_NO_FILE : FR_DENIED;
	}
	if (card_check (Result, pError) != 0)
	{
		return -1;
	}
	join_path (s_OldName, "", 0, Info.fname);

	/* A temporary file left when an earlier replacement stopped in the middle */
	Result = f_unlink (s_TempPath);

	return Result == FR_NO_FILE ? 0 : card_check (Result, pError);
}

/*
 * Make the file pPath (a file that did not exist at 'P', or the temporary file for replacing), write the nSize bytes
 * received, and close it. Returns 0 on success. Once the file has been made, *pbCreated is set to 1 (even if there is
 * an error after that)
 */
static int write_file (const char *pPath, unsigned nSize, int *pbCreated, TLoaderError *pError)
{
	if (card_open (pError) != 0)
	{
		return -1;
	}

	if (!s_bNew && prepare_replace (pError) != 0)
	{
		return -1;
	}

	/* For a file that did not exist at 'P', it is an error if it has been made since then */
	FIL File;
	if (card_check (f_open (&File, pPath, FA_WRITE | FA_CREATE_NEW), pError) != 0)
	{
		return -1;
	}
	*pbCreated = 1;

	for (unsigned nDone = 0; nDone < nSize; )
	{
		unsigned nChunk = nSize - nDone < CARD_CHUNK_SIZE ? nSize - nDone : CARD_CHUNK_SIZE;
		UINT nWritten;
		FRESULT Result = f_write (&File, CARD_BUFFER + nDone, nChunk, &nWritten);
		if (Result == FR_OK && nWritten != nChunk)
		{
			Result = FR_DENIED;						/* the card is full */
		}
		if (Result != FR_OK)
		{
			f_close (&File);
			return card_check (Result, pError);
		}

		nDone += nChunk;
		screen_sd_progress ("Writing (do not power off)", s_Path, nDone, nSize, SCREEN_SD_WRITING);
	}

	if (card_check (f_close (&File), pError) != 0)
	{
		return -1;
	}

	card_close ();

	return 0;
}

/*
 * Read back the written file pPath, and check that the CRC-32 of its contents is nCRC. Returns 0 if it is. nSize is the
 * size written (to be shown before reading). The CRC-32 of the data received has already been computed, so that data
 * can be overwritten. The path shown is that of the file of 'P'
 */
static int verify_file (const char *pPath, unsigned nSize, u32 nCRC, TLoaderError *pError)
{
	screen_sd_progress ("Verifying", s_Path, 0, nSize, SCREEN_SD_BUSY);

	/* If the size differs, the CRC-32 (almost certainly) differs too, so the size is not compared */
	FIL File;
	u32 nReadCRC;
	if (   card_open_file (&File, pPath, pError) != 0
	    || card_read_file (&File, 0, "Verifying", s_Path, &nReadCRC, pError) != 0)
	{
		return -1;
	}

	if (nReadCRC != nCRC)
	{
		*pError = error_crc ("verify", nReadCRC);
		return -1;
	}

	return 0;
}

/*
 * Replace the old file with the temporary file that has been checked ('W' in sdput.h). Returns 0 on success. Once the
 * old file has been deleted, *pbRemoved is set to 1 (even if there is an error after that)
 */
static int replace_file (int *pbRemoved, TLoaderError *pError)
{
	if (card_open (pError) != 0)
	{
		return -1;
	}

	if (card_check (f_unlink (s_Path), pError) != 0)
	{
		return -1;
	}
	*pbRemoved = 1;

	char NewPath[SD_PATH_MAX + FF_LFN_BUF + 1];
	join_path (NewPath, s_Path, path_folder_length (s_Path), s_OldName);
	if (card_check (f_rename (s_TempPath, NewPath), pError) != 0)
	{
		return -1;
	}

	card_close ();

	return 0;
}

/* Delete the file pPath made by 'W' after writing it failed (even if it cannot be deleted, the original error is
 * reported) */
static void remove_new_file (const char *pPath)
{
	screen_sd_status ("Deleting the new file", pPath, 0, SCREEN_SD_WRITING);

	TLoaderError Error;
	if (card_open (&Error) == 0 && card_check (f_unlink (pPath), &Error) == 0)
	{
		card_close ();
	}
}

int sdput_write (const TTransferStats *pStats, u32 nFatTime, TLoaderError *pError)
{
	unsigned nSize = pStats->nDataBytes;

	/* Draw before computing the CRC-32 of the data received (for a large file it takes time, and the previous
	 * display should not stay during that time) */
	screen_sd_progress ("Writing (do not power off)", s_Path, 0, nSize, SCREEN_SD_WRITING);

	u32 nCRC = received_crc (nSize);

	card_set_time (nFatTime);

	/* After writing, mount again (to discard the sectors that FatFs holds), read back from the card, and replace the
	 * file if it is correct */
	const char *pWritten = s_bNew ? s_Path : s_TempPath;
	int bCreated = 0;
	int bRemoved = 0;
	int nResult = write_file (pWritten, nSize, &bCreated, pError);
	if (nResult == 0)
	{
		nResult = verify_file (pWritten, nSize, nCRC, pError);
	}
	if (nResult == 0 && !s_bNew)
	{
		nResult = replace_file (&bRemoved, pError);
	}

	if (nResult != 0)
	{
		/* Do not leave a file that was made (but if the old file has already been deleted, the temporary file is the
		 * only copy of the new contents, so it is kept) */
		if (bCreated && !bRemoved)
		{
			remove_new_file (pWritten);
		}

		return -1;
	}

	screen_sd_log (s_bNew ? "Created" : "Replaced", s_Path, 0, nSize, "bytes", 1, nCRC);

	screen_reply ("#PUT:ok ");
	uart_put_crc (nCRC);
	uart_puts ("\r\n");

	return 0;
}
