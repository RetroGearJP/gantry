/*
 * protocol.h - The protocol between the bootloader and gantry (both include this file)
 *
 * Values that must be the same on both sides are written here, and only here. This file holds just the values and a
 * short description of each.
 *
 * The response marks (such as "#EOF:ok") and the error names are not here: they are written as plain strings in each
 * source, so that they can be read together with the format of their values. The build setting (the default start
 * speed) is in config.mk, which make and the test scripts also read.
 *
 * Only #define is used. The bootloader does not use the standard library, and its assembly (boot*.S) also reads this
 * file through board.h, so there are no types or functions. The checks of how the values relate (_Static_assert) are
 * compiled only when __ASSEMBLER__ is not defined.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef PROTOCOL_H
#define PROTOCOL_H

/*
 * Protocol version (the <protocol> in the ready mark "#READY:<protocol> <version>"). Raise it when the protocol
 * changes. gantry does not talk to any other protocol version
 */

#define PROTOCOL_VERSION		"1"

/* Command characters (PC -> bootloader) */

/* Restart and speed */
#define CMD_RESTART				'R'			/* restart */
#define CMD_BAUD				'B'			/* switch the speed */
#define CMD_CHECK_BAUD			'K'			/* check a speed (--baudscan) */
#define CMD_ECHO				'E'			/* echo (--baudscan) */

/* Transfer and start */
#define CMD_VERBOSE				'V'			/* verbose log */
#define CMD_SIZE				'Z'			/* size and name to send (binary records follow) */
#define CMD_JUMP				'J'			/* after EOF: start */

/* Screen */
#define CMD_SCREEN				'S'			/* send the current screen (--screenshot) */

/* SD card */
#define CMD_SD_INFO				'I'			/* SD card information (--sdinfo) */
#define CMD_SD_LIST				'L'			/* list a folder */
#define CMD_SD_GET				'G'			/* read a file */
#define CMD_SD_PUT				'P'			/* prepare to write a file */
#define CMD_SD_WRITE			'W'			/* after the EOF of the transfer for 'P': write */
#define CMD_SD_DELETE			'D'			/* delete */
#define CMD_SD_RENAME			'N'			/* rename or move */
#define CMD_SD_MKDIR			'M'			/* make a folder */
#define CMD_SD_STAT				'T'			/* information about a file or folder */
#define CMD_SD_COMPARE			'C'			/* compare the contents of a file */

/* Binary records (after 'Z': '=', length, address (2), type, data, checksum) */

#define RECORD_MARK				'='			/* record mark */
#define RECORD_HEAD_SIZE		(1 + 2 + 1)	/* length of the part between '=' and the data (length, address, type) */
#define RECORD_MAX_SIZE			(RECORD_HEAD_SIZE + 255 + 1)	/* maximum length from after '=' through the checksum */

/* Types (as defined by Intel HEX) */
#define RECORD_DATA				0x00		/* data */
#define RECORD_EOF				0x01		/* end of file */
#define RECORD_SEGMENT			0x02		/* extended segment address (adds 16 times the value to the addresses of
											 * the data that follows) */
#define RECORD_START_SEGMENT	0x03		/* start segment address (CS:IP) */
#define RECORD_LINEAR			0x04		/* extended linear address (upper 16 bits of the addresses of the data
											 * that follows) */
#define RECORD_START_LINEAR		0x05		/* start linear address */

/*
 * The name line after the size line of 'Z' (what is sent: the file name of the kernel, or the path to write on the SD
 * card). It is only shown on the status line, and is 1 to TRANSFER_NAME_MAX characters from 0x20 to 0x7E. gantry
 * replaces other characters with '?' and cuts a name that is too long
 */

#define TRANSFER_NAME_MAX		255

/*
 * The restart signal (a run of 0x80, then 'R'). The run of 0x80 flushes out a binary record that an earlier,
 * interrupted transfer may have left unfinished. gantry sends RESTART_FLUSH_COUNT of them. After an error, the
 * bootloader accepts only an 'R' that comes right after at least RESTART_FLUSH_MIN of them (so that a 0x52 in the rest
 * of a transfer is not taken as 'R'). Where it waits for a command, it skips 0x80
 */

#define RESTART_FLUSH			0x80
#define RESTART_FLUSH_COUNT		512
#define RESTART_FLUSH_MIN		64

#ifndef __ASSEMBLER__
/* Even after flushing out the rest of an interrupted binary record, at least RESTART_FLUSH_MIN remain */
_Static_assert (RESTART_FLUSH_COUNT - RECORD_MAX_SIZE >= RESTART_FLUSH_MIN,
                "the restart signal must leave RESTART_FLUSH_MIN bytes after flushing a record");
#endif

/*
 * Speed ('B', 'K', 'E'). After "#BAUD:ok" for 'B' or 'K', gantry sends BAUD_CONFIRM_TOKEN at the new speed. If it does
 * not arrive within BAUD_CONFIRM_TIMEOUT_MS, the bootloader goes back to the previous speed (gantry finishes sending
 * within that time)
 */

#define BAUD_CONFIRM_TOKEN		"\r\r\r\n\n\n"
#define BAUD_CONFIRM_TIMEOUT_MS	1000
#define ECHO_MAX_SIZE			0x100000	/* maximum amount for 'E' (1 MB; --baudscan of gantry stays within it) */
#define SCREEN_MAX_BAUD_FAST	3000000		/* maximum for 'B' while the screen is on: the 64-bit images for the Pi 3
											 * and 4 */
#define SCREEN_MAX_BAUD_SLOW	1500000		/* the same, for the other images (screen.h of the bootloader selects
											 * one) */

/* Start */

/*
 * The address where the firmware loads a kernel. It is also the lowest address that the bootloader can write to, and
 * gantry places kernel*.img from here and uses it to explain an address error
 */
#define KERNEL_BASE_32			0x8000		/* 32-bit images */
#define KERNEL_BASE_64			0x80000		/* 64-bit images */

#define MAX_LOADER_DELAY_MS		5000		/* maximum of loaderdelay in cmdline.txt (kept within the time that
											 * gantry waits for the ready mark) */
#define VARIANT_PREFIX			"#VARIANT:"	/* start of the mark in an img that tells which image it is
											 * ("#VARIANT:<AARCH> <RASPPI>") */

/* Log lines ("#LOG:") */

#define LOG_SEND_SIZE			2048		/* maximum amount sent at once before the next response (gantry can hold
											 * this much) */

/* SD card */

#define SD_BUFFER_SIZE			0x6000000	/* maximum size of a file for 'G' and 'P' (96 MB) */
#define SD_PATH_MAX				255			/* maximum length of a path (without the '\0') */
/* The name of the temporary file that 'W' makes in the same folder when it replaces an existing file ('P' rejects
 * this name, and --sdput of gantry also refuses it before sending) */
#define SD_TEMP_NAME			"GANTRY.TMP"

#ifndef __ASSEMBLER__
/* The name in 'Z' for --sdput (a path on the SD card) can be sent without cutting it */
_Static_assert (TRANSFER_NAME_MAX >= SD_PATH_MAX, "a transfer name must hold an SD card path");
#endif

/* Kinds of errors (the hundreds digit of the number in "#ERR:sd <number>") */
#define SD_ERROR_NO_CARD		1			/* no card */
#define SD_ERROR_RESET			2			/* the reset of the EMMC does not finish */
#define SD_ERROR_CLOCK			3			/* the clock is unknown or does not become stable */
#define SD_ERROR_CMD_TIMEOUT	4			/* no response to a command */
#define SD_ERROR_CMD			5			/* command error (CRC and so on) */
#define SD_ERROR_DATA			6			/* data error or timeout */
#define SD_ERROR_NOT_READY		7			/* the card does not become ready (ACMD41, CMD13) */
#define SD_ERROR_VERSION		8			/* the EMMC is older than SDHCI 3.0 */
#define SD_ERROR_BUFFER			9			/* the read/write order of the EMMC data buffer is still off after
											 * correcting it */

/* Numbers in "#ERR:fs <number>" (FRESULT of FatFs) that get extra words */
#define FS_ERROR_NO_FILESYSTEM	13			/* FR_NO_FILESYSTEM (no FAT file system) */

/* Rows of screen pixels ('S'; capture.h of the bootloader compresses them) */

#define CAPTURE_ROW_RUNS		0x00		/* start of a row: a list of runs follows */
#define CAPTURE_ROW_REPEAT		0x01		/* start of a row: the same as the previous row */
#define CAPTURE_RUN_MAX			256			/* maximum number of pixels in one run */

#endif
