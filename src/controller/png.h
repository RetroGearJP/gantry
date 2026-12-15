/*
 * png.h - Writes PNG (24-bit RGB)
 *
 * No library is used, so deflate is written only with uncompressed (stored) blocks. The file becomes slightly larger
 * than the bytes of the pixels (width x height x 3).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef PNG_H
#define PNG_H

/* Write pRGB (3 bytes per pixel, from the top row) to pFileName. Returns 0 on success; on error, deletes the partly
 * written file, prints the error and returns -1 */
int png_write (const char *pFileName, const unsigned char *pRGB, unsigned long ulWidth, unsigned long ulHeight);

#endif
