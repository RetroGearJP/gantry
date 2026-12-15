/*
 * app.h - Starting the application given by loaderapp in cmdline.txt
 *
 * With "loaderapp=<path on the SD card>", if gantry sends nothing for a short time (APP_WAIT_MS) after the first ready
 * mark after a reset, that file is read and started (it is not started if gantry connects). It is read to the address
 * where the firmware loads a kernel of that name (kernel.h).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef APP_H
#define APP_H

/*
 * Call it before the first ready mark: reads loaderapp, and checks whether the application can be started (its bitness,
 * whether the file exists, and its size). If it cannot, the error is shown on the screen. This is checked before the
 * ready mark so that the error is also reported when gantry with --reset connects and the application is not started
 * (gantry sends only after it has seen the ready mark, so the input does not overflow while the SD card is read)
 */
void app_check (void);

/*
 * Call it after the first ready mark: if there is an application, wait for gantry and then start it. It returns if
 * there is no loaderapp, if the application cannot be started (the error is shown on the screen, and also sent to
 * gantry before the next response), or if gantry connects (the characters received are left unread). It sends no
 * response (there is no gantry)
 */
void app_start (void);

#endif
