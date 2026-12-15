/*
 * connect.h - Connecting to the bootloader: resetting the Pi (--reset), the ready mark, and switching to the transfer
 * speed (--xferbaud)
 *
 * Functions that return an error print it before they return -1.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef CONNECT_H
#define CONNECT_H

#include "link.h"
#include "options.h"

/* Assert the line that is wired to the RUN pin of the Pi, to reset the Pi. Returns 0 on success */
int connect_reset (TSerial *pSerial, TSerialLine Line);

/*
 * On pSerial, opened at --bootbaud: reset the Pi if --reset is given, receive the ready mark and print the version,
 * then switch to the transfer speed. If it cannot switch, it prints the reason as a warning and stays at --bootbaud (it
 * receives the ready mark again).
 * Returns 0 on success, and then pLink is ready for use
 */
int connect_loader (TLink *pLink, TSerial *pSerial, const TOptions *pOptions);

#endif
