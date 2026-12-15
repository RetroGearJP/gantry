/*
 * crc32.h - CRC-32 (the same as zlib)
 *
 * The running value starts from 0xFFFFFFFF, crc32_update () adds to it, and the CRC-32 is the final value inverted.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef CRC32_H
#define CRC32_H

#include "io.h"

#define CRC32_INITIAL	0xFFFFFFFFU

/* Returns nCRC (the running value) with nLength bytes of pData added. It computes one bit at a time (without a
 * table; handling a 16-byte data record ('=' and 21 bytes), including the CRC, fits in the gaps of the reception) */
u32 crc32_update (u32 nCRC, const u8 *pData, unsigned nLength);

#endif
