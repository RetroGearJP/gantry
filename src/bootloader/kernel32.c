/*
 * kernel32.c - Starts a 32-bit kernel from a 64-bit image (only in the images with KERNEL32 in board.h)
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "kernel32.h"

#if KERNEL32

#include "timer.h"
#include "screen.h"

#define CORE_TIMEOUT_US	100000	/* maximum wait for the other cores to move */

/* Shared with secondary32 in boot64.S (the MMU is off, so every core reads and writes the memory directly) */
volatile u32 Kernel32CoreState[KERNEL32_CORES];	/* KERNEL32_ARRIVED, KERNEL32_LEAVING */
volatile u32 Kernel32Go;						/* if nonzero, secondary32 drops to KERNEL32_PARK */

/* boot64.S */
void secondary32 (void);
void enter_aarch32 (uptr ulEntry, uptr ulDTB) __attribute__ ((noreturn));

extern uptr BootRegs[4];						/* main.c */

/* The A32 instructions to copy to KERNEL32_PARK. The same as armstub7 of the firmware, they wait until an address is
 * written to mailbox 3, clear it, and then jump (the kernel waits until it is cleared). While waiting, they sleep
 * with wfe (the kernel sends sev after writing; because they sleep after reading, a sev after the read is not missed
 * either). The address from KERNEL32_PARK is written on the right */
static const u32 Park[] =
{
	0xEE100FB0,			/* 00     mrc  p15, 0, r0, c0, c0, 5	MPIDR */
	0xE2000003,			/* 04     and  r0, r0, #3				core number */
	0xE59F1020,			/* 08     ldr  r1, 30 */
	0xE0811200,			/* 0C     add  r1, r1, r0, lsl #4		mailbox 3 of this core */
	0xE5912000,			/* 10 1:  ldr  r2, [r1] */
	0xE3520000,			/* 14     cmp  r2, #0 */
	0x1A000001,			/* 18     bne  2f */
	0xE320F002,			/* 1C     wfe */
	0xEAFFFFFA,			/* 20     b    1b */
	0xE5812000,			/* 24 2:  str  r2, [r1]					clear the bits that were written */
	0xF57FF04F,			/* 28     dsb  sy */
	0xE12FFF12,			/* 2C     bx   r2 */
	(u32) LOCAL_MAILBOX3_CLR0 /* 30 */
};

#if KERNEL32_FIQ
volatile u32 Kernel32Monitor;					/* if nonzero, secondary32 calls monitor_move */

/* boot64.S */
extern const u32 MonitorMove[], MonitorMoveEnd[];
extern const u32 MonitorSmc[], MonitorSmcEnd[];
void monitor_move (void);

#define MONITOR_MOVE_MAX	4					/* at least the number of instructions of MonitorMove */
static u32 StubSmcSaved[MONITOR_MOVE_MAX];		/* what was at KERNEL32_STUB_SMC (it can be part of the kernel) */

static void copy_code (uptr ulTo, const u32 *pFrom, const u32 *pEnd)
{
	for (; pFrom < pEnd; pFrom++, ulTo += 4)
	{
		write32 (ulTo, *pFrom);
	}
}

/* Provide the code for the FIQ (KERNEL32_FIQ in kernel32.h) and move the EL3 vectors of this core. The other cores move
 * theirs in secondary32. After that, monitor_finish must be called */
static void monitor_start (void)
{
	volatile uptr ulMagicAt = KERNEL32_STUB_MAGIC_AT;	/* (GCC warns about a fixed address below 4 KB) */
	if (read32 (ulMagicAt) != KERNEL32_STUB_MAGIC)
	{
		return;
	}

	copy_code (KERNEL32_MONITOR_SMC, MonitorSmc, MonitorSmcEnd);

	for (unsigned i = 0; i < MONITOR_MOVE_MAX; i++)
	{
		StubSmcSaved[i] = read32 (KERNEL32_STUB_SMC + 4 * i);
	}
	copy_code (KERNEL32_STUB_SMC, MonitorMove, MonitorMoveEnd);

	monitor_move ();
	Kernel32Monitor = 1;
}

/* Put back what was at KERNEL32_STUB_SMC */
static void monitor_finish (void)
{
	if (Kernel32Monitor)
	{
		copy_code (KERNEL32_STUB_SMC, StubSmcSaved, StubSmcSaved + MONITOR_MOVE_MAX);
	}
}
#endif

unsigned kernel32_current_el (void)
{
	uptr ulCurrentEL;
	__asm__ volatile ("mrs %0, CurrentEL" : "=r" (ulCurrentEL));

	return (ulCurrentEL >> 2) & 3;
}

/* Wait until all the cores in nCores (bits of the core numbers) are in nState, or until CORE_TIMEOUT_US has passed.
 * Returns the bits of the cores that did not reach nState */
static u32 wait_cores (u32 nState, u32 nCores)
{
	u32 nMissing = 0;
	unsigned nStart = timer_micros ();
	for (unsigned nCore = 1; nCore < KERNEL32_CORES; nCore++)
	{
		if (!(nCores & (1U << nCore)))
		{
			continue;
		}

		while (   Kernel32CoreState[nCore] != nState
		       && timer_micros () - nStart < CORE_TIMEOUT_US)
		{
			/* wait */
		}

		if (Kernel32CoreState[nCore] != nState)
		{
			nMissing |= 1U << nCore;
		}
	}

	return nMissing;
}

void kernel32_start (uptr ulEntry)
{
	/* Clear mailbox 3 of the other cores (the kernel checks that it is clear before writing to it) */
	for (unsigned nCore = 1; nCore < KERNEL32_CORES; nCore++)
	{
		write32 (LOCAL_MAILBOX3_CLR0 + 0x10 * nCore, 0xFFFFFFFF);
	}

#if KERNEL32_FIQ
	monitor_start ();
#endif

	/* Move the other cores, which wait in armstub8, to secondary32 */
	for (unsigned nCore = 1; nCore < KERNEL32_CORES; nCore++)
	{
		write64 (SPIN_TABLE + 8 * nCore, (uptr) secondary32);
	}
	__asm__ volatile ("dsb sy\n\tsev" ::: "memory");

	u32 nOthers = ((1U << KERNEL32_CORES) - 1) & ~1U;
	u32 nNotMoved = wait_cores (KERNEL32_ARRIVED, nOthers);

#if KERNEL32_FIQ
	monitor_finish ();
#endif

	/* Copy the waiting code over the code of armstub8 (to the kernel, a core that did not move looks like one that
	 * does not start) */
	for (unsigned i = 0; i < sizeof Park / sizeof Park[0]; i++)
	{
		write32 (KERNEL32_PARK + 4 * i, Park[i]);
	}
	data_barrier ();

	/* Wait until they have dropped, and then jump (the kernel may use the memory of the bootloader, where
	 * secondary32 is) */
	Kernel32Go = 1;
	data_barrier ();
	u32 nNotParked = wait_cores (KERNEL32_LEAVING, nOthers & ~nNotMoved);

	/* Write it to the log on the screen, so that a test on the real hardware can tell (the other cores are already
	 * in the waiting code) */
	screen_kernel32_cores (nNotMoved, nNotParked);

#ifdef KERNEL32_PRESCALER
	/* Set the generic timer back to 1 MHz, the same as in a 32-bit start by the firmware (the time in this
	 * bootloader comes from the system timer) */
	write32 (LOCAL_PRESCALER, KERNEL32_PRESCALER);
#endif

	enter_aarch32 (ulEntry, BootRegs[0]);
}

#endif
