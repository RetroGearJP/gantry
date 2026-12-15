/*
 * link.ld - The test application runs where a kernel runs (TEST_BASE, given by the Makefile: 0x80000 for 64-bit,
 * 0x8000 for 32-bit)
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
ENTRY(_start)

SECTIONS
{
	. = TEST_BASE;

	.text : {
		KEEP (*(.text.boot))
		*(.text*)
	}

	.rodata : {
		*(.rodata*)
	}

	.data : {
		*(.data*)
	}

	.bss (NOLOAD) : {
		. = ALIGN (8);
		__bss_start = .;
		*(.bss*)
		*(COMMON)
		. = ALIGN (8);
		__bss_end = .;
	}

	/DISCARD/ : {
		*(.comment)
		*(.note*)
		*(.eh_frame*)
	}
}

ASSERT (_start == TEST_BASE, "_start must be at TEST_BASE")
