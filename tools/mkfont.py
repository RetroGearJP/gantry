#!/usr/bin/env python3
#
# mkfont.py - Makes src/bootloader/font.c from unscii-16.hex
#
#   python tools/mkfont.py tools/unscii-16.hex src/bootloader/font.c [CHARS]
#
# unscii-16.hex (unscii-16 by viznut, public domain, http://viznut.fi/unscii/) has one character on each line, in the
# form "code:32 hex digits". The 95 characters 0x20 to 0x7E are made into a C array, with 16 bytes for each character
# (one byte is one row of pixels, and the top bit is the leftmost pixel).
# If characters are given as the third argument, their shapes are shown with # and . (to check them).
#
# Copyright (c) 2026 the Gantry authors
# SPDX-License-Identifier: MIT
#
import sys

# FONT_FIRST, FONT_LAST and FONT_HEIGHT of font.h
FIRST = 0x20
LAST = 0x7E
HEIGHT = 16

HEADER = '''/*
 * font.c - The 8x16 shapes of the characters 0x20 to 0x7E
 *
 * Taken from unscii-16 by viznut (http://viznut.fi/unscii/, public domain).
 * A character has 16 rows, and the top bit is the leftmost pixel.
 * Made by tools/mkfont.py from tools/unscii-16.hex; do not edit it by hand.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "font.h"

const unsigned char font_glyphs[FONT_LAST - FONT_FIRST + 1][FONT_HEIGHT] =
{
'''


# Return a table that gives the bytes of the rows of pixels for a character code
def read_glyphs(path):
    glyphs = {}
    with open(path, encoding='ascii') as file:
        for line in file:
            if line.strip():
                code, rows = line.split(':')
                glyphs[int(code, 16)] = bytes.fromhex(rows)

    return glyphs


# One line of the array (one character)
def glyph_line(code, rows):
    assert len(rows) == HEIGHT, (code, rows)        # only 8x16 characters

    name = '0x%02X' % code
    if chr(code) not in ' */\\':        # leave out characters that cannot be seen or that would break the comment
        name += ' ' + chr(code)

    return '\t{' + ', '.join('0x%02X' % row for row in rows) + '},\t/* ' + name + ' */\n'


def show_glyph(rows):
    for row in rows:
        print(''.join('#' if row & (0x80 >> x) else '.' for x in range(8)))
    print()


def main():
    if len(sys.argv) < 3:
        print('Usage: mkfont.py unscii-16.hex font.c [chars]')
        return 2

    glyphs = read_glyphs(sys.argv[1])

    text = HEADER + ''.join(glyph_line(code, glyphs[code]) for code in range(FIRST, LAST + 1)) + '};\n'
    with open(sys.argv[2], 'w', encoding='utf-8', newline='\n') as file:
        file.write(text)

    if len(sys.argv) > 3:
        for char in sys.argv[3]:
            show_glyph(glyphs[ord(char)])

    return 0


if __name__ == '__main__':
    sys.exit(main())
