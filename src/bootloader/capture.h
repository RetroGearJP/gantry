/*
 * capture.h - Compresses the screen (the framebuffer) and sends it over the UART ('S')
 *
 * The response is "#SCREEN:<width> <height> <bytes> 0x<CRC-32>\r\n", followed by the compressed rows of pixels (<bytes>
 * bytes; the CRC-32 is of these rows). From the top row, each row is one of these (CAPTURE_* are in
 * ../common/protocol.h; gantry uses the same values to expand them):
 *   CAPTURE_ROW_REPEAT               the same as the previous row
 *   CAPTURE_ROW_RUNS and its runs    a run is 3 bytes, "count - 1 (1 byte), pixel (RGB565, low byte, high byte)";
 *                                    the runs fill the width of the row (no run crosses rows; the count is 1 to 256)
 * Nothing is drawn on the screen (it is the same before and after). The rows are made once to count the size and the
 * CRC, and made again to send them (the CRC is computed bit by bit and is slow, so it is not computed over the
 * uncompressed pixels).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef CAPTURE_H
#define CAPTURE_H

#include "protocol.h"

/* Send the screen. If there is no screen (it could not be allocated), sends nothing and returns -1 */
int capture_send (void);

#endif
