/*
 * baud.c - Switching the speed. See baud.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "baud.h"
#include "uart.h"
#include "timer.h"
#include "screen.h"
#include "protocol.h"

/* Returns 1 if pToken is received within nTimeoutMicros microseconds. When a character differs after a partial
 * match, matching starts again only from the beginning, so it can miss one (the confirmation arrives several times) */
static int wait_for_token (const char *pToken, unsigned nTimeoutMicros)
{
	const char *p = pToken;
	unsigned nStart = timer_micros ();

	while (timer_micros () - nStart < nTimeoutMicros)
	{
		if (!uart_rx_ready ())
		{
			continue;
		}

		char c = (char) uart_getc ();
		if (c != *p)
		{
			p = pToken;
		}
		if (c == *p && *++p == '\0')
		{
			return 1;
		}
	}

	return 0;
}

void baud_switch (unsigned nBaud)
{
	unsigned nOldBaud = uart_get_baud ();

	/* A refusal does not go into the error state (it just restarts) */
	int nRefused = uart_check_baud (nBaud) != 0 ? SCREEN_BAUD_BAD
	             : screen_is_active () && nBaud > SCREEN_MAX_BAUD ? SCREEN_BAUD_TOO_FAST : -1;
	if (nRefused >= 0)
	{
		screen_reply ("#ERR:baud\r\n");
		screen_baud (nOldBaud, nBaud, nRefused);

		return;
	}

	screen_reply ("#BAUD:ok\r\n");
	uart_set_baud (nBaud);						/* finishes sending the response first */

	if (wait_for_token (BAUD_CONFIRM_TOKEN, BAUD_CONFIRM_TIMEOUT_MS * 1000U))
	{
		screen_baud (nOldBaud, nBaud, SCREEN_BAUD_OK);
	}
	else
	{
		uart_set_baud (nOldBaud);
		screen_baud (nOldBaud, nBaud, SCREEN_BAUD_NO_CONFIRM);
	}
}

int baud_back_on_break (void)
{
	unsigned nBaud = uart_get_baud ();
	if (nBaud == BOOT_BAUD || !uart_break_pending ())
	{
		return 0;
	}

	uart_set_baud (BOOT_BAUD);					/* also discards the characters received */
	uart_take_rx_errors ();
	screen_baud (nBaud, BOOT_BAUD, SCREEN_BAUD_BREAK);

	return 1;
}

void baud_back_to_boot (void)
{
	uart_flush ();

	unsigned nBaud = uart_get_baud ();
	if (nBaud != BOOT_BAUD)
	{
		uart_set_baud (BOOT_BAUD);
		screen_baud (nBaud, BOOT_BAUD, SCREEN_BAUD_OK);
	}
}
