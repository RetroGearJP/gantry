/*
 * fb.c - The HDMI screen (framebuffer), and drawing characters in columns
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "fb.h"
#include "io.h"
#include "mbox.h"
#include "font.h"

#define DEFAULT_WIDTH		640	/* if the size of the display is unknown */
#define DEFAULT_HEIGHT		480
#define DEPTH				16
#define MAX_SCALE			2
#define SCALE_MIN_COLUMNS	100	/* characters are doubled on a screen where this many columns fit when doubled (1600
								 * pixels wide or more); the longest board line (about 100 characters) then fits in
								 * one row even when doubled */

#define TAG_ALLOCATE_BUFFER	0x00040001
#define TAG_GET_PITCH		0x00040008
#define TAG_SET_PHYS_SIZE	0x00048003
#define TAG_SET_VIRT_SIZE	0x00048004
#define TAG_SET_DEPTH		0x00048005
#define TAG_SET_VIRT_OFFSET	0x00048009

static uptr s_ulFrameBuffer;
static unsigned s_nPitch;		/* bytes in one row of pixels */
static unsigned s_nWidth;
static unsigned s_nHeight;
static unsigned s_nScaleShift;	/* 0: a character is 8x16 pixels, 1: 16x32 */
static unsigned s_nColumns;
static unsigned s_nRows;

/* Allocate a screen of nWidth x nHeight through the mailbox. Returns 0 on success */
static int allocate (unsigned nWidth, unsigned nHeight)
{
	volatile u32 Buffer[32] __attribute__ ((aligned (16))) =
	{
		sizeof Buffer,
		MBOX_REQUEST,
		TAG_SET_PHYS_SIZE,		8, 8, nWidth, nHeight,	/* [2] */
		TAG_SET_VIRT_SIZE,		8, 8, nWidth, nHeight,	/* [7] */
		TAG_SET_DEPTH,			4, 4, DEPTH,			/* [12] */
		TAG_SET_VIRT_OFFSET,	8, 8, 0, 0,				/* [16] */
		TAG_ALLOCATE_BUFFER,	8, 4, 16, 0,			/* [21] alignment */
		TAG_GET_PITCH,			4, 0, 0,				/* [26] */
		MBOX_TAG_END									/* [30] */
	};

	if (   mbox_property (Buffer) != 0
	    || Buffer[5] == 0 || Buffer[6] == 0
	    || Buffer[15] != DEPTH
	    || Buffer[24] == 0
	    || Buffer[29] < Buffer[5] * 2)			/* bytes per row >= width x 2 */
	{
		return -1;
	}

	/*
	 * Even if the firmware allocates more than was asked for, only FB_MAX_WIDTH x FB_MAX_HEIGHT is drawn and captured
	 * (the buffers for lines and for capturing (capture.c) have that size; the bytes per row are used as allocated)
	 */
	s_nWidth = Buffer[5] < FB_MAX_WIDTH ? Buffer[5] : FB_MAX_WIDTH;
	s_nHeight = Buffer[6] < FB_MAX_HEIGHT ? Buffer[6] : FB_MAX_HEIGHT;
	s_ulFrameBuffer = Buffer[24] & 0x3FFFFFFF;	/* bus address to ARM address */
	s_nPitch = Buffer[29];

	return 0;
}

int fb_init (void)
{
	unsigned nWidth = DEFAULT_WIDTH;
	unsigned nHeight = DEFAULT_HEIGHT;

	u32 Size[2];
	if (   mbox_get_tag (TAG_GET_DISPLAY_SIZE, Size, 2) == 0
	    && Size[0] >= 640 && Size[0] <= 4096
	    && Size[1] >= 480 && Size[1] <= 2160)
	{
		nWidth = Size[0];
		nHeight = Size[1];
	}

	if (nWidth > FB_MAX_WIDTH || nHeight > FB_MAX_HEIGHT)
	{
		nWidth = FB_MAX_WIDTH;
		nHeight = FB_MAX_HEIGHT;
	}

	if (allocate (nWidth, nHeight) != 0)
	{
		return -1;
	}

	s_nScaleShift = s_nWidth / (FONT_WIDTH * MAX_SCALE) >= SCALE_MIN_COLUMNS ? 1 : 0;
	s_nColumns = s_nWidth / fb_cell_width ();
	s_nRows = s_nHeight / fb_cell_height ();
	if (s_nColumns > FB_MAX_COLUMNS)
	{
		s_nColumns = FB_MAX_COLUMNS;
	}

	fb_fill_rect (0, 0, s_nWidth, s_nHeight, COLOR_BLACK);

	return 0;
}

unsigned fb_width (void)
{
	return s_nWidth;
}

unsigned fb_height (void)
{
	return s_nHeight;
}

unsigned fb_columns (void)
{
	return s_nColumns;
}

unsigned fb_rows (void)
{
	return s_nRows;
}

unsigned fb_cell_width (void)
{
	return FONT_WIDTH << s_nScaleShift;
}

unsigned fb_cell_height (void)
{
	return FONT_HEIGHT << s_nScaleShift;
}

const volatile u32 *fb_row (unsigned y)
{
	return (const volatile u32 *) (s_ulFrameBuffer + (uptr) y * s_nPitch);
}

void fb_fill_rect (unsigned x, unsigned y, unsigned nWidth, unsigned nHeight, u32 nColor)
{
	u32 nTwoPixels = nColor << 16 | nColor;

	for (unsigned j = 0; j < nHeight; j++)
	{
		uptr ulAddress = s_ulFrameBuffer + (uptr) (y + j) * s_nPitch + x * 2;
		for (unsigned i = 0; i < nWidth / 2; i++, ulAddress += 4)
		{
			write32 (ulAddress, nTwoPixels);
		}
	}
}

void fb_draw_glyph_row (unsigned nColumn, unsigned nRow, char c, unsigned nGlyphRow,
                        u32 nForeground, u32 nBackground)
{
	if (c < FONT_FIRST || c > FONT_LAST)
	{
		c = '?';
	}

	unsigned nGlyphBits = font_glyphs[c - FONT_FIRST][nGlyphRow];

	/* 2 pixels per word. When scaled up, each pixel is put twice side by side */
	unsigned nWords = FONT_WIDTH / 2 << s_nScaleShift;
	u32 Words[FONT_WIDTH / 2 * MAX_SCALE];
	for (unsigned i = 0; i < nWords; i++)
	{
		unsigned nLeftBit = (2 * i) >> s_nScaleShift;
		unsigned nRightBit = (2 * i + 1) >> s_nScaleShift;

		Words[i] =   ((nGlyphBits & (0x80 >> nRightBit)) ? nForeground : nBackground) << 16
		           | ((nGlyphBits & (0x80 >> nLeftBit)) ? nForeground : nBackground);
	}

	uptr ulAddress =   s_ulFrameBuffer
	                 + (uptr) ((nRow * FONT_HEIGHT + nGlyphRow) << s_nScaleShift) * s_nPitch
	                 + (nColumn * FONT_WIDTH << s_nScaleShift) * 2;

	/* When scaled up, write the same pixel row twice, one below the other */
	for (unsigned nCopy = 0; nCopy < 1U << s_nScaleShift; nCopy++, ulAddress += s_nPitch)
	{
		for (unsigned i = 0; i < nWords; i++)
		{
			write32 (ulAddress + i * 4, Words[i]);
		}
	}
}

void fb_begin_glyph (TGlyph *pGlyph, unsigned nColumn, unsigned nRow, char c, u32 nColor)
{
	pGlyph->bActive = 1;
	pGlyph->nColumn = nColumn;
	pGlyph->nRow = nRow;
	pGlyph->c = c;
	pGlyph->nColor = nColor;
	pGlyph->nGlyphRow = 0;
}

void fb_draw_glyph (TGlyph *pGlyph)
{
	fb_draw_glyph_row (pGlyph->nColumn, pGlyph->nRow, pGlyph->c, pGlyph->nGlyphRow, pGlyph->nColor, COLOR_BLACK);
	if (++pGlyph->nGlyphRow >= FONT_HEIGHT)
	{
		pGlyph->bActive = 0;
	}
}

unsigned fb_draw_text (unsigned nColumn, unsigned nRow, const char *pText, unsigned nLength,
                       u32 nForeground, u32 nBackground)
{
	if (nRow >= s_nRows)
	{
		return nColumn;
	}

	for (; nLength > 0 && nColumn < s_nColumns && *pText != '\0'; nLength--, nColumn++, pText++)
	{
		for (unsigned nGlyphRow = 0; nGlyphRow < FONT_HEIGHT; nGlyphRow++)
		{
			fb_draw_glyph_row (nColumn, nRow, *pText, nGlyphRow, nForeground, nBackground);
		}
	}

	return nColumn;
}

void fb_clear_row (unsigned nRow, u32 nColor)
{
	if (nRow >= s_nRows)
	{
		return;
	}

	unsigned nCellHeight = fb_cell_height ();
	fb_fill_rect (0, nRow * nCellHeight, s_nWidth, nCellHeight, nColor);
}
