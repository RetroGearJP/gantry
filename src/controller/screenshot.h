/*
 * screenshot.h - --screenshot:FILE (receives the bootloader's screen with 'S' and writes it as PNG)
 *
 * The compressed rows are described in capture.h of the bootloader.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef SCREENSHOT_H
#define SCREENSHOT_H

#include "link.h"

/* Call it after the ready mark. Writes the screen to pFileName as PNG. Returns 0 on success, or prints the error and
 * returns -1 */
int screenshot_take (TLink *pLink, const char *pFileName);

#endif
