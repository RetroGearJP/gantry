/*
 * cmdline.h - Options on the kernel command line (cmdline.txt)
 *
 * The command line passed by the firmware is read through the mailbox (the same as Circle). Applications made with
 * Circle ignore options that they do not know, so the options of the bootloader can be in the same cmdline.txt as those
 * of the application.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef CMDLINE_H
#define CMDLINE_H

/* Return the value of the option "pName=<decimal>". Returns nDefault if there is no such option, if its value does
 * not start with a digit, or if the command line cannot be read. A value larger than nMax becomes nMax. The command
 * line is read through the mailbox at each call. */
unsigned cmdline_get_number (const char *pName, unsigned nDefault, unsigned nMax);

/* Store the value of the option "pName=<text>" (up to the next white space) in pBuffer, ended by '\0', and return
 * its length. Returns 0 (with pBuffer empty) if there is no such option, if its value is empty, longer than nSize -
 * 1 characters or contains a character outside 0x21 to 0x7E, or if the command line cannot be read. The command line
 * is read through the mailbox at each call. */
unsigned cmdline_get_text (const char *pName, char *pBuffer, unsigned nSize);

#endif
