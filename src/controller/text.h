/*
 * text.h - Small functions for strings
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef TEXT_H
#define TEXT_H

#include <stddef.h>

/* Turn the value of a macro into a string (TEXT_OF_VALUE (DEFAULT_BOOT_BAUD) is "115200") */
#define TEXT_OF_NAME(x)		#x
#define TEXT_OF_VALUE(x)	TEXT_OF_NAME (x)

/* 1 if it is a printable ASCII character (0x20 to 0x7E; the characters allowed in paths on the SD card and in the
 * ready mark) */
int text_char_is_printable (char c);

/* 1 if all of the ulLength characters of pText are printable ASCII characters */
int text_is_printable (const char *pText, size_t ulLength);

/* 1 if pText ends with pEnd (letters are not case-sensitive) */
int text_ends_with (const char *pText, const char *pEnd);

/* Copy ulLength characters of pSource to pDest (its size is ulDestSize, at least 1) and end it with '\0' (what does
 * not fit is discarded) */
void text_copy (char *pDest, size_t ulDestSize, const char *pSource, size_t ulLength);

/* Append to the current text in pDest (its size is ulDestSize; what does not fit is discarded) */
void text_append (char *pDest, size_t ulDestSize, const char *pFormat, ...) __attribute__ ((format (printf, 3, 4)));

#endif
