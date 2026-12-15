/*
 * boot32.S - The entry point of the test application (AArch32, ARM mode)
 *
 * Saves r0 to r2 as received from the bootloader, sets up the stack, clears .bss to 0 and
 * calls main (). It does not change the mode and the cache settings it was started with (main.c prints them).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
	.section .text.boot, "ax"
	.arm

	.globl	_start
_start:
	ldr		r9, =boot_regs	/* in .data, so it is kept when .bss is cleared */
	stmia	r9, {r0-r2}

	adr		sp, _start		/* the stack grows down from _start */

	ldr		r9, =__bss_start
	ldr		r10, =__bss_end
	mov		r0, #0
1:	cmp		r9, r10
	strlo	r0, [r9], #4
	blo		1b

	bl		main

2:	b		2b				/* main () does not return; this is only to be safe */

	.data
	.balign	4
	.globl	boot_regs
boot_regs:					/* r0 to r2 */
	.long	0, 0, 0
