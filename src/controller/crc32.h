/*
 * crc32.h - CRC-32 (IEEE 802.3, the same as zlib and PNG)
 *
 * Used to check the contents of hex files, files on the SD card, the rows of the screen, and the chunks of PNG.
 * It gives the same values as crc32.c of the bootloader.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef CRC32_H
#define CRC32_H

#include <stddef.h>

/* CRC-32 of ulSize bytes of pData */
unsigned long crc32_compute (const unsigned char *pData, size_t ulSize);

/* Read the " 0x<hex>" at the end of a response from the bootloader into *pulCRC32. Returns 0 on success, or -1 if
 * there is anything else */
int crc32_parse (const char *pText, unsigned long *pulCRC32);

/*
 * The words " (CRC-32 0x<ulGot>, but <pOther> 0x<ulOther>)" to add to an error message when two CRC-32 values differ.
 * Empty if bShow (--verbose) is 0 (the user does not need to see the values). Valid until the next call
 */
const char *crc32_mismatch_note (int bShow, unsigned long ulGot, const char *pOther, unsigned long ulOther);

#endif
