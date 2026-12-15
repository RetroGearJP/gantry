/*
 * sdput.c - Writes a file to the SD card. See sdput.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "sdput.h"
#include "protocol.h"
#include "loader.h"
#include "sdlink.h"
#include "sdpath.h"
#include "path.h"
#include "records.h"
#include "kernels.h"
#include "crc32.h"
#include "msg.h"
#include <stdio.h>
#include <string.h>

#define WRITE_TIMEOUT_MS		20000	/* base time for the response to 'W' (writing and reading back; time for the
										 * size is added) */
#define WRITE_BYTES_PER_SEC		16384	/* a low estimate of the speed of writing and reading back, used for the
										 * timeout of 'W' */
#define BANNER_TIMEOUT_MS		3000	/* the ready mark after 'W' */

#define REASON_MAX				(SD_LOCAL_MAX + SD_PATH_MAX + 128)	/* length of the reason from check_kernel () */

/* The position of pText in pFile (up to its '\0', or including it if bWithNul). NULL if it is not there */
static const char *find_text (const TFileData *pFile, const char *pText, int bWithNul)
{
	size_t ulLength = strlen (pText) + (bWithNul ? 1 : 0);
	for (size_t i = 0; i + ulLength <= pFile->ulSize; i++)
	{
		const char *p = (const char *) pFile->pData + i;
		if (*p == pText[0] && memcmp (p, pText, ulLength) == 0)
		{
			return p;
		}
	}

	return NULL;
}

/*
 * Is the file to write to a kernel*.img in the root folder a Gantry bootloader that fits that name (it must have the
 * ready mark "#READY:" and the image mark "#VARIANT:<AARCH> <RASPPI>")? Returns 0 if it fits, or writes the reason to
 * pReason (it can follow "although") and returns -1
 */
static int check_kernel (const char *pLocalName, const char *pRemote, const TFileData *pFile, char *pReason,
                         size_t ulReasonSize)
{
	const char *pName = sdpath_skip_root (pRemote);

	/* The kernel*.img names in the root folder and the mark of the bootloader image that fits each (--sdput in
	 * docs/controller.md) */
	const char *pVariant = kernels_variant (pName);
	if (!pVariant)
	{
		snprintf (pReason, ulReasonSize, "Gantry has no bootloader with this name");
		return -1;
	}

	if (!find_text (pFile, "#READY:", 0))
	{
		snprintf (pReason, ulReasonSize, "%s is not the Gantry bootloader", pLocalName);
		return -1;
	}

	if (find_text (pFile, pVariant, 1))
	{
		return 0;
	}

	const char *pOther = find_text (pFile, VARIANT_PREFIX, 0);
	if (!pOther)
	{
		snprintf (pReason, ulReasonSize, "%s does not say which Pi it is for", pLocalName);
		return -1;
	}

	/* Tell which image it is by the name it belongs to (the mark ends with '\0', and file_read () adds one after the
	 * file) */
	const char *pOtherName = kernels_variant_name (pOther);
	snprintf (pReason, ulReasonSize, "%s is the Gantry bootloader %s, not %s", pLocalName,
	          pOtherName ? pOtherName : "for another Pi", pName);

	return -1;
}

/*
 * Read a whole file on the PC (it is an error if it is larger than the bootloader can hold). If it is empty: with
 * bSkipEmpty, gives a warning and returns 1; otherwise it is an error. On error, prints it and returns -1
 */
static int read_local (TFileData *pFile, const char *pFileName, int bSkipEmpty)
{
	int nResult = file_read (pFile, pFileName, SD_BUFFER_SIZE);
	if (nResult > 0)
	{
		msg_error ("%s is too large (the limit is %u MB)\n", pFileName, SD_BUFFER_SIZE / 0x100000);
		return -1;
	}

	if (nResult < 0)
	{
		return -1;
	}

	if (pFile->ulSize == 0)
	{
		file_free (pFile);

		if (bSkipEmpty)
		{
			msg_error ("Warning: skipping %s (empty files cannot be written)\n", pFileName);
			return 1;
		}

		msg_error ("%s is empty (empty files cannot be written)\n", pFileName);
		return -1;
	}

	return 0;
}

int sdput_prepare (TFileData *pFile, const TOptions *pOptions, const char *pOption, const char *pLocalName,
                   const char *pRemote, int bSkipEmpty)
{
	memset (pFile, 0, sizeof *pFile);

	if (sdpath_check_file (pOption, pRemote) != 0)
	{
		return -1;
	}

	int nRead = read_local (pFile, pLocalName, bSkipEmpty);
	if (nRead != 0)
	{
		return nRead;
	}

	if (sdpath_is_root_kernel (pRemote))
	{
		char Reason[REASON_MAX];
		if (check_kernel (pLocalName, pRemote, pFile, Reason, sizeof Reason) != 0)
		{
			if (!pOptions->bForce)
			{
				msg_error ("Not writing %s: %s\n", pRemote, Reason);
				msg_error ("--force writes it anyway, but the Pi may then not start the bootloader\n");
				file_free (pFile);
				return -1;
			}

			msg_error ("Warning: writing %s (--force), although %s\n", pRemote, Reason);
		}
	}

	return 0;
}

/*
 * For a pRemote that 'P' rejected with "nofile", use 'T' to find out why, and print it (the destination is a folder,
 * its folder does not exist, or a file is where its folder should be; if it is none of these, just print that it was
 * rejected)
 */
static void explain_no_put (TLink *pLink, const char *pRemote)
{
	/* The destination itself (this is after "#ERR:", so wait for the restart first) */
	TSdRemoteState State;
	if (sdlink_restart (pLink, "SD card write") != 0 || sdlink_probe (pLink, pRemote, &State, "SD card write") != 0)
	{
		return;
	}

	if (State == SD_REMOTE_FOLDER)
	{
		msg_error ("Not writing %s: it is a folder on the SD card\n", pRemote);
		return;
	}

	/* The parent folder (the root folder always exists) */
	char Parent[SD_PATH_MAX + 1];
	snprintf (Parent, sizeof Parent, "%s", sdpath_skip_root (pRemote));
	size_t ulNameAt = (size_t) (path_name_part (Parent) - Parent);

	State = SD_REMOTE_FOLDER;
	if (ulNameAt > 0)
	{
		Parent[ulNameAt - 1] = '\0';
		if (sdlink_probe (pLink, Parent, &State, "SD card write") != 0)
		{
			return;
		}
	}

	if (State == SD_REMOTE_MISSING)
	{
		msg_error ("Not writing %s: there is no folder /%s on the SD card (--sdmkdir makes a folder)\n", pRemote,
		           Parent);
	}
	else if (State == SD_REMOTE_FILE)
	{
		msg_error ("Not writing %s: /%s is a file on the SD card, not a folder\n", pRemote, Parent);
	}
	else
	{
		msg_error ("SD card write: the bootloader could not make the file: %s\n", pRemote);
	}
}

/*
 * Have the bootloader prepare with 'P'. The answer is the address, the current size, the free space (bytes per cluster
 * and the number of free clusters), and " new" for a file that does not exist. Stores the address in *pulBase, and sets
 * *pbNew to 1 for a new file. If there is no room for ulSize bytes, stops with 'R' (the space of an existing file is
 * not counted, because the bootloader writes everything to a temporary file before it replaces the old one; nothing on
 * the SD card has been touched yet)
 */
static int start_put (TLink *pLink, const char *pRemote, size_t ulSize, unsigned long *pulBase, int *pbNew)
{
	char Value[96];
	if (loader_send (pLink, CMD_SD_PUT, pRemote) != 0)
	{
		return -1;
	}

	TLinkResult Result = link_wait_reply (pLink, "#PUT:ready", SD_COMMAND_TIMEOUT_MS, Value, sizeof Value);
	if (Result == LINK_REJECTED && strcmp (pLink->ErrorName, "nofile") == 0)
	{
		explain_no_put (pLink, pRemote);
		return -1;
	}

	if (sdlink_check (Result, pLink, "SD card write", pRemote) != 0)
	{
		return -1;
	}

	unsigned long ulOldSize, ulClusterBytes, ulFreeClusters;
	char New[8] = "";
	if (   sscanf (Value, " 0x%lx %lu %lu %lu %7s", pulBase, &ulOldSize, &ulClusterBytes, &ulFreeClusters, New) < 4
	    || (New[0] != '\0' && strcmp (New, "new") != 0))
	{
		msg_error ("SD card write: unexpected answer \"#PUT:ready%s\"\n", Value);
		return -1;
	}
	*pbNew = New[0] != '\0';

	unsigned long long ullFree = (unsigned long long) ulClusterBytes * ulFreeClusters;
	if ((unsigned long long) ulSize > ullFree)
	{
		loader_send (pLink, CMD_RESTART, NULL);
		msg_error ("Not writing %s: %lu bytes needed, %llu bytes free on the SD card\n",
		           pRemote, (unsigned long) ulSize, ullFree);
		return -1;
	}

	return 0;
}

/* Send the contents, placed from the address ulBase, and compare the CRC-32 in "#EOF:ok" (stops with 'R' if it
 * differs) */
static int send_data (TLink *pLink, const char *pRemote, const TFileData *pFile, unsigned long ulBase)
{
	TRecords Records;
	if (records_from_binary (&Records, pFile->pData, pFile->ulSize, ulBase) != 0)
	{
		return -1;
	}

	unsigned long ulCRC32 = 0;
	TLinkResult Result = loader_upload (pLink, &Records, pRemote, &ulCRC32);
	unsigned long ulSentCRC = Records.ulCRC32;
	records_free (&Records);

	if (sdlink_check (Result, pLink, "SD card write: transfer", pRemote) != 0)
	{
		return -1;
	}

	if (ulCRC32 != ulSentCRC)
	{
		/* Restart with 'R' (nothing on the SD card has been touched yet) */
		loader_send (pLink, CMD_RESTART, NULL);
		msg_error ("SD card write: the data was damaged on the way%s; nothing was written\n",
		           crc32_mismatch_note (pLink->bVerbose, ulCRC32, "gantry sent", ulSentCRC));
		return -1;
	}

	return 0;
}

/*
 * After 'W' failed for a new file, use 'T' to check whether pRemote was left, and print the result. The bootloader
 * deletes the file if the error came after making it, but it does not tell whether the error came before that, or
 * whether the deletion failed.
 * If it could not be checked, only that is printed (not the error of 'T', because the original error has already been
 * printed)
 */
static void report_left_file (TLink *pLink, const char *pRemote)
{
	TLinkResult Result = LINK_FAILED;
	char Value[96];
	if (sdlink_restart (pLink, "SD card write") == 0 && loader_send (pLink, CMD_SD_STAT, pRemote) == 0)
	{
		Result = link_wait_reply (pLink, "#STAT:", SD_COMMAND_TIMEOUT_MS, Value, sizeof Value);
	}

	if (Result == LINK_OK)
	{
		TSdEntry Entry;
		if (sdlink_parse_stat (Value, &Entry, "SD card write") == 0 && !(Entry.nAttrib & SD_ATTR_DIR))
		{
			/* A boot file cannot be deleted without --force (--sddel) */
			msg_error ("A bad copy of %s was left on the SD card (%s--sddel:%s deletes it)\n", pRemote,
			           sdpath_is_boot_file (pRemote) ? "--force " : "", pRemote);
		}
		return;
	}

	if (Result == LINK_REJECTED)
	{
		/* After "#ERR:", the bootloader restarts */
		int bMissing = strcmp (pLink->ErrorName, "nofile") == 0;
		int bRestarted = sdlink_restart (pLink, "SD card write") == 0;
		if (bMissing)
		{
			if (bRestarted)
			{
				msg_error ("%s was not created on the SD card\n", pRemote);
			}
			return;
		}
	}

	msg_error ("Could not check whether %s was left on the SD card\n", pRemote);
}

/*
 * After 'W' failed for an existing file, use 'T' to check whether pRemote still exists, and print the result. If it
 * does, it has its original contents. If it does not, the bootloader stopped in the middle of replacing it ('W' in
 * src/bootloader/sdput.h), and the new contents are in the temporary file (SD_TEMP_NAME).
 * If it could not be checked, sdlink_restart () or sdlink_probe () prints that
 */
static void report_old_file (TLink *pLink, const char *pRemote)
{
	TSdRemoteState State;
	if (sdlink_restart (pLink, "SD card write") != 0 || sdlink_probe (pLink, pRemote, &State, "SD card write") != 0)
	{
		return;
	}

	if (State == SD_REMOTE_MISSING)
	{
		int nFolder = (int) (path_name_part (pRemote) - pRemote);
		msg_error ("%s is no longer on the SD card; the new data is in %.*s%s (--sdmv renames it)\n", pRemote,
		           nFolder, pRemote, SD_TEMP_NAME);
	}
	else
	{
		msg_error ("%s on the SD card was not changed\n", pRemote);
	}
}

/* Print an error of 'W' (LINK_REJECTED), and what happened to the file */
static void explain_write_error (TLink *pLink, const char *pRemote, int bNew)
{
	/* "denied" for a new file means either that the name could not be added to the folder (the file was not made) or
	 * that the card is full (the bootloader deletes what it made). For an existing file, it means that the file is
	 * read-only or that the temporary file could not be made */
	if (strcmp (pLink->ErrorName, "denied") == 0)
	{
		msg_error ("SD card write: %sthe card or the folder is full: %s\n", bNew ? "" : "the file is read-only, or ",
		           pRemote);
	}
	else
	{
		sdlink_check (LINK_REJECTED, pLink, "SD card write", pRemote);
	}

	if (bNew)
	{
		report_left_file (pLink, pRemote);
	}
	else
	{
		report_old_file (pLink, pRemote);
	}
}

/*
 * Have the bootloader write with 'W' and the current time of the PC. The bootloader writes, reads back, and returns the
 * CRC-32 of the contents, which is compared with the file on the PC
 */
static int write_data (TLink *pLink, const char *pLocalName, const char *pRemote, const TFileData *pFile, int bNew)
{
	msg_progress ("Writing %s (do not power off) ... ", pRemote);

	char Time[16];
	snprintf (Time, sizeof Time, "%lu", sdlink_fat_time ());
	unsigned nTimeout = WRITE_TIMEOUT_MS + (unsigned) (pFile->ulSize / WRITE_BYTES_PER_SEC * 1000);
	char CRC[32];
	if (loader_send (pLink, CMD_SD_WRITE, Time) != 0)
	{
		return -1;
	}

	TLinkResult Result = link_wait_reply (pLink, "#PUT:ok", nTimeout, CRC, sizeof CRC);
	msg_progress_clear ();
	if (Result == LINK_REJECTED)
	{
		explain_write_error (pLink, pRemote, bNew);
		return -1;
	}

	if (sdlink_check (Result, pLink, "SD card write", pRemote) != 0)
	{
		return -1;
	}

	/* A CRC-32 follows "#PUT:ok". If it is missing or damaged, treat it as a wrong answer instead of reading it as 0
	 * and reporting a difference */
	unsigned long ulWritten;
	if (crc32_parse (CRC, &ulWritten) != 0)
	{
		msg_error ("SD card write: unexpected answer \"#PUT:ok%s\"\n", CRC);
		return -1;
	}

	unsigned long ulLocalCRC = crc32_compute (pFile->pData, pFile->ulSize);
	if (ulWritten != ulLocalCRC)
	{
		msg_error ("SD card write: the data on the card differs from %s%s\n", pLocalName,
		           crc32_mismatch_note (pLink->bVerbose, ulWritten, "the file has", ulLocalCRC));
		return -1;
	}

	return 0;
}

/*
 * Use 'C' to compare pRemote on the SD card with pFile, and set *pbSame to 1 if the contents are the same (the
 * bootloader reads the file and compares the CRC-32 only if the size is the same; for a missing file or a folder, it
 * answers that they differ). Returns 0 on success
 */
static int compare_file (TLink *pLink, const char *pRemote, const TFileData *pFile, int *pbSame)
{
	char Argument[SD_PATH_MAX + 32];
	snprintf (Argument, sizeof Argument, "%s\n%lu\n%lu", pRemote, (unsigned long) pFile->ulSize,
	          crc32_compute (pFile->pData, pFile->ulSize));

	char Value[16];
	if (sdlink_command (pLink, CMD_SD_COMPARE, Argument, "#CMP:", SD_FILE_TIMEOUT_MS, Value, sizeof Value,
	                    "SD card write", pRemote) != 0)
	{
		return -1;
	}

	if (strcmp (Value, "same") != 0 && strcmp (Value, "differs") != 0)
	{
		msg_error ("SD card write: unexpected answer \"#CMP:%s\"\n", Value);
		return -1;
	}
	*pbSame = strcmp (Value, "same") == 0;

	return 0;
}

int sdput_put (TSdSession *pSession, const char *pLocalName, const char *pRemote, const TFileData *pFile)
{
	TLink *pLink = pSession->pLink;

	/* 1. If the SD card already has the same contents, do not write (the date and time stay the same, and there is
	 *    no note about a reboot) */
	int bSame = 0;
	if (compare_file (pLink, pRemote, pFile, &bSame) != 0)
	{
		return -1;
	}

	if (bSame)
	{
		return 0;
	}

	/* 2. Have the bootloader prepare with 'P' (this also tells the free space and whether the file is new), send the
	 *    contents, and have it write them */
	int bNew = 0;
	unsigned long ulBase;
	if (   start_put (pLink, pRemote, pFile->ulSize, &ulBase, &bNew) != 0
	    || send_data (pLink, pRemote, pFile, ulBase) != 0
	    || write_data (pLink, pLocalName, pRemote, pFile, bNew) != 0)
	{
		return -1;
	}

	if (sdpath_needs_reboot (pRemote))
	{
		pSession->bRebootNeeded = 1;
	}

	/* 3. The bootloader restarts and sends the ready mark */
	return sdlink_check (link_wait_banner (pLink, BANNER_TIMEOUT_MS, 0), pLink, "After writing", pRemote);
}
