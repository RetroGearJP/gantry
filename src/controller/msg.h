/*
 * msg.h - Printing errors and warnings
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef MSG_H
#define MSG_H

#include <stddef.h>

/* Set the name printed in front of messages to the file name part of the path used to start the program (argv[0])
 * (without .exe; it stays "gantry" if the path is NULL or empty) */
void msg_set_program_name (const char *pArgV0);

/* Print to standard error with "<program name>: " in front. Standard output is flushed first, so that this does not
 * mix with the progress shown there (if progress is shown, its line is ended with a line feed) */
void msg_error (const char *pFormat, ...) __attribute__ ((format (printf, 1, 2)));

/* Show progress on the current line of standard output, rewriting the line from its start (no line feed; "Uploading
 * ... 45%", for example).
 * It stays until the next msg_progress (), msg_progress_clear () or msg_line () */
void msg_progress (const char *pFormat, ...) __attribute__ ((format (printf, 1, 2)));

/* Show the progress "<pAction> <pName> ... N%" (msg_progress ()). N is ulDone as a percentage of ulTotal (100 if
 * ulTotal is 0) */
void msg_progress_percent (const char *pAction, const char *pName, size_t ulDone, size_t ulTotal);

/* If progress is shown, overwrite its characters with spaces and go back to the start of the line (a line that
 * wrapped because it was wider than the terminal is not cleared completely) */
void msg_progress_clear (void);

/* Clear the progress, then print ulLength characters of pText to standard output as one line (a log line of the
 * bootloader) */
void msg_line (const char *pText, size_t ulLength);

#endif
