/*
 * session.h - The session with gantry
 *
 * The command characters and the values that both sides must share are in ../common/protocol.h.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef SESSION_H
#define SESSION_H

/* One session after the ready mark: receives commands and processes them. It returns when the bootloader is to
 * restart (to send the next ready mark), and does not return once a kernel has been started */
void session_run (void);

#endif
