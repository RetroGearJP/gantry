/*
 * boot64.S - The AArch64 entry
 *
 * The firmware loads the image at KERNEL_BASE and starts it at _start there, but the image is linked for LOADER_BASE
 * (link.ld). This code does not depend on its position until it has copied the image to LOADER_BASE and jumped to the
 * copy. So the C code runs at the address where it is linked, and a kernel can be loaded at KERNEL_BASE.
 *
 * At EL2, the instruction cache is used (I in SCTLR_EL2). The MMU stays off, so data reads and writes are not cached,
 * and what is written reaches the memory at once. Before control passes to the kernel, SCTLR_EL2 is restored to the
 * value received from the firmware (leave_loader).
 *
 * The last part is the code that drops to AArch32 at EL1 and starts a 32-bit kernel (only in the images with KERNEL32
 * in board.h; see kernel32.c).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "board.h"
#include "kernel32.h"

	/* link.ld compares the link address and the size with the values in board.h */
	.globl	__loader_base
	.set	__loader_base, LOADER_BASE
	.globl	__loader_max_size
	.set	__loader_max_size, LOADER_MAX_SIZE

	.section .text.boot, "ax"

	.globl	_start
_start:
	mov		x19, x0				/* keep the registers from the firmware */
	mov		x20, x1
	mov		x21, x2
	mov		x22, x3

	ldr		x0, =STACK_TOP		/* the stack grows down from STACK_TOP */
	mov		sp, x0

	/* Copy the image to LOADER_BASE (not if it is already there) */
	adr		x0, _start			/* where it is now */
	ldr		x1, =_start			/* where it is linked (LOADER_BASE) */
	ldr		x2, =__image_end
	cmp		x0, x1
	b.eq	2f
1:	ldr		x3, [x0], #8
	str		x3, [x1], #8
	cmp		x1, x2
	b.lo	1b

	/* Clear .bss to 0 */
2:	ldr		x0, =__bss_start
	ldr		x1, =__bss_end
3:	cmp		x0, x1
	b.hs	4f
	str		xzr, [x0], #8
	b		3b

4:	ldr		x0, =BootRegs		/* main.c; passed to the kernel */
	stp		x19, x20, [x0]
	stp		x21, x22, [x0, #16]

	/* Invalidate the instruction cache so that the copied instructions are read (harmless if it is not used) */
	dsb		sy
	ic		iallu
	dsb		sy
	isb

	/* At EL2, use the instruction cache. The SCTLR_EL2 received is kept in BootSctlr (which stays 0 if not at EL2) */
	mrs		x0, CurrentEL
	cmp		x0, #(2 << 2)
	b.ne	5f
	mrs		x1, sctlr_el2
	ldr		x0, =BootSctlr
	str		x1, [x0]
	orr		x1, x1, #(1 << 12)	/* I */
	msr		sctlr_el2, x1
	isb

5:	ldr		x0, =loader_main	/* jump to where it is linked (the copy) */
	br		x0

	.text

/*
 * Before control passes to the kernel: at EL2, restore SCTLR_EL2 to the value received from the firmware (which turns
 * off the instruction cache), and invalidate the instruction cache so that the instructions of the kernel just written
 * are read (changes only x0)
 */
leave_loader:
	mrs		x0, CurrentEL
	cmp		x0, #(2 << 2)
	b.ne	1f
	ldr		x0, =BootSctlr
	ldr		x0, [x0]
	msr		sctlr_el2, x0
	isb

1:	dsb		sy
	ic		iallu
	dsb		sy
	isb
	ret

/*
 * void jump_to_kernel (uptr ulEntry)
 * Restore x0 to x3 received from the firmware, and jump to the kernel
 */
	.globl	jump_to_kernel
jump_to_kernel:
	mov		x4, x0
	bl		leave_loader
	ldr		x5, =BootRegs
	ldp		x0, x1, [x5]
	ldp		x2, x3, [x5, #16]
	br		x4

#if KERNEL32
/*
 * Set up EL2 for dropping to AArch32 at EL1 (changes only x0). At EL1, the MMU and the caches are off (SCTLR_EL1 has
 * the same value as the non-secure SCTLR in a 32-bit start by the firmware; KERNEL32_SCTLR in kernel32.h). ELR_EL2 must
 * be set before eret
 */
el2_for_aarch32:
	msr		hcr_el2, xzr		/* RW = 0: EL1 is AArch32; no virtualization and no traps */
	msr		hstr_el2, xzr
	mov		x0, #0x33FF			/* CPTR_EL2: do not trap FP and SIMD (only the RES1 bits) */
	msr		cptr_el2, x0
	mrs		x0, cnthctl_el2
	orr		x0, x0, #3			/* EL1PCTEN, EL1PCEN: EL1 can use the physical counter and timer */
	msr		cnthctl_el2, x0
	msr		cntvoff_el2, xzr
	mrs		x0, midr_el1		/* the MIDR and MPIDR that EL1 reads (undefined after a reset) */
	msr		vpidr_el2, x0
	mrs		x0, mpidr_el1
	msr		vmpidr_el2, x0
	ldr		x0, =KERNEL32_SCTLR
	msr		sctlr_el1, x0
	mov		x0, #KERNEL32_SPSR
	msr		spsr_el2, x0
	isb
	ret

/*
 * void enter_aarch32 (uptr ulEntry, uptr ulDTB)
 * Drop to AArch32 at EL1 and jump to ulEntry with r0 = 0, r1 = KERNEL32_MACHINE, r2 = ulDTB (kernel32.c)
 */
	.globl	enter_aarch32
enter_aarch32:
	mov		x19, x0
	mov		x20, x1
	bl		el2_for_aarch32
	msr		elr_el2, x19
	bl		leave_loader
	mov		x0, #0
	mov		x1, #KERNEL32_MACHINE
	mov		x2, x20
	mov		x3, #0
	eret

/*
 * The other cores come here from armstub8 (at EL2, with the MMU still off and without a stack). They set up EL2, move
 * their EL3 vectors if Kernel32Monitor is set, wait for Kernel32Go, and drop to KERNEL32_PARK (the A32 code copied
 * there by kernel32.c). A core that is not at EL2 stops
 */
	.globl	secondary32
secondary32:
	mrs		x0, CurrentEL
	cmp		x0, #(2 << 2)
	b.ne	9f
	bl		el2_for_aarch32

#if KERNEL32_FIQ
	ldr		x1, =Kernel32Monitor
	ldr		w1, [x1]
	cbz		w1, 2f
	bl		monitor_move
2:
#endif
	mrs		x1, mpidr_el1
	and		x1, x1, #(KERNEL32_CORES - 1)
	ldr		x2, =Kernel32CoreState
	add		x2, x2, x1, lsl #2
	mov		w3, #KERNEL32_ARRIVED
	str		w3, [x2]
	dsb		sy

	ldr		x4, =Kernel32Go
1:	ldr		w3, [x4]
	cbz		w3, 1b

	ldr		x0, =KERNEL32_PARK
	msr		elr_el2, x0
	dsb		sy
	ic		iallu				/* so that the code written by kernel32.c is read */
	dsb		sy
	isb

	mov		w3, #KERNEL32_LEAVING
	str		w3, [x2]
	dsb		sy
	eret

9:	wfe
	b		9b

#if KERNEL32_FIQ
/*
 * void monitor_move (void)
 * Move VBAR_EL3 of this core to KERNEL32_MONITOR. MonitorMove must be at KERNEL32_STUB_SMC (changes only x0)
 */
	.globl	monitor_move
monitor_move:
	dsb		sy
	ic		iallu				/* so that the code written by kernel32.c is read */
	dsb		sy
	isb
	mov		x0, #KERNEL32_MONITOR
	smc		#0
	ret

	.section .rodata
	.balign	4

/* Runs at EL3. kernel32.c copies it to KERNEL32_STUB_SMC for a short time */
	.globl	MonitorMove
MonitorMove:
	msr		vbar_el3, x0
	isb
	eret
	.globl	MonitorMoveEnd
MonitorMoveEnd:

/*
 * Runs at EL3 when a 32-bit kernel executes smc. kernel32.c copies it to KERNEL32_MONITOR_SMC. It does not depend on
 * its position. It is longer than the 128 bytes of a vector, but the vectors after it are for interrupts, which are
 * not taken to EL3.
 *
 * It does the same as SecureMonitorHandler () of Circle (lib/interruptgic.cpp): w0 = 0 makes the interrupt w1 an FIQ
 * and enables it, and w0 = 1 disables it and makes it an IRQ again. Anything else does nothing.
 *
 * x16 to x30 hold registers of the AArch32 modes, and the compiler of the kernel may keep values in the others, so
 * every register is kept. There is no stack (SP_EL3 of the stub can be inside the kernel)
 */
	.globl	MonitorSmc
MonitorSmc:
	msr		tpidr_el3, x2
	mrs		x2, mpidr_el1
	and		x2, x2, #(KERNEL32_CORES - 1)
	lsl		x2, x2, #6
	add		x2, x2, #KERNEL32_MONITOR	/* 64 bytes for each core */
	stp		x3, x4, [x2]
	stp		x5, x6, [x2, #16]
	stp		x7, x8, [x2, #32]

	ldr		w3, =GICD_BASE		/* (an x literal could be misaligned after the copy) */
	ldr		w4, =GICC_BASE
	ubfx	w5, w1, #5, #5		/* x5: GICD_BASE + 4 * (w1 / 32), for the registers with a bit for each interrupt */
	add		x5, x3, x5, lsl #2
	mov		w6, #1				/* w6: the bit of the interrupt (lsl uses only the low 5 bits of w1) */
	lsl		w6, w6, w1
	and		w7, w1, #0x3FF		/* x7: GICD_BASE + w1, for the priority (a byte for each interrupt) */
	add		x7, x3, x7

	cmp		w0, #1
	b.hi	2f
	b.eq	1f

	mov		w8, #0x3
	str		w8, [x3]			/* GICD_CTLR: enable groups 0 and 1 */
	mov		w8, #0xB
	str		w8, [x4]			/* GICC_CTLR: enable groups 0 and 1, and send group 0 as FIQ */
	ldr		w8, [x5, #0x80]		/* GICD_IGROUPR: group 0 */
	bic		w8, w8, w6
	str		w8, [x5, #0x80]
	mov		w8, #0x40
	strb	w8, [x7, #0x400]	/* GICD_IPRIORITYR: higher than the IRQs */
	str		w6, [x5, #0x100]	/* GICD_ISENABLER */
	b		2f

1:	str		w6, [x5, #0x180]	/* GICD_ICENABLER */
	mov		w8, #0xA0
	strb	w8, [x7, #0x400]	/* GICD_IPRIORITYR: the default of Circle */
	ldr		w8, [x5, #0x80]		/* GICD_IGROUPR: group 1 */
	orr		w8, w8, w6
	str		w8, [x5, #0x80]
	mov		w8, #0x2
	str		w8, [x4]			/* GICC_CTLR: enable only group 1 */
	str		w8, [x3]			/* GICD_CTLR: enable only group 1 */

2:	dsb		sy
	ldp		x3, x4, [x2]
	ldp		x5, x6, [x2, #16]
	ldp		x7, x8, [x2, #32]
	mrs		x2, tpidr_el3
	eret

	.ltorg
	.globl	MonitorSmcEnd
MonitorSmcEnd:
#endif
#endif

	.bss
	.balign	8
BootSctlr:						/* the SCTLR_EL2 received from the firmware (kept by _start at EL2) */
	.quad	0
