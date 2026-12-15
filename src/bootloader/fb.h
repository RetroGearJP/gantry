/*
 * fb.h - The HDMI screen (framebuffer), and drawing characters in columns
 *
 * It allocates a 16-bit (RGB565) screen through the mailbox, with the size of the display (but at most FB_MAX_WIDTH x
 * FB_MAX_HEIGHT; the firmware scales it up for a larger display).
 * Characters are 8x16 pixels, and are doubled on a screen where 100 columns still fit when doubled (1600 pixels wide or
 * more).
 * The screen is used as columns and rows of characters. The data cache is not used, so pixels are written directly to
 * memory two at a time (as 32-bit words).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef FB_H
#define FB_H

#include "io.h"
#include "font.h"

#define FB_MAX_WIDTH	1920
#define FB_MAX_HEIGHT	1080
#define FB_MAX_COLUMNS	(FB_MAX_WIDTH / FONT_WIDTH)

/* RGB565 */
#define COLOR_BLACK		0x0000
#define COLOR_WHITE		0xFFFF
#define COLOR_GRAY		0xAD55
#define COLOR_BLUE		0x0011
#define COLOR_GREEN		0x07E0
#define COLOR_YELLOW	0xFFE0
#define COLOR_RED		0xF800
#define COLOR_CYAN		0x07FF

/* Allocate the screen and fill it with black. Returns 0 on success. If it fails, do not call the other functions */
int fb_init (void);

unsigned fb_width (void);		/* pixels */
unsigned fb_height (void);
unsigned fb_columns (void);		/* number of character columns and rows */
unsigned fb_rows (void);
unsigned fb_cell_width (void);	/* pixels of one character */
unsigned fb_cell_height (void);

/* The start of pixel row y (2 pixels per word; the left pixel is in the lower 16 bits) */
const volatile u32 *fb_row (unsigned y);

/* Fill a rectangle. x and nWidth must be even (2 pixels per word) */
void fb_fill_rect (unsigned x, unsigned y, unsigned nWidth, unsigned nHeight, u32 nColor);

/* Draw pixel row nGlyphRow (0 to FONT_HEIGHT - 1) of the character c at column nColumn, row nRow */
void fb_draw_glyph_row (unsigned nColumn, unsigned nRow, char c, unsigned nGlyphRow,
                        u32 nForeground, u32 nBackground);

/* A character that is drawn one pixel row at a time on a black background */
typedef struct
{
	int			bActive;			/* drawing is in progress */
	unsigned	nColumn;
	unsigned	nRow;
	char		c;
	u32			nColor;
	unsigned	nGlyphRow;			/* the next pixel row to draw */
}
TGlyph;

/* Start drawing (does not draw yet) */
void fb_begin_glyph (TGlyph *pGlyph, unsigned nColumn, unsigned nRow, char c, u32 nColor);

/* Draw the next pixel row. Sets bActive to 0 when the character is finished */
void fb_draw_glyph (TGlyph *pGlyph);

/* Draw up to nLength characters of pText (or up to a '\0') from column nColumn of row nRow.
 * What goes beyond the columns of the screen is not drawn. Returns the column after the text */
unsigned fb_draw_text (unsigned nColumn, unsigned nRow, const char *pText, unsigned nLength,
                       u32 nForeground, u32 nBackground);

/* Fill character row nRow with the color nColor up to the right edge */
void fb_clear_row (unsigned nRow, u32 nColor);

#endif
