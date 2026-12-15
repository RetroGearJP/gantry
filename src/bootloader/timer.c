/*
 * timer.c - Time in microseconds
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "timer.h"
#include "board.h"
#include "io.h"

/* The ARM local prescaler and the generic timer are not touched (they are passed to the kernel as the firmware left
 * them; kernel32.c sets them back only on the Pi 2 and 3, when it starts a 32-bit kernel). On the Pi 1 to 4, the
 * system timer is used */
unsigned timer_micros (void)
{
#if RASPPI <= 4
	return read32 (SYSTIMER_CLO);
#else
	return (unsigned) timer_micros_long ();
#endif
}

unsigned long long timer_micros_long (void)
{
#if RASPPI <= 4
	/* If the lower 32 bits wrapped around between the two reads, read again */
	u32 nHigh, nLow;
	do
	{
		nHigh = read32 (SYSTIMER_CHI);
		nLow = read32 (SYSTIMER_CLO);
	}
	while (nHigh != read32 (SYSTIMER_CHI));

	return (unsigned long long) nHigh << 32 | nLow;
#else
	unsigned long ulCount, ulFrequency;
	__asm__ volatile ("isb" ::: "memory");
	__asm__ volatile ("mrs %0, CNTPCT_EL0" : "=r" (ulCount));
	__asm__ volatile ("mrs %0, CNTFRQ_EL0" : "=r" (ulFrequency));

	/* Split into seconds and the rest (multiplying by 1000000 directly would overflow 64 bits about 95 hours after
	 * power-on at 54 MHz) */
	return ulCount / ulFrequency * 1000000 + ulCount % ulFrequency * 1000000 / ulFrequency;
#endif
}

void timer_delay_micros (unsigned nMicros)
{
	unsigned nStart = timer_micros ();
	while (timer_micros () - nStart < nMicros)
	{
		/* wait */
	}
}
