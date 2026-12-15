/*
 * uart.c - PL011 UART0 on GPIO14/15 (on the RPi 5, the debug UART connector)
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "uart.h"
#include "board.h"
#include "mbox.h"
#include "io.h"
#include "format.h"

#define UART_DR		(UART0_BASE + 0x00)
	#define DR_ERRORS		(0x7 << 8)	/* framing, parity, break (errors of that character) */
#define UART_RSR	(UART0_BASE + 0x04)	/* UARTRSR when read, UARTECR when written */
	#define RSR_OE			(1 << 3)	/* overrun (UART_RX_OVERRUN shifted right by 8 bits) */
#define UART_FR		(UART0_BASE + 0x18)
	#define FR_BUSY			(1 << 3)
	#define FR_RXFE			(1 << 4)
	#define FR_TXFF			(1 << 5)
#define UART_IBRD	(UART0_BASE + 0x24)
#define UART_FBRD	(UART0_BASE + 0x28)
#define UART_LCRH	(UART0_BASE + 0x2C)
	#define LCRH_FEN		(1 << 4)
	#define LCRH_WLEN8		(3 << 5)
#define UART_CR		(UART0_BASE + 0x30)
	#define CR_UARTEN		(1 << 0)
	#define CR_TXE			(1 << 8)
	#define CR_RXE			(1 << 9)
#define UART_IMSC	(UART0_BASE + 0x38)
#define UART_ICR	(UART0_BASE + 0x44)

#define DEFAULT_CLOCK_RATE	48000000U

static unsigned s_nClockRate;
static unsigned s_nBaud;
static void (*s_pIdleHandler) (void);
static unsigned s_nRxErrors;	/* errors of the characters that uart_getc () received (UART_RX_* other than the
								 * overrun) */
static unsigned s_nActivity;	/* activity marks (UART_SEEN_*) */

static void gpio_init (void)
{
#if RASPPI <= 4
	u32 nValue = read32 (GPFSEL1);
	nValue &= ~(7 << 12);		/* GPIO14 */
	nValue |= 4 << 12;			/* ALT0: TXD0 */
	nValue &= ~(7 << 15);		/* GPIO15 */
	nValue |= 4 << 15;			/* ALT0: RXD0 */
	write32 (GPFSEL1, nValue);

#if RASPPI <= 3
	write32 (GPPUD, 0);			/* no pull on GPIO14 */
	spin (150);
	write32 (GPPUDCLK0, 1 << 14);
	spin (150);
	write32 (GPPUDCLK0, 0);

	write32 (GPPUD, 2);			/* pull-up on GPIO15 */
	spin (150);
	write32 (GPPUDCLK0, 1 << 15);
	spin (150);
	write32 (GPPUDCLK0, 0);
#else
	nValue = read32 (GPPUPPDN0);
	nValue &= ~(3 << (14 * 2));	/* no pull on GPIO14 */
	nValue &= ~(3 << (15 * 2));
	nValue |= 1 << (15 * 2);	/* pull-up on GPIO15 */
	write32 (GPPUPPDN0, nValue);
#endif
#endif
	/* The debug UART connector of the RPi 5 does not go through the GPIO pins, so there is nothing to do */
}

/* The divisor is 64 * clock / (16 * speed), rounded to the nearest integer */
static unsigned baud_divisor (unsigned nBaud)
{
	unsigned long long ullNum = (unsigned long long) s_nClockRate * 4;

	return (unsigned) ((ullNum + nBaud / 2) / nBaud);
}

int uart_check_baud (unsigned nBaud)
{
	if (nBaud == 0)
	{
		return -1;
	}

	unsigned nDivisor = baud_divisor (nBaud);
	if (   nDivisor < 64				/* IBRD >= 1 */
	    || nDivisor > 0xFFFF * 64 + 63)	/* IBRD <= 0xFFFF */
	{
		return -1;
	}

	/* Actual speed = 4 * clock / divisor. An error of up to 3 % is allowed */
	unsigned long long ullActual = (unsigned long long) s_nClockRate * 4 / nDivisor;
	unsigned long long ullDiff = ullActual > nBaud ? ullActual - nBaud : nBaud - ullActual;
	if (ullDiff * 100 > (unsigned long long) nBaud * 3)
	{
		return -1;
	}

	return 0;
}

int uart_set_baud (unsigned nBaud)
{
	if (uart_check_baud (nBaud) != 0)
	{
		return -1;
	}

	uart_flush ();

	unsigned nDivisor = baud_divisor (nBaud);

	write32 (UART_CR, 0);
	write32 (UART_IMSC, 0);
	write32 (UART_ICR, 0x7FF);
	write32 (UART_IBRD, nDivisor / 64);
	write32 (UART_FBRD, nDivisor % 64);
	write32 (UART_LCRH, LCRH_FEN | LCRH_WLEN8);	/* IBRD/FBRD take effect here */
	write32 (UART_CR, CR_UARTEN | CR_TXE | CR_RXE);

	s_nBaud = nBaud;

	uart_drain_rx ();					/* discard characters garbled during the switch */
	s_nActivity &= ~(UART_SEEN_FRAMING | UART_SEEN_BREAK);

	return 0;
}

int uart_init (unsigned nBaud)
{
	gpio_init ();

	s_nClockRate = mbox_get_clock_rate (CLOCK_ID_UART);
	if (s_nClockRate == 0)
	{
		s_nClockRate = DEFAULT_CLOCK_RATE;
	}

	/* The firmware may have used the UART, so stop it first (uart_flush does not wait for a stopped UART) */
	write32 (UART_CR, 0);

	return uart_set_baud (nBaud);
}

unsigned uart_get_baud (void)
{
	return s_nBaud;
}

unsigned uart_get_clock_rate (void)
{
	return s_nClockRate;
}

int uart_rx_ready (void)
{
	return !(read32 (UART_FR) & FR_RXFE);
}

void uart_set_idle_handler (void (*pHandler) (void))
{
	s_pIdleHandler = pHandler;
}

unsigned char uart_getc (void)
{
	while (read32 (UART_FR) & FR_RXFE)
	{
		if (s_pIdleHandler)
		{
			(*s_pIdleHandler) ();
		}
	}

	u32 nData = read32 (UART_DR);
	s_nRxErrors |= nData & DR_ERRORS;

	unsigned nSeen = UART_SEEN_RX;
	if (nData & DR_ERRORS)
	{
		nSeen |= (nData & UART_RX_BREAK) ? UART_SEEN_BREAK : UART_SEEN_FRAMING;
	}
	s_nActivity |= nSeen;

	return nData & 0xFF;
}

unsigned uart_take_activity (void)
{
	unsigned nActivity = s_nActivity;
	s_nActivity = 0;

	return nActivity;
}

unsigned uart_take_rx_errors (void)
{
	/*
	 * The overrun is taken from UARTRSR. It is set there as soon as the overflow happens, and cleared by writing to
	 * UARTECR. The overrun bit in UARTDR is not used, because it comes with the next character that enters the FIFO
	 * after it has room again. If it were used, an earlier overflow that was cleared here (from the restart signal
	 * while the screen was drawn, before the ready mark) would come with a character of real data that arrives later,
	 * and would cause an error.
	 */
	unsigned nErrors = s_nRxErrors | ((read32 (UART_RSR) & RSR_OE) ? UART_RX_OVERRUN : 0);

	write32 (UART_RSR, 0);				/* UARTECR: clears UARTRSR */
	s_nRxErrors = 0;

	return nErrors;
}

int uart_break_pending (void)
{
	return (s_nRxErrors & UART_RX_BREAK) != 0;
}

void uart_putc (char c)
{
	while (read32 (UART_FR) & FR_TXFF)
	{
		/* wait */
	}

	write32 (UART_DR, (u8) c);
	s_nActivity |= UART_SEEN_TX;
}

void uart_puts (const char *pString)
{
	while (*pString)
	{
		uart_putc (*pString++);
	}
}

void uart_put_dec (unsigned nValue)
{
	char Buffer[FORMAT_MAX_DIGITS + 1];
	Buffer[format_dec (Buffer, nValue)] = '\0';
	uart_puts (Buffer);
}

static void put_hex_digits (uptr ulValue, unsigned nMinDigits)
{
	char Buffer[FORMAT_MAX_DIGITS + 1];
	Buffer[format_hex (Buffer, ulValue, nMinDigits)] = '\0';
	uart_puts ("0x");
	uart_puts (Buffer);
}

void uart_put_hex (uptr ulValue)
{
	put_hex_digits (ulValue, 1);
}

void uart_put_crc (u32 nCRC)
{
	put_hex_digits (nCRC, FORMAT_CRC_DIGITS);
}

void uart_flush (void)
{
	if (!(read32 (UART_CR) & CR_UARTEN))
	{
		return;
	}

	while (read32 (UART_FR) & FR_BUSY)
	{
		/* wait */
	}
}

void uart_drain_rx (void)
{
	while (uart_rx_ready ())
	{
		read32 (UART_DR);
	}
}
