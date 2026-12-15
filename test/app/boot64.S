/*
 * boot64.S - The entry point of the test application (AArch64)
 *
 * Saves x0 as received from the bootloader, sets up the stack, clears .bss to 0 and
 * calls main (). The other cores stay stopped, as the firmware left them.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
	.section .text.boot, "ax"

	.globl	_start
_start:
	adr		x9, boot_regs	/* in .data, so it is kept when .bss is cleared */
	str		x0, [x9]

	adr		x9, _start		/* the stack grows down from _start */
	mov		sp, x9

	adr		x9, __bss_start
	adr		x10, __bss_end
1:	cmp		x9, x10
	b.hs	2f
	str		xzr, [x9], #8
	b		1b

2:	bl		main

3:	wfe						/* main () does not return; this is only to be safe */
	b		3b

	.data
	.balign	8
	.globl	boot_regs
boot_regs:					/* only x0 is used (the 32-bit build in main.c uses r0 to r2) */
	.quad	0, 0, 0
