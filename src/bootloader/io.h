/*
 * io.h - Integer types, register access, barriers, and waiting in a loop
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef IO_H
#define IO_H

typedef unsigned char	u8;
typedef unsigned int	u32;
typedef unsigned long	uptr;	/* 32 or 64 bits, the same as an address */

static inline u32 read32 (uptr ulAddress)
{
	return *(volatile u32 *) ulAddress;
}

static inline void write32 (uptr ulAddress, u32 nValue)
{
	*(volatile u32 *) ulAddress = nValue;
}

#if AARCH == 64
/* Write with an instruction (GCC takes a fixed address below 4 KB as an offset from NULL and warns about it;
 * kernel32.c writes to 0xD8) */
static inline void write64 (uptr ulAddress, uptr ulValue)
{
	__asm__ volatile ("str %1, [%0]" : : "r" (ulAddress), "r" (ulValue) : "memory");
}
#endif

static inline void write8 (uptr ulAddress, u8 uchValue)
{
	*(volatile u8 *) ulAddress = uchValue;
}

/* Wait until the memory and register accesses before it have finished (DSB). Without it, the order of accesses to
 * memory and to peripherals is not defined */
static inline void data_barrier (void)
{
#if AARCH == 64
	__asm__ volatile ("dsb sy" ::: "memory");
#elif RASPPI >= 2
	/* The 32-bit C code is built with settings that do not use ARMv7 instructions, so this is written as the value
	 * of the instruction (for why the CP15 operation is not used, see boot32.S) */
	__asm__ volatile (".inst 0xF57FF04F" ::: "memory");			/* dsb sy */
#else
	__asm__ volatile ("mcr p15, 0, %0, c7, c10, 4" : : "r" (0) : "memory");
#endif
}

/* Wait by a number of CPU loops. The time depends on the speed of the CPU (the waits have the same numbers as in the
 * original bootloader: setting the GPIO pulls, and before the mailbox of the RPi 1) */
static inline void spin (unsigned nCount)
{
	while (nCount--)
	{
		__asm__ volatile ("nop");
	}
}

#endif
