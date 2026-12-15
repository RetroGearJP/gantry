/*
 * uart.h - PL011 UART0 on GPIO14/15 (on the RPi 5, the debug UART connector)
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef UART_H
#define UART_H

#include "io.h"

/* Switch the GPIO pins to the UART, get the UART clock from the mailbox, and set the speed (returns 0 on success) */
int uart_init (unsigned nBaud);

/* Wait until the data has been sent out of the UART, change the speed, and discard the characters received.
 * Returns 0 on success, -1 for a speed that cannot be made within an error of 3 %. */
int uart_set_baud (unsigned nBaud);

/* Returns 0 for a speed that can be made within an error of 3 % */
int uart_check_baud (unsigned nBaud);

unsigned uart_get_baud (void);
unsigned uart_get_clock_rate (void);	/* Hz; correct after uart_init () */

int uart_rx_ready (void);				/* nonzero if a character has been received */
unsigned char uart_getc (void);			/* waits until a character arrives */

/* Receive errors (the bits of UARTDR in the PL011; parity is not used) */
#define UART_RX_FRAMING	(1 << 8)	/* there was no stop bit */
#define UART_RX_BREAK	(1 << 10)	/* 0 lasted longer than one character */
#define UART_RX_OVERRUN	(1 << 11)	/* the receive FIFO overflowed */

/* Return the receive errors since the last call (a combination of UART_RX_*), and clear them.
 * These are the errors of the characters that uart_getc () received, and of those lost in the meantime
 * (UART_RX_OVERRUN).
 * Errors of characters discarded by uart_drain_rx () are not included. */
unsigned uart_take_rx_errors (void);

/* Nonzero if uart_getc () has received a break since uart_take_rx_errors () (does not clear it) */
int uart_break_pending (void);

/* Marks of activity, for the lamps on the title line (lamp.c) */
#define UART_SEEN_RX		(1 << 0)	/* uart_getc () received a character */
#define UART_SEEN_TX		(1 << 1)	/* uart_putc () sent a character */
#define UART_SEEN_FRAMING	(1 << 2)	/* a received character had no stop bit (not counting breaks) */
#define UART_SEEN_BREAK		(1 << 3)	/* a break was received */

/* Return the activity marks since the last call (a combination of UART_SEEN_*), and clear them. They are kept
 * separately from uart_take_rx_errors (). A change of speed clears the error marks of the previous speed (FRAMING
 * and BREAK) */
unsigned uart_take_activity (void);

/* While uart_getc () waits, it calls pHandler repeatedly (0 stops this). Each call must be short (much shorter than
 * the time in which the 16-byte receive FIFO fills up). */
void uart_set_idle_handler (void (*pHandler) (void));
void uart_putc (char c);
void uart_puts (const char *pString);
void uart_put_dec (unsigned nValue);	/* sends it in decimal */
void uart_put_hex (uptr ulValue);		/* sends "0x" and it in hex (without leading zeros) */
void uart_put_crc (u32 nCRC);			/* sends a CRC-32 as "0x" and 8 hex digits */
void uart_flush (void);					/* waits until everything has been sent */
void uart_drain_rx (void);				/* discards the characters received */

#endif
