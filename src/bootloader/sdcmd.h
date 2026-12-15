/*
 * sdcmd.h - The SD card commands ('I', 'L', 'G', 'D', 'N', 'M', 'T', 'C'; 'P' and 'W' are in sdput.h)
 *
 * session.c reads the command character and the arguments (paths, numbers); the functions here process the command and
 * send the response. Each function opens the SD card, and at the end (also after an error) closes it and sets the GPIO
 * pins back. Returns 0 on success; on an error, stores it in *pError and returns -1 (session.c sends "#ERR:").
 *
 * The screen (the log and the waiting display) must be completely drawn before the last byte of the response is sent.
 * gantry sends the next command as soon as it has received the response, and the UART is not read while drawing, so a
 * command with a long path that does not fit the receive FIFO (16 characters) would lose characters (a command of 17
 * characters lost its '\n' and everything stopped). The line with the result is written before the start of the
 * response (screen.h).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef SDCMD_H
#define SDCMD_H

#include "io.h"
#include "error.h"

/* 'I': information about the card (--sdinfo). Also written to the log */
int sdcmd_info (TLoaderError *pError);

/* 'L': the contents of a folder (size, attributes, date, time and name of each entry; pPath can be empty) */
int sdcmd_list (const char *pPath, TLoaderError *pError);

/* 'G': read a file and send it */
int sdcmd_get (const char *pPath, TLoaderError *pError);

/* 'D': delete a file or an empty folder ("denied" for a folder that is not empty) */
int sdcmd_delete (const char *pPath, TLoaderError *pError);

/* 'N': rename pOld to pNew (including a move to another folder). "exist" if pNew already exists */
int sdcmd_rename (const char *pOld, const char *pNew, TLoaderError *pError);

/* 'M': make a folder with the date and time nFatTime (in FAT form). "exist" if the name already exists */
int sdcmd_mkdir (const char *pPath, u32 nFatTime, TLoaderError *pError);

/* 'T': send information about a file or folder (size, attributes, FAT values of the date and time). If it does not
 * exist, stores "nofile" in *pError and returns 1 (not shown as an error on the screen) */
int sdcmd_stat (const char *pPath, TLoaderError *pError);

/* 'C': if the size of the file pPath is nSize and the CRC-32 of its contents is nCRC, return "#CMP:same" and write
 * "Unchanged" to the log. If it does not exist, is a folder, or has a different size or CRC-32, "#CMP:differs" (if
 * the size differs, the contents are not read) */
int sdcmd_compare (const char *pPath, unsigned nSize, u32 nCRC, TLoaderError *pError);

#endif
