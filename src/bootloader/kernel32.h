/*
 * kernel32.h - Starts a 32-bit kernel from a 64-bit image (only in the images with KERNEL32 in board.h)
 *
 * If the start address is below KERNEL_BASE, the kernel is taken as 32-bit, and the bootloader drops from EL2 to
 * AArch32 at EL1 (SVC mode) and jumps to it. The other cores are made to wait until an address is written to their
 * mailbox 3, the same as in a 32-bit start by the firmware (armstub7).
 *
 * boot64.S also reads this file (only C is outside __ASSEMBLER__).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef KERNEL32_H
#define KERNEL32_H

#include "board.h"

#if KERNEL32

#define KERNEL32_CORES		4

/* State of the other cores (Kernel32CoreState; written by secondary32 in boot64.S) */
#define KERNEL32_ARRIVED	1	/* has come to secondary32 and is waiting for Kernel32Go */
#define KERNEL32_LEAVING	2	/* drops to KERNEL32_PARK */

/* Values for dropping to AArch32 at EL1 */
#define KERNEL32_SPSR		0x1D3		/* SVC mode, A32, with A, I and F masked */
#define KERNEL32_SCTLR		0x00C50838	/* the same value as the non-secure SCTLR in a 32-bit start by the firmware
										 * (read on a Pi 3 B): the MMU and the caches are off, WFI and WFE are not
										 * trapped (nTWI, nTWE), the CP15 barriers can be used (CP15BEN), and the
										 * rest is RES1 */
#define KERNEL32_MACHINE	0xC42		/* r1: the Linux machine number (BCM2708, the same as the firmware) */

/* The ARM local prescaler of the Pi 2 and 3 (makes the generic timer count at 1 MHz). In a 32-bit start, the
 * firmware (armstub7) does not touch the prescaler, and it is passed on with this value. 32-bit Circle
 * (lib/timer.cpp) stops if it is different. armstub8 changes it to 0x80000000 (the crystal frequency as it is). On
 * the Pi 4, armstub7 also writes 0x80000000, so it is not changed there */
#if RASPPI <= 3
#define KERNEL32_PRESCALER	0x06AAAAABU	/* 2^31 / 19.2 */
#endif

/*
 * The FIQ of 32-bit Circle on the Pi 4. Circle asks the secure monitor (EL3) with "smc" to send an interrupt as FIQ. In
 * a 32-bit start by the firmware, EL3 is AArch32, and its vector leads to the code of Circle. Here EL3 stays AArch64,
 * so the bootloader provides the code that does it (MonitorSmc in boot64.S). This works only with armstub8-rpi4.bin of
 * Circle, which has KERNEL32_STUB_MAGIC. Without it, there is no way to EL3.
 *
 * The stub sets VBAR_EL3 to 0x70000, which can be inside the kernel. So before a 32-bit kernel starts, VBAR_EL3 is
 * moved to KERNEL32_MONITOR, below where a kernel can be written. 64-bit Circle uses the vectors at 0x70000 itself, so
 * they are not moved for a 64-bit kernel
 */
#if RASPPI == 4
#define KERNEL32_FIQ			1
#define KERNEL32_STUB_MAGIC_AT	0xD4
#define KERNEL32_STUB_MAGIC		0x53514946	/* "FIQS" */
#define KERNEL32_STUB_SMC		0x70400		/* smc from EL2 (AArch64) comes here with the vectors of the stub */
/* The new vectors (a multiple of 2 KB). Only KERNEL32_MONITOR_SMC is used as a vector, and the first 64 bytes for each
 * core keep its registers. EL2 is AArch64, so smc comes to 0x400 also from a 32-bit kernel at EL1 (0x600 is only for an
 * AArch32 EL2) */
#define KERNEL32_MONITOR		0x4000
#define KERNEL32_MONITOR_SMC	(KERNEL32_MONITOR + 0x400)
#else
#define KERNEL32_FIQ			0
#endif

#ifndef __ASSEMBLER__

#include "io.h"

/* Is ulEntry the start address of a 32-bit kernel? */
static inline int kernel32_entry (uptr ulEntry)
{
	return ulEntry < KERNEL_BASE;
}

/* The current exception level (a 32-bit kernel can be started only at 2) */
unsigned kernel32_current_el (void);

/* Move the other cores to where they wait for a 32-bit kernel, drop to AArch32 at EL1, and jump to ulEntry.
 * r0 = 0, r1 = KERNEL32_MACHINE, r2 = the address of the DTB received from the firmware */
void kernel32_start (uptr ulEntry) __attribute__ ((noreturn));

#endif

#endif

#endif
