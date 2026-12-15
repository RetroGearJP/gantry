/*
 * data.S - The test data
 *
 * TEST_WORDS 32-bit words of a linear congruential sequence (x = x * 1664525 + 1013904223, from TEST_SEED).
 * check_data () in main.c makes the same sequence and compares it, which checks the whole transfer and all writes.
 * The assembler calculates the values, so no script is needed to make them.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
	.section .rodata.testdata, "a"
	.balign	4

	.globl	test_data
test_data:
	.set	value, TEST_SEED
	.rept	TEST_WORDS
	.set	value, (value * 1664525 + 1013904223) & 0xFFFFFFFF
	.long	value
	.endr
