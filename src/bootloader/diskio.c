/*
 * diskio.c - Connects FatFs (fatfs/) to the SD card (sd.c)
 *
 * The only drive is 0. card.c opens the SD card before f_mount (), so it is not opened here. The lamps on the screen
 * are updated at each read and write (screen_update_lamps ()). get_fattime () is in card.c.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "ff.h"
#include "diskio.h"	/* uses the types of ff.h */
#include "sd.h"
#include "screen.h"

DSTATUS disk_status (BYTE uchDrive)
{
	return uchDrive == 0 && sd_is_open () ? 0 : STA_NOINIT;
}

DSTATUS disk_initialize (BYTE uchDrive)
{
	return disk_status (uchDrive);
}

DRESULT disk_read (BYTE uchDrive, BYTE *pBuffer, LBA_t nSector, UINT nCount)
{
	if (disk_status (uchDrive) != 0)
	{
		return RES_NOTRDY;
	}

	for (UINT i = 0; i < nCount; i++)
	{
		screen_update_lamps ();
		if (sd_read_block (nSector + i, pBuffer + i * SD_BLOCK_SIZE) != 0)
		{
			return RES_ERROR;
		}
	}

	return RES_OK;
}

DRESULT disk_write (BYTE uchDrive, const BYTE *pBuffer, LBA_t nSector, UINT nCount)
{
	if (disk_status (uchDrive) != 0)
	{
		return RES_NOTRDY;
	}

	screen_update_lamps ();

	return sd_write_blocks (nSector, nCount, pBuffer) == 0 ? RES_OK : RES_ERROR;
}

DRESULT disk_ioctl (BYTE uchDrive, BYTE uchCommand, void *pBuffer)
{
	(void) pBuffer;

	if (disk_status (uchDrive) != 0)
	{
		return RES_NOTRDY;
	}

	/* sd_write_blocks () waits until the write has finished, so there is nothing to do for CTRL_SYNC. With this
	 * configuration, FatFs does not ask for anything else (such as the size) */
	return uchCommand == CTRL_SYNC ? RES_OK : RES_PARERR;
}
