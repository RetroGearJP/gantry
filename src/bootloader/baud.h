/*
 * baud.h - Switching the speed
 *
 * The start speed is BOOT_BAUD. The speed is switched by a command of gantry, and set back by the restart signal of
 * the next gantry (which looks like a break) or when a kernel is started. Each switch is shown on the screen
 * (screen_baud ()).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef BAUD_H
#define BAUD_H

/* The speed after a reset. The Makefile passes it from BOOTBAUD_DEFAULT in config.mk (make BOOTBAUD=n) */
#ifndef BOOT_BAUD
#error BOOT_BAUD must be given (the Makefile takes it from config.mk)
#endif

/*
 * Switch to nBaud. Returns "#BAUD:ok" and switches; if the confirmation of gantry (BAUD_CONFIRM_TOKEN) does not arrive,
 * goes back to the previous speed. For a speed that cannot be made, or one that is too high for showing the screen, it
 * only returns "#ERR:baud"
 */
void baud_switch (unsigned nBaud);

/*
 * If a break was received while waiting at a speed other than BOOT_BAUD, go back to BOOT_BAUD and return 1 (the caller
 * restarts). After an error or an interruption, the bootloader keeps waiting at the transfer speed, but the next gantry
 * sends the restart signal at BOOT_BAUD. At a higher speed, 0x80 and 'R' sent at a low speed look like 0 for longer
 * than one character, that is, like a break (0x80 at 115200 is 64 bits of 0 at 921600). Going back at that point makes
 * the next transfer possible without --reset.
 * A break is 0 for longer than one character (10 bits: start, 8 bits, stop), so the 8 bits of 0 in 0x80 become one only
 * if the current speed is higher than 1.25 times BOOT_BAUD (above 144000 for 115200; this is true of the usual speeds
 * from 230400 up). From a lower speed, it cannot go back, and a reset is needed.
 * It also goes back on a real break, but that does no harm, because it only restarts.
 */
int baud_back_on_break (void);

/* Go back to BOOT_BAUD. Waits until the response has been sent out (before starting a kernel, so that a kernel that
 * does not set up the UART again can also send at that speed) */
void baud_back_to_boot (void);

#endif
