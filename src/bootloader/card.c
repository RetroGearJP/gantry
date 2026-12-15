/*
 * card.c - Preparing to read and write files on the SD card. See card.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "card.h"
#include "crc32.h"
#include "screen.h"
#include "sd.h"

/* The date and time before card_set_time () (2026-01-01 00:00:00) */
#define DEFAULT_FAT_TIME	((u32) (2026 - 1980) << 25 | 1 << 21 | 1 << 16)

static FATFS s_FileSystem;
static u32 s_nFatTime = DEFAULT_FAT_TIME;

void card_set_time (u32 nFatTime)
{
	s_nFatTime = nFatTime;
}

/* The date and time of the files and folders that FatFs writes (called by FatFs; ff.h) */
DWORD get_fattime (void)
{
	return s_nFatTime;
}

/* Turn an error of FatFs into an error of the protocol */
static TLoaderError fs_error (FRESULT Result)
{
	switch (Result)
	{
	case FR_NO_FILE:
	case FR_NO_PATH:
		return error_plain ("nofile");

	case FR_INVALID_NAME:
	case FR_INVALID_DRIVE:				/* there is a ':' in the path (FatFs takes what is before it as a drive
										 * number) */
		return error_plain ("path");

	case FR_EXIST:
		return error_plain ("exist");

	case FR_DENIED:
		return error_plain ("denied");

	case FR_DISK_ERR:
	case FR_NOT_READY:
		if (sd_last_error () != 0)
		{
			return error_dec ("sd", sd_last_error ());
		}
		break;

	default:
		break;
	}

	return error_dec ("fs", (unsigned) Result);
}

int card_open (TLoaderError *pError)
{
	int nError = sd_open ();
	if (nError != 0)
	{
		sd_close ();
		*pError = error_dec ("sd", (unsigned) nError);

		return -1;
	}

	return card_check (f_mount (&s_FileSystem, "", 1), pError);
}

void card_close (void)
{
	f_unmount ("");
	sd_close ();
}

int card_check (FRESULT Result, TLoaderError *pError)
{
	if (Result == FR_OK)
	{
		return 0;
	}

	*pError = fs_error (Result);
	card_close ();

	return -1;
}

int card_get_space (TCardSpace *pSpace, TLoaderError *pError)
{
	DWORD nFreeClusters;
	FATFS *pFileSystem;
	if (card_check (f_getfree ("", &nFreeClusters, &pFileSystem), pError) != 0)
	{
		return -1;
	}

	static const char *const Types[] = {"?", "FAT12", "FAT16", "FAT32"};
	pSpace->pType = pFileSystem->fs_type < sizeof Types / sizeof Types[0] ? Types[pFileSystem->fs_type] : "?";
	pSpace->nClusterBytes = pFileSystem->csize * SD_BLOCK_SIZE;
	pSpace->nClusters = pFileSystem->n_fatent - 2;
	pSpace->nFreeClusters = nFreeClusters;

	return 0;
}

int card_open_file (FIL *pFile, const char *pPath, TLoaderError *pError)
{
	if (card_open (pError) != 0)
	{
		return -1;
	}

	return card_check (f_open (pFile, pPath, FA_READ), pError);
}

int card_read_file (FIL *pFile, u8 *pKeep, const char *pAction, const char *pPath, u32 *pnCRC, TLoaderError *pError)
{
	unsigned nSize = f_size (pFile);
	u32 nCRC = CRC32_INITIAL;
	screen_sd_progress (pAction, pPath, 0, nSize, SCREEN_SD_BUSY);
	for (unsigned nDone = 0; nDone < nSize; )
	{
		unsigned nChunk = nSize - nDone < CARD_CHUNK_SIZE ? nSize - nDone : CARD_CHUNK_SIZE;
		u8 *pTarget = pKeep ? pKeep + nDone : CARD_BUFFER;
		UINT nRead;
		FRESULT Result = f_read (pFile, pTarget, nChunk, &nRead);
		if (Result == FR_OK && nRead != nChunk)
		{
			Result = FR_DISK_ERR;					/* shorter than its size; this should not happen */
		}
		if (Result != FR_OK)
		{
			f_close (pFile);
			return card_check (Result, pError);
		}

		if (pnCRC)
		{
			nCRC = crc32_update (nCRC, pTarget, nChunk);
		}
		nDone += nChunk;
		screen_sd_progress (pAction, pPath, nDone, nSize, SCREEN_SD_BUSY);
	}

	f_close (pFile);
	card_close ();

	if (pnCRC)
	{
		*pnCRC = ~nCRC;
	}

	return 0;
}
