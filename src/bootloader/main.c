/*
 * main.c - A serial loader that receives Intel HEX images (the Gantry bootloader)
 *
 * It does the setup at start, sends the ready mark, and repeats the sessions with gantry (session.c).
 *
 * cmdline.txt: with "loaderdelay=<ms>", it waits for that time after a reset before the first ready mark (it does not
 * wait without it; the maximum is MAX_LOADER_DELAY_MS). Circle ignores this option (it just becomes an option of the
 * application). The other option is loaderapp (app.h).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "io.h"
#include "app.h"
#include "baud.h"
#include "cmdline.h"
#include "screen.h"
#include "session.h"
#include "timer.h"
#include "uart.h"
#include "version.h"
#include "protocol.h"

#define LOADER_DELAY_OPTION		"loaderdelay"

#define BANNER					"#READY:" PROTOCOL_VERSION " " LOADER_VERSION "\r\n"

/* x0-x3 / r0-r3 from the firmware, passed to the kernel unchanged (boot*.S) */
uptr BootRegs[4];

/* The image mark. gantry checks it before it writes a kernel*.img to the SD card */
static const char Variant[] __attribute__ ((used)) = VARIANT_MARK;

void loader_main (void) __attribute__ ((noreturn));		/* entered from boot*.S */

/*
 * Wait for the time of loaderdelay in cmdline.txt, showing the time left on the status line. After a reset, a monitor
 * can take several seconds to show a picture again (about 3 seconds with the monitor that was tested). Without the
 * wait, at a high speed, the kernel would replace the screen before the bootloader's screen can be seen
 */
static void wait_loader_delay (unsigned nMillis)
{
	screen_delay_waiting ();

	unsigned nStart = timer_micros ();
	unsigned nElapsed;
	while ((nElapsed = timer_micros () - nStart) < nMillis * 1000U)
	{
		screen_countdown (nMillis * 1000U - nElapsed);
	}
}

/* Send the ready mark */
static void send_banner (void)
{
	screen_verbose (0);						/* the verbose log lasts only for the run of gantry that asked for it (it
											 * asks after each ready mark) */
	screen_waiting ();

	screen_reply (BANNER);

	/*
	 * What arrived before the ready mark is old, so it is discarded together with its receive errors. gantry sends only
	 * after it has seen the ready mark, so no real data has arrived yet. What is discarded is, for example, the rest of
	 * the restart signal (including what overflowed while the screen was drawn) and characters that were garbled
	 * because the UART was enabled in the middle of a character after a reset. Reading them would cause "#ERR:command"
	 * or "#ERR:overrun". Whether to start the application of loaderapp is decided by the characters that arrive after
	 * this.
	 */
	uart_drain_rx ();
	uart_take_rx_errors ();
}

void loader_main (void)
{
	unsigned nLoaderDelayMillis = cmdline_get_number (LOADER_DELAY_OPTION, 0, MAX_LOADER_DELAY_MS);

	if (uart_init (BOOT_BAUD) != 0)
	{
		for (;;)
		{
			/* BOOT_BAUD cannot be made. There is nothing that can be done */
		}
	}

	screen_init (nLoaderDelayMillis, BOOT_BAUD);
	wait_loader_delay (nLoaderDelayMillis);
	app_check ();

	/* Only after the first ready mark after a reset: put what was found out at start into the send queue for gantry
	 * (if it were sent together with the ready mark, it would be lost when there is no gantry), and wait to start
	 * the application (a restart after an error does not start it) */
	send_banner ();
	screen_report_power ();
	app_start ();
	session_run ();

	for (;;)
	{
		send_banner ();
		session_run ();
	}
}
