/*
 * link.ld - The bootloader runs at LOADER_BASE (board.h), wherever it is loaded
 *
 * 0x800000 must be the same as LOADER_BASE in board.h (the ASSERT below compares it with the value from board.h that
 * boot*.S provides).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
ENTRY(_start)

SECTIONS
{
	. = 0x800000;	/* LOADER_BASE */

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

	. = ALIGN (8);
	__image_end = .;

	.bss (NOLOAD) : {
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

ASSERT (_start == __loader_base, "_start must be at LOADER_BASE")
ASSERT (__bss_end - _start <= __loader_max_size, "the loader is larger than LOADER_MAX_SIZE")
