/*
 * boot32.S - The AArch32 entry (ARM mode; runs on ARMv6 and later)
 *
 * For how it works, see boot64.S.
 *
 * For barriers, the images for ARMv7 and later (RASPPI 2 and above) use the dsb and isb instructions, because the CP15
 * barriers (such as mcr p15, 0, r0, c7, c10, 4) are undefined instructions in AArch32 of ARMv8 when CP15BEN in SCTLR or
 * HSCTLR is 0. The ARMv6 image (RASPPI 1) has no dsb and isb instructions, so it uses the CP15 barriers. mcr p15, 0,
 * r0, c7, c5, 0, which invalidates the instruction cache, does not depend on CP15BEN.
 *
 * The instruction cache is used (I in SCTLR, or I in HSCTLR in HYP mode; the MMU and the data cache stay off). The
 * value received is kept in BootSctlr and restored before control passes to the kernel (jump_to_kernel). The firmware
 * starts the 32-bit images on the Pi 2, 3 and 4 in HYP mode with I set to 0.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "board.h"

	/* link.ld compares the link address and the size with the values in board.h */
	.globl	__loader_base
	.set	__loader_base, LOADER_BASE
	.globl	__loader_max_size
	.set	__loader_max_size, LOADER_MAX_SIZE

#if RASPPI >= 2
	.arch	armv7-a
#endif

#define MODE_HYP	0x1A			/* mode in CPSR */
#define SCTLR_I		(1 << 12)		/* instruction cache bit in SCTLR and HSCTLR */

/* Invalidate the instruction cache so that newly written instructions are read (changes r0; harmless if the cache is
 * not used) */
	.macro	sync_icache
	mov		r0, #0
#if RASPPI >= 2
	dsb		sy
	mcr		p15, 0, r0, c7, c5, 0	/* invalidate the instruction cache */
	dsb		sy
	isb		sy
#else
	mcr		p15, 0, r0, c7, c10, 4	/* DSB (CP15 operation; ARMv6) */
	mcr		p15, 0, r0, c7, c5, 0	/* invalidate the instruction cache */
	mcr		p15, 0, r0, c7, c5, 6	/* flush the branch target cache (the same as synchronize.h of Circle) */
	mcr		p15, 0, r0, c7, c5, 4	/* ISB (CP15 operation; ARMv6) */
#endif
	.endm

/* Read SCTLR of the current mode (HSCTLR in HYP) into \reg, or write it from \reg (changes r0; after a write,
 * synchronize with sync_icache). The HSCTLR instructions are not made conditional (such as mrceq): outside HYP mode,
 * they can be undefined instructions even when the condition is false (it stopped in SVC mode on a Pi 3 B) */
	.macro	read_sctlr reg
#if RASPPI >= 2
	mrs		r0, cpsr
	and		r0, r0, #0x1F
	cmp		r0, #MODE_HYP
	bne		8f
	mrc		p15, 4, \reg, c1, c0, 0	/* HSCTLR */
	b		9f
8:	mrc		p15, 0, \reg, c1, c0, 0	/* SCTLR */
9:
#else
	mrc		p15, 0, \reg, c1, c0, 0	/* SCTLR (ARMv6 has no HYP) */
#endif
	.endm

	.macro	write_sctlr reg
#if RASPPI >= 2
	mrs		r0, cpsr
	and		r0, r0, #0x1F
	cmp		r0, #MODE_HYP
	bne		8f
	mcr		p15, 4, \reg, c1, c0, 0	/* HSCTLR */
	b		9f
8:	mcr		p15, 0, \reg, c1, c0, 0	/* SCTLR */
9:
#else
	mcr		p15, 0, \reg, c1, c0, 0	/* SCTLR */
#endif
	.endm

	.section .text.boot, "ax"
	.arm

	.globl	_start
_start:
	mov		r4, r0					/* keep the registers from the firmware */
	mov		r5, r1
	mov		r6, r2
	mov		r7, r3

	ldr		sp, =STACK_TOP			/* the stack grows down from STACK_TOP */

	/* Copy the image to LOADER_BASE (not if it is already there) */
	adr		r0, _start				/* where it is now */
	ldr		r1, =_start				/* where it is linked (LOADER_BASE) */
	ldr		r2, =__image_end
	cmp		r0, r1
	beq		2f
1:	ldr		r3, [r0], #4
	str		r3, [r1], #4
	cmp		r1, r2
	blo		1b

	/* Clear .bss to 0 */
2:	ldr		r0, =__bss_start
	ldr		r1, =__bss_end
	mov		r3, #0
3:	cmp		r0, r1
	strlo	r3, [r0], #4
	blo		3b

	ldr		r0, =BootRegs			/* main.c; passed to the kernel */
	stmia	r0, {r4-r7}

	sync_icache						/* so that the copied instructions are read */

	/* Use the instruction cache. The value received is kept in BootSctlr */
	read_sctlr r1
	ldr		r2, =BootSctlr
	str		r1, [r2]
	orr		r1, r1, #SCTLR_I
	write_sctlr r1
	sync_icache

	ldr		r0, =loader_main		/* jump to where it is linked (the copy) */
	bx		r0

/*
 * void jump_to_kernel (uptr ulEntry)
 * Restore SCTLR (HSCTLR) to the value received, invalidate the instruction cache, restore r0 to r3 received from the
 * firmware, and jump to the kernel.
 */
	.text
	.globl	jump_to_kernel
jump_to_kernel:
	mov		r8, r0
	ldr		r1, =BootSctlr
	ldr		r1, [r1]
	write_sctlr r1
	sync_icache

	ldr		r4, =BootRegs
	ldmia	r4, {r0-r3}
	bx		r8

	.bss
	.balign	4
BootSctlr:							/* the SCTLR received (HSCTLR in HYP; kept by _start) */
	.long	0
