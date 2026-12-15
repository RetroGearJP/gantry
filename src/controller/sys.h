/*
 * sys.h - The OS-specific parts: serial ports, time, waiting, and folders on the PC
 *
 * Implemented by sys_win32.c (Windows) and sys_posix.c (Linux and macOS). Both are compiled on every OS, and the one
 * that is not used is empty. Errors are printed here before returning.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef SYS_H
#define SYS_H

#include <stddef.h>

typedef struct TSerial TSerial;

/*
 * Open the port pName at nBaud (8 bits, no parity, 1 stop bit, no flow control).
 * DTR and RTS are turned off, because one of them is wired to the RUN pin of the Pi. Reads do not wait.
 * On Windows, "COMn" is opened as "\\.\COMn" (COM10 and above can only be opened in this form), and "/dev/ttySn" is
 * taken as "COMn" (the convention of WSL and of Rules.mk of Circle; it is off by one from MSYS2, where /dev/ttyS0 is
 * COM1).
 * Returns NULL on error.
 */
TSerial *serial_open (const char *pName, unsigned nBaud);
void serial_close (TSerial *pSerial);

/* Change the speed. Returns 0 on success, -1 on error */
int serial_set_baud (TSerial *pSerial, unsigned nBaud);

/* 0 if this PC and port can use nBaud, -1 if not (prints nothing; the current speed does not change) */
int serial_check_baud (TSerial *pSerial, unsigned nBaud);

/* The output lines of the port that can be wired to the RUN pin of the Pi */
typedef enum
{
	SERIAL_DTR,
	SERIAL_RTS
}
TSerialLine;

#define SERIAL_LINE_NAME(Line)	((Line) == SERIAL_RTS ? "RTS" : "DTR")

/* Assert (bOn) or release the line. Returns 0 on success, -1 on error */
int serial_set_line (TSerial *pSerial, TSerialLine Line, int bOn);

/* Wait until everything has been handed to the OS. Returns 0 on success, -1 on error */
int serial_write (TSerial *pSerial, const void *pData, size_t ulLength);

/* Wait until what was written has been sent out */
void serial_drain (TSerial *pSerial);

/* Read what has arrived (without waiting). Returns the number of bytes read, or -1 on error */
int serial_read (TSerial *pSerial, void *pBuffer, size_t ulSize);

/* Discard what has arrived but has not been read */
void serial_purge_input (TSerial *pSerial);

/* Time */
unsigned long long sys_now_millis (void);	/* only increases; the starting point is not defined */
void sys_sleep_millis (unsigned nMillis);

/* Write the current time as "hh:mm:ss.mmm" */
void sys_format_time (char *pBuffer, size_t ulSize);

/* Store the current local time in *pTime. Set it to 0 if it is unknown */
struct tm;
void sys_local_time (struct tm *pTime);

/* Folders on the PC (for reading and writing folders with --sdput and --sdget) */

/* 1 if pPath is a folder, 0 if it does not exist or is not a folder */
int sys_is_folder (const char *pPath);

/* Make the folder pPath (one level only; nothing is done if the folder already exists). Returns 0 on success, or
 * prints the error and returns -1 */
int sys_make_folder (const char *pPath);

/*
 * Pass the contents of the folder pPath to pHandler one by one (without "." and "..", in no particular order). bFolder
 * is 1 for a folder. If pHandler returns a value other than 0, it stops there and returns that value. Returns 0 if
 * everything was passed; if the folder cannot be read, prints the error and returns -1
 */
typedef int TSysFolderHandler (void *pContext, const char *pName, int bFolder);
int sys_list_folder (const char *pPath, TSysFolderHandler *pHandler, void *pContext);

#endif
