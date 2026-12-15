/*
 * font.h - The 8x16 shapes of the printable ASCII characters (font.c)
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef FONT_H
#define FONT_H

#define FONT_WIDTH	8
#define FONT_HEIGHT	16
#define FONT_FIRST	0x20
#define FONT_LAST	0x7E

extern const unsigned char font_glyphs[FONT_LAST - FONT_FIRST + 1][FONT_HEIGHT];

#endif
