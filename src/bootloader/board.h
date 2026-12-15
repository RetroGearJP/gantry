/*
 * board.h - The memory layout and the addresses of the peripherals for each model
 *
 * Built with -DRASPPI=1|2|3|4|5 and -DAARCH=32|64 (see the Makefile).
 * RASPPI=2 is also used for 32-bit on the Raspberry Pi 3, and RASPPI=3 is used for 64-bit on the Raspberry Pi 2 (v1.2),
 * 3 and Zero 2.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef BOARD_H
#define BOARD_H

#if !defined (RASPPI) || !defined (AARCH)
#error RASPPI and AARCH must be defined
#endif

#include "protocol.h"	/* KERNEL_BASE_32 and KERNEL_BASE_64 (only #define, so boot*.S can read it too) */

/* Memory layout (also used in boot*.S and ihex.c; link.ld has the same value written directly) */

#define LOADER_BASE		0x800000		/* the bootloader copies itself here and runs here */
#define LOADER_MAX_SIZE	0x20000			/* space kept free for the bootloader (128 KB) */
#define STACK_TOP		0x8000000		/* the stack grows down from here */
#define STACK_RESERVE	0x10000			/* space below STACK_TOP where a kernel must not be written */

#if AARCH == 32
#define KERNEL_BASE		KERNEL_BASE_32	/* where the firmware loads kernel*.img */
#else
#define KERNEL_BASE		KERNEL_BASE_64
#endif

/* The 64-bit images also start 32-bit kernels (kernel32.c). The Cortex-A76 of the RPi 5 cannot run AArch32 at EL1,
 * so the RPi 5 image starts only 64-bit kernels */
#if AARCH == 64 && RASPPI <= 4
#define KERNEL32			1
#define KERNEL32_BASE		KERNEL_BASE_32	/* where 32-bit kernels go (KERNEL_BASE of the 32-bit images) */
#define KERNEL32_PARK		0x80		/* the code in which the other cores wait for a 32-bit kernel (kernel32.c) */
#define SPIN_TABLE			0xD8		/* where core n jumps to in armstub8 of the firmware (+ 8 * n) */
#define WRITE_BASE			KERNEL32_BASE	/* the lowest address where a kernel can be written */
#else
#define KERNEL32			0
#define WRITE_BASE			KERNEL_BASE
#endif

/* Where the contents of an SD card file are placed. It is inside the area for kernels, and is RAM on every model (up
 * to 0x7000000; the size is SD_BUFFER_SIZE in ../common/protocol.h) */
#define SD_BUFFER_BASE	0x1000000

/* Peripherals */

#if RASPPI == 1
#define PERIPH_BASE		0x20000000UL
#define GPU_MEM_BASE	0x40000000U		/* added to an ARM address to get the bus address to pass to the mailbox */
#elif RASPPI <= 3
#define PERIPH_BASE		0x3F000000UL
#define LOCAL_BASE		0x40000000UL	/* ARM local peripherals */
#define GPU_MEM_BASE	0xC0000000U
#elif RASPPI == 4
#define PERIPH_BASE		0xFE000000UL
#define LOCAL_BASE		0xFF800000UL	/* ARM local peripherals */
#define GICD_BASE		0xFF841000		/* GIC-400 distributor (used only in boot64.S, so without UL) */
#define GICC_BASE		0xFF842000		/* GIC-400 CPU interface */
#define GPU_MEM_BASE	0xC0000000U
#elif RASPPI == 5
#define PERIPH_BASE		0x107C000000UL
#define GPU_MEM_BASE	0xC0000000U
#else
#error RASPPI not supported
#endif

#if RASPPI <= 4
#define SYSTIMER_CLO	(PERIPH_BASE + 0x3004)
#define SYSTIMER_CHI	(PERIPH_BASE + 0x3008)

#define GPFSEL1			(PERIPH_BASE + 0x200004)
#define GPPUD			(PERIPH_BASE + 0x200094)	/* RASPPI <= 3 */
#define GPPUDCLK0		(PERIPH_BASE + 0x200098)	/* RASPPI <= 3 */
#define GPPUPPDN0		(PERIPH_BASE + 0x2000E4)	/* RASPPI == 4 */

#define GPFSEL3			(PERIPH_BASE + 0x20000C)	/* GPIO30 to 39 */

#define UART0_BASE		(PERIPH_BASE + 0x201000)
#define MAILBOX_BASE	(PERIPH_BASE + 0xB880)
#else
#define UART0_BASE		(PERIPH_BASE + 0x1001000)	/* the debug UART connector */
#define MAILBOX_BASE	(PERIPH_BASE + 0x13880)
#endif

/* The SDHCI that is connected to the SD card slot (sd.c) */
#if RASPPI <= 3
#define EMMC_BASE		(PERIPH_BASE + 0x300000)	/* Arasan EMMC (ALT3 of GPIO48 to 53) */
#elif RASPPI == 4
#define EMMC_BASE		(PERIPH_BASE + 0x340000)	/* EMMC2 (dedicated pins; the Arasan EMMC is for Wi-Fi) */
#else
#define EMMC_BASE		0x1000FFF000UL				/* SDHCI of the BCM2712 (dedicated pins) */
#endif

#if KERNEL32
#define LOCAL_PRESCALER	(LOCAL_BASE + 0x008)
#define LOCAL_MAILBOX3_CLR0	(LOCAL_BASE + 0x0CC)	/* read and clear mailbox 3 of core n (+ 0x10 * n) */
#endif

#endif
