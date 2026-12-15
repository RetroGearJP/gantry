/*
 * sdcmd.c - The SD card commands. See sdcmd.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "sdcmd.h"
#include "card.h"
#include "screen.h"
#include "uart.h"
#include "protocol.h"

#define SEND_CHUNK_SIZE		0x1000			/* how often the progress is drawn while a file is sent */

/* Show "<pAction> <pPath>" on the status line, and open the SD card (the arguments are the same as for
 * screen_sd_status ()) */
static int begin (const char *pAction, const char *pPath, int bFolder, int nKind, TLoaderError *pError)
{
	screen_sd_status (pAction, pPath, bFolder, nKind);

	return card_open (pError);
}

/* "<size> 0x<attributes> <date> <time>" of a response (the date and time are FAT values; the same order for 'L' and
 * 'T') */
static void send_file_info (const FILINFO *pInfo)
{
	uart_put_dec (pInfo->fsize);
	uart_putc (' ');
	uart_put_hex (pInfo->fattrib);
	uart_putc (' ');
	uart_put_dec (pInfo->fdate);
	uart_putc (' ');
	uart_put_dec (pInfo->ftime);
}

int sdcmd_info (TLoaderError *pError)
{
	TCardSpace Space;
	if (   begin ("Reading the SD card information", "", 0, SCREEN_SD_BUSY, pError) != 0
	    || card_get_space (&Space, pError) != 0)
	{
		return -1;
	}

	card_close ();

	/* The screen must be completely drawn before the response (sdcmd.h) */
	screen_send_board ();
	screen_sd_info (Space.pType, Space.nClusterBytes, Space.nClusters, Space.nFreeClusters);
	screen_waiting ();

	screen_reply ("#INFO:");
	uart_puts (Space.pType);
	uart_putc (' ');
	uart_put_dec (Space.nClusterBytes);
	uart_putc (' ');
	uart_put_dec (Space.nClusters);
	uart_putc (' ');
	uart_put_dec (Space.nFreeClusters);
	uart_puts ("\r\n");

	return 0;
}

int sdcmd_list (const char *pPath, TLoaderError *pError)
{
	const char *pShownPath = *pPath ? pPath : "/";
	DIR Directory;
	if (   begin ("Listing", pShownPath, 1, SCREEN_SD_BUSY, pError) != 0
	    || card_check (f_opendir (&Directory, pPath), pError) != 0)
	{
		return -1;
	}

	unsigned nCount = 0;
	for (;;)
	{
		FILINFO Info;
		FRESULT Result = f_readdir (&Directory, &Info);
		if (Result != FR_OK)
		{
			f_closedir (&Directory);
			return card_check (Result, pError);
		}

		if (Info.fname[0] == '\0')
		{
			break;
		}

		screen_reply ("#ENT:");
		send_file_info (&Info);
		uart_putc (' ');
		for (const char *p = Info.fname; *p != '\0'; p++)
		{
			uart_putc (*p >= 0x20 && *p <= 0x7E ? *p : '?');
		}
		uart_puts ("\r\n");

		nCount++;
	}

	f_closedir (&Directory);
	card_close ();

	screen_sd_log ("Listed", pShownPath, 1, nCount, nCount == 1 ? "entry" : "entries", 0, 0);
	screen_waiting ();

	screen_reply ("#LIST:ok ");
	uart_put_dec (nCount);
	uart_puts ("\r\n");

	return 0;
}

/* Send the contents of the file that was read into CARD_BUFFER. pPath is for showing the progress */
static void send_contents (const char *pPath, unsigned nSize)
{
	/* Draw 0% first (the same as the other stages; "Sending" is shown even for a small file), and finish drawing the
	 * waiting display before sending the last chunk (sdcmd.h). The PC does not send the next command until it has
	 * received all the contents */
	screen_sd_progress ("Sending", pPath, 0, nSize, SCREEN_SD_BUSY);
	unsigned nDone = 0;
	do
	{
		unsigned nChunk = nSize - nDone < SEND_CHUNK_SIZE ? nSize - nDone : SEND_CHUNK_SIZE;
		if (nDone + nChunk == nSize)
		{
			screen_waiting ();
		}
		else if (nDone > 0)
		{
			screen_sd_progress ("Sending", pPath, nDone, nSize, SCREEN_SD_BUSY);
		}

		for (unsigned i = 0; i < nChunk; i++)
		{
			uart_putc ((char) CARD_BUFFER[nDone + i]);
		}

		nDone += nChunk;
	}
	while (nDone < nSize);

	uart_flush ();
}

int sdcmd_get (const char *pPath, TLoaderError *pError)
{
	screen_sd_status ("Reading", pPath, 0, SCREEN_SD_BUSY);

	FIL File;
	if (card_open_file (&File, pPath, pError) != 0)
	{
		return -1;
	}

	unsigned nSize = f_size (&File);
	if (nSize > SD_BUFFER_SIZE)
	{
		f_close (&File);
		card_close ();
		*pError = error_dec ("large", nSize);

		return -1;
	}

	u32 nCRC;
	if (card_read_file (&File, CARD_BUFFER, "Reading", pPath, &nCRC, pError) != 0)
	{
		return -1;
	}

	screen_sd_log ("Read", pPath, 0, nSize, "bytes", 1, nCRC);

	screen_reply ("#FILE:");
	uart_put_dec (nSize);
	uart_putc (' ');
	uart_put_crc (nCRC);
	uart_puts ("\r\n");

	send_contents (pPath, nSize);

	return 0;
}

/* 1 if pPath is a folder (0 if it does not exist or cannot be read; the operation that follows returns that error) */
static int is_folder (const char *pPath)
{
	FILINFO Info;
	return f_stat (pPath, &Info) == FR_OK && (Info.fattrib & AM_DIR) != 0;
}

/*
 * Check Result, the result of an operation that changes the card ('D', 'N', 'M'), close the SD card, draw the final
 * line (pDone, pPath, pTo) and the waiting display, and then send the response pReply
 */
static int finish_change (FRESULT Result, const char *pDone, const char *pPath, const char *pTo, int bFolder,
                          const char *pReply, TLoaderError *pError)
{
	if (card_check (Result, pError) != 0)
	{
		return -1;
	}

	card_close ();

	screen_sd_done (pDone, pPath, pTo, bFolder);
	screen_waiting ();

	screen_reply (pReply);
	uart_puts (bFolder ? " folder\r\n" : "\r\n");	/* for a folder, gantry also adds "/" */

	return 0;
}

int sdcmd_delete (const char *pPath, TLoaderError *pError)
{
	if (begin ("Deleting", pPath, 0, SCREEN_SD_WRITING, pError) != 0)	/* it is not known yet whether it is a folder */
	{
		return -1;
	}

	int bFolder = is_folder (pPath);		/* check before deleting */
	return finish_change (f_unlink (pPath), "Deleted", pPath, 0, bFolder, "#DEL:ok", pError);
}

int sdcmd_rename (const char *pOld, const char *pNew, TLoaderError *pError)
{
	if (begin ("Renaming", pOld, 0, SCREEN_SD_WRITING, pError) != 0)
	{
		return -1;
	}

	int bFolder = is_folder (pOld);			/* check before moving */
	return finish_change (f_rename (pOld, pNew), "Renamed", pOld, pNew, bFolder, "#REN:ok", pError);
}

int sdcmd_mkdir (const char *pPath, u32 nFatTime, TLoaderError *pError)
{
	card_set_time (nFatTime);

	if (begin ("Creating", pPath, 1, SCREEN_SD_WRITING, pError) != 0)	/* pairs with Created in the log */
	{
		return -1;
	}

	return finish_change (f_mkdir (pPath), "Created", pPath, 0, 1, "#MKD:ok", pError);
}

/* Does Result, the result of f_stat (), mean that it does not exist? */
static int is_absent (FRESULT Result)
{
	return Result == FR_NO_FILE || Result == FR_NO_PATH;
}

int sdcmd_stat (const char *pPath, TLoaderError *pError)
{
	if (begin ("Checking", pPath, 0, SCREEN_SD_BUSY, pError) != 0)
	{
		return -1;
	}

	FILINFO Info;
	FRESULT Result = f_stat (pPath, &Info);
	if (card_check (Result, pError) != 0)
	{
		/* That it does not exist is also an answer (gantry checks this before writing). The response is still
		 * "nofile" */
		return is_absent (Result) ? 1 : -1;
	}

	card_close ();

	screen_sd_found (pPath, (unsigned) Info.fsize, (Info.fattrib & AM_DIR) != 0);
	screen_waiting ();

	screen_reply ("#STAT:");
	send_file_info (&Info);
	uart_puts ("\r\n");

	return 0;
}

int sdcmd_compare (const char *pPath, unsigned nSize, u32 nCRC, TLoaderError *pError)
{
	if (begin ("Comparing", pPath, 0, SCREEN_SD_BUSY, pError) != 0)
	{
		return -1;
	}

	/* If it does not exist, is a folder, or has a different size, answer that it differs without reading it (gantry
	 * then writes it; 'P' returns the reason if it cannot be written) */
	FILINFO Info;
	FRESULT Result = f_stat (pPath, &Info);
	if (!is_absent (Result) && card_check (Result, pError) != 0)
	{
		return -1;
	}

	int bSame = Result == FR_OK && (Info.fattrib & AM_DIR) == 0 && Info.fsize == nSize;
	if (bSame)
	{
		FIL File;
		u32 nCardCRC;
		if (   card_check (f_open (&File, pPath, FA_READ), pError) != 0
		    || card_read_file (&File, 0, "Comparing", pPath, &nCardCRC, pError) != 0)
		{
			return -1;
		}

		bSame = nCardCRC == nCRC;
	}
	else
	{
		card_close ();
	}

	/* If it differs, the 'P' and 'W' that follow write Created or Replaced */
	if (bSame)
	{
		screen_sd_log ("Unchanged", pPath, 0, nSize, "bytes", 1, nCRC);
	}
	screen_waiting ();

	screen_reply (bSame ? "#CMP:same\r\n" : "#CMP:differs\r\n");

	return 0;
}
