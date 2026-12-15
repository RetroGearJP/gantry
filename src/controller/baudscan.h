/*
 * baudscan.h - --baudscan: checks which speeds work with this PC, serial adapter and bootloader
 *
 * For each speed, it tries whether the driver of the PC accepts it, whether the bootloader accepts it ('K', which
 * switches like 'B' but makes the bootloader put the failures into one yellow line of the log on its screen), whether
 * the two can communicate after the switch, and whether a larger amount of data gets through in both directions without
 * errors ('E'). It prints the results and the fastest speed that passed.
 * For the option, see "--baudscan" in docs/controller.md.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef BAUDSCAN_H
#define BAUDSCAN_H

#include "link.h"

#define BAUDSCAN_MAX_BAUD	3000000U	/* the fastest speed to try */

/* Call it after receiving the ready mark at nBootBaud (--bootbaud). Only speeds from which the restart signal can
 * bring the bootloader back to nBootBaud (loader_can_restart_from ()) are tried, so this must be true of
 * BAUDSCAN_MAX_BAUD. At the end, the bootloader is waiting at nBootBaud. Returns 0 if all speeds were checked (even
 * if none passed); on a port error, or if the bootloader is lost, prints that and returns -1 */
int baudscan_run (TLink *pLink, unsigned nBootBaud);

#endif
