/*
 * monitor.h - Shows the output of the started program (--monitor)
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef MONITOR_H
#define MONITOR_H

#include "sys.h"

/*
 * Print what is received to standard output line by line, each with the time of the PC (hh:mm:ss.mmm) in front.
 * CR is discarded, and LF ends a line. Ends after nSeconds seconds (never if 0).
 * Returns 0 when the time is up, -1 on a read error.
 */
int monitor_output (TSerial *pSerial, unsigned nSeconds);

#endif
