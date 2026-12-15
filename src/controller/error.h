/*
 * error.h - Turns an error of the bootloader ("#ERR:<name>") into text for the user
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef ERROR_H
#define ERROR_H

/* Return the text for the error name pErrorName, which may be followed by a value (for example, "command 0x51" gives
 * "unexpected command 0x51 ('Q')", and "sd 441" gives "SD card error 441 (card did not answer)"). The text is valid
 * until the next call. An unknown name is returned as it is */
const char *error_describe (const char *pErrorName);

/* The explanation to add when an error in sending a kernel looks like a mix-up of 32-bit and 64-bit (see "32-bit and
 * 64-bit kernels" in docs/bootloader.md). NULL for other errors */
const char *error_explain_kernel (const char *pErrorName);

#endif
