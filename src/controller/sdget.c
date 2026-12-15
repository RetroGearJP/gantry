/*
 * sdget.c - Reads a file on the SD card. See sdget.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "sdget.h"
#include "sdlink.h"
#include "loader.h"
#include "file.h"
#include "crc32.h"
#include "msg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WHAT	"SD card read"		/* start of the error messages */

/* Receive and check the contents described by pValue, the value of "#FILE:" ("<size> 0x<CRC-32>"), and store them in
 * pFile. Returns 0 on success, or prints the error and returns -1 (call file_free () later in both cases) */
static int receive_data (TLink *pLink, const char *pRemote, const char *pValue, TFileData *pFile)
{
	/* The bootloader does not read a file larger than SD_BUFFER_SIZE ("#ERR:large"). A larger size means that the
	 * answer was damaged on the way (do not allocate that much) */
	unsigned long ulSize, ulCRC;
	if (sscanf (pValue, "%lu 0x%lx", &ulSize, &ulCRC) != 2 || ulSize > SD_BUFFER_SIZE)
	{
		msg_error (WHAT ": unexpected answer \"#FILE:%s\"\n", pValue);
		return -1;
	}

	pFile->pData = malloc (ulSize + 1);
	if (!pFile->pData)
	{
		msg_error ("Not enough memory for %s (%lu bytes)\n", pRemote, ulSize);
		return -1;
	}
	pFile->pData[ulSize] = '\0';
	pFile->ulSize = ulSize;

	if (sdlink_check (link_read_raw (pLink, pFile->pData, ulSize, SD_DATA_GAP_MS, pRemote), pLink, WHAT, pRemote) != 0)
	{
		return -1;
	}

	unsigned long ulOurCRC = crc32_compute (pFile->pData, ulSize);
	if (ulOurCRC != ulCRC)
	{
		msg_error (WHAT ": the data was damaged on the way%s\n",
		           crc32_mismatch_note (pLink->bVerbose, ulOurCRC, "the bootloader read", ulCRC));
		return -1;
	}

	return 0;
}

/* Read pRemote into pFile. Returns 0 on success, with only the line with the result ("Read ...") still held
 * (link_hold_log ()). On error, prints it and returns -1 */
static int read_remote (TLink *pLink, const char *pRemote, TFileData *pFile)
{
	if (loader_send (pLink, CMD_SD_GET, pRemote) != 0)
	{
		return -1;
	}

	msg_progress ("Reading %s ... ", pRemote);

	link_hold_log (pLink);

	char Value[64];
	TLinkResult Result = link_wait_reply (pLink, "#FILE:", SD_FILE_TIMEOUT_MS, Value, sizeof Value);
	msg_progress_clear ();

	/* The bootloader writes "Read ..." after it has read the file from the SD card, and sends it before "#FILE:".
	 * Print only the log lines before it. If the file could not be read, "Read ..." does not come, so print all of
	 * them */
	link_show_held_log (pLink, Result != LINK_OK);

	if (sdlink_check (Result, pLink, WHAT, pRemote) != 0)
	{
		return -1;
	}

	return receive_data (pLink, pRemote, Value, pFile);
}

/* Print the contents */
static void print_data (const TFileData *pFile)
{
	fwrite (pFile->pData, 1, pFile->ulSize, stdout);
	if (pFile->ulSize > 0 && pFile->pData[pFile->ulSize - 1] != '\n')
	{
		putchar ('\n');
	}
	fflush (stdout);
}

int sdget_file (TLink *pLink, const char *pRemote, const char *pLocal)
{
	TFileData File;
	memset (&File, 0, sizeof File);

	int bShow = strcmp (pLocal, SDGET_SHOW) == 0;
	int nResult = read_remote (pLink, pRemote, &File);
	if (nResult == 0 && !bShow)
	{
		nResult = file_write (pLocal, File.pData, File.ulSize);
	}

	/* The line with the result is printed when everything is done. On error, it is not printed */
	if (nResult == 0)
	{
		link_show_held_log (pLink, 1);
		if (bShow)
		{
			print_data (&File);
		}
	}
	link_drop_held_log (pLink);

	file_free (&File);

	return nResult;
}
