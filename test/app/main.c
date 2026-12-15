/*
 * main.c - The test application of Gantry (Raspberry Pi 3 and 4, 64-bit and 32-bit; -DRASPPI=3|4)
 *
 * When the bootloader has started it, it writes these lines to UART0 on GPIO14/15 at BAUD (the default start speed,
 * 115200). The lines end with CR LF:
 *
 *   gantry-test: started at 0x80000, EL2, SCTLR 0x..., x0 0x... (DTB ok / no DTB), [0xF8] 0x...
 *                                            SCTLR is SCTLR_EL2 or SCTLR_EL1, the one of the current EL (shows
 *                                            whether the bootloader passed on the value it received from the
 *                                            firmware). x0 is what the bootloader passed. [0xF8] is where the stub
 *                                            of the firmware puts the address of the DTB (if both are 0, no DTB was
 *                                            loaded)
 *   gantry-test: started at 0x8000, HYP, HSCTLR 0x..., SCTLR 0x..., r0 0x..., r1 0x..., r2 0x... (DTB ok / no DTB),
 *                [0xF8] 0x...                The 32-bit build (AARCH=32). The mode is taken from the CPSR. HSCTLR is
 *                                            printed only in HYP mode (SCTLR is the one of the current security
 *                                            state). r0 to r2 are what the bootloader passed
 *   gantry-test: data ok (81920 bytes)       The sequence of data is right (test/run-test.sh needs this to pass)
 *   gantry-test: data bad at 0x..., ...      The sequence of data is wrong
 *   gantry-test: tick 1, tick 2, ...         Every second (test/run-test.sh needs tick 1 to pass)
 *
 * It waits 200 ms before the first line (until gantry has switched the port to --bootbaud).
 * The UART still has the speed that the bootloader switched to, so it is set to BAUD again.
 * The UART clock is taken to be 48 MHz, the default of the firmware on the Pi 3 and 4 (if it is different, the
 * characters are garbled and the test fails, so it is noticed).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */

typedef unsigned int		u32;
typedef unsigned long long	u64;
typedef unsigned long		uptr;	/* the size of an address and of a register */

#if RASPPI == 3
#define PERIPH_BASE		0x3F000000UL
#elif RASPPI == 4
#define PERIPH_BASE		0xFE000000UL
#else
#error RASPPI must be 3 or 4
#endif

#define SYSTIMER_CLO	(PERIPH_BASE + 0x3004)		/* counts at 1 MHz */

#define UART0_BASE		(PERIPH_BASE + 0x201000)
#define UART_DR			(UART0_BASE + 0x00)
#define UART_FR			(UART0_BASE + 0x18)
	#define FR_BUSY			(1 << 3)
	#define FR_TXFF			(1 << 5)
#define UART_IBRD		(UART0_BASE + 0x24)
#define UART_FBRD		(UART0_BASE + 0x28)
#define UART_LCRH		(UART0_BASE + 0x2C)
	#define LCRH_FEN		(1 << 4)
	#define LCRH_WLEN8		(3 << 5)
#define UART_CR			(UART0_BASE + 0x30)
	#define CR_UARTEN		(1 << 0)
	#define CR_TXE			(1 << 8)
	#define CR_RXE			(1 << 9)
#define UART_ICR		(UART0_BASE + 0x44)

#define UART_CLOCK		48000000U
/* The speed of the output. The Makefile passes BOOTBAUD_DEFAULT of config.mk (it must match BOOT_BAUD of the bootloader
 * and --bootbaud of gantry; if not, the output of --monitor is garbled) */
#ifndef BAUD
#error BAUD must be given (the Makefile takes it from config.mk)
#endif

#define START_DELAY_US	200000U		/* how long to wait before the first line */

#define DTB_MAGIC		0xD00DFEEDU	/* the first 4 bytes of a DTB (big endian) */
#define STUB_DTB_POINTER	0xF8	/* the 32-bit word where the stub of the firmware puts the address of the DTB */

extern char _start[];
extern const u32 test_data[];		/* data.S */
extern uptr boot_regs[3];			/* boot64.S and boot32.S (x0, or r0 to r2) */

void main (void) __attribute__ ((noreturn));

static inline u32 read32 (uptr ulAddress)
{
	/* Hide the value, so that GCC does not take a low address such as 0xF8 as near NULL and give a warning */
	__asm__ ("" : "+r" (ulAddress));

	return *(volatile u32 *) ulAddress;
}

static inline void write32 (uptr ulAddress, u32 nValue)
{
	*(volatile u32 *) ulAddress = nValue;
}

static void uart_init (void)
{
	while (read32 (UART_FR) & FR_BUSY)
	{
		/* Wait until the last answer of the bootloader has been sent */
	}

	/* Divisor (times 64) = 4 * clock / speed, rounded to the nearest. At 48 MHz, it is 26 + 3/64 */
	u32 nDivisor = (UART_CLOCK * 4U + BAUD / 2) / BAUD;

	write32 (UART_CR, 0);
	write32 (UART_ICR, 0x7FF);
	write32 (UART_IBRD, nDivisor / 64);
	write32 (UART_FBRD, nDivisor % 64);
	write32 (UART_LCRH, LCRH_FEN | LCRH_WLEN8);
	write32 (UART_CR, CR_UARTEN | CR_TXE | CR_RXE);
}

static void put_char (char c)
{
	while (read32 (UART_FR) & FR_TXFF)
	{
		/* Wait until the FIFO has room */
	}

	write32 (UART_DR, (u32) (unsigned char) c);
}

static void put_string (const char *p)
{
	while (*p)
	{
		put_char (*p++);
	}
}

static void put_hex (u64 ullValue)
{
	put_string ("0x");

	int nShift = 60;
	while (nShift > 0 && !(ullValue >> nShift))
	{
		nShift -= 4;				/* leave out the leading zeros */
	}

	for (; nShift >= 0; nShift -= 4)
	{
		put_char ("0123456789ABCDEF"[(ullValue >> nShift) & 0xF]);
	}
}

static void put_decimal (u32 nValue)
{
	char Digits[10];
	int n = 0;
	do
	{
		Digits[n++] = (char) ('0' + nValue % 10);
		nValue /= 10;
	}
	while (nValue);

	while (n > 0)
	{
		put_char (Digits[--n]);
	}
}

#if AARCH == 64

static unsigned current_el (void)
{
	uptr ulValue;
	__asm__ volatile ("mrs %0, CurrentEL" : "=r" (ulValue));

	return (unsigned) (ulValue >> 2) & 3;
}

/* SCTLR of the current EL (SCTLR_EL2 in EL2, otherwise SCTLR_EL1) */
static uptr current_sctlr (unsigned nEL)
{
	uptr ulValue;
	if (nEL == 2)
	{
		__asm__ volatile ("mrs %0, sctlr_el2" : "=r" (ulValue));
	}
	else
	{
		__asm__ volatile ("mrs %0, sctlr_el1" : "=r" (ulValue));
	}

	return ulValue;
}

/* The state at the start, for the first line (the caller adds the value of x0) */
static void put_boot_state (void)
{
	unsigned nEL = current_el ();
	put_string (", EL");
	put_decimal (nEL);
	put_string (", SCTLR ");
	put_hex (current_sctlr (nEL));
	put_string (", x0 ");
}

#else

#define MODE_HYP		0x1A

static u32 current_mode (void)
{
	u32 nValue;
	__asm__ volatile ("mrs %0, cpsr" : "=r" (nValue));

	return nValue & 0x1F;
}

static const char *mode_name (u32 nMode)
{
	switch (nMode)
	{
	case 0x10:			return "USR";
	case 0x11:			return "FIQ";
	case 0x12:			return "IRQ";
	case 0x13:			return "SVC";
	case 0x16:			return "MON";
	case 0x17:			return "ABT";
	case MODE_HYP:		return "HYP";
	case 0x1B:			return "UND";
	case 0x1F:			return "SYS";
	default:			return "mode ?";
	}
}

static u32 read_sctlr (void)
{
	u32 nValue;
	__asm__ volatile ("mrc p15, 0, %0, c1, c0, 0" : "=r" (nValue));

	return nValue;
}

/* Can be read only in HYP mode */
static u32 read_hsctlr (void)
{
	u32 nValue;
	__asm__ volatile ("mrc p15, 4, %0, c1, c0, 0" : "=r" (nValue));

	return nValue;
}

/* The state at the start, for the first line (the caller adds the value of r2) */
static void put_boot_state (void)
{
	u32 nMode = current_mode ();
	put_string (", ");
	put_string (mode_name (nMode));
	if (nMode == MODE_HYP)
	{
		put_string (", HSCTLR ");
		put_hex (read_hsctlr ());
	}
	put_string (", SCTLR ");
	put_hex (read_sctlr ());
	put_string (", r0 ");
	put_hex (boot_regs[0]);
	put_string (", r1 ");
	put_hex (boot_regs[1]);
	put_string (", r2 ");
}

#endif

/* Is there a DTB at the address in x0? It is read only if it is in RAM (below the peripherals) and 4-byte aligned */
static int has_dtb (uptr ulAddress)
{
	if (   ulAddress == 0
	    || ulAddress >= PERIPH_BASE
	    || (ulAddress & 3))
	{
		return 0;
	}

	u32 nFirst = read32 (ulAddress);

	return __builtin_bswap32 (nFirst) == DTB_MAGIC;
}

/* Make the same sequence as data.S and compare it. Returns 0 if it matches */
static int check_data (void)
{
	u32 nValue = TEST_SEED;
	for (u32 i = 0; i < TEST_WORDS; i++)
	{
		nValue = nValue * 1664525U + 1013904223U;
		if (test_data[i] != nValue)
		{
			put_string ("gantry-test: data bad at ");
			put_hex ((uptr) &test_data[i]);
			put_string (", ");
			put_hex (test_data[i]);
			put_string (" instead of ");
			put_hex (nValue);
			put_string ("\r\n");

			return -1;
		}
	}

	return 0;
}

/* ulDTB is the address of the DTB that the bootloader passed */
static void put_first_line (uptr ulDTB)
{
	put_string ("gantry-test: started at ");
	put_hex ((uptr) _start);
	put_boot_state ();
	put_hex (ulDTB);
	put_string (has_dtb (ulDTB) ? " (DTB ok)" : " (no DTB)");
	put_string (", [0xF8] ");
	put_hex (read32 (STUB_DTB_POINTER));
	put_string ("\r\n");
}

void main (void)
{
	uptr ulDTB = boot_regs[AARCH == 64 ? 0 : 2];

	uart_init ();

	/* gantry sets the port to --bootbaud after it has received the answer to the start, and discards what arrived
	 * until then */
	u32 nWaitStart = read32 (SYSTIMER_CLO);
	while (read32 (SYSTIMER_CLO) - nWaitStart < START_DELAY_US)
	{
		/* Wait */
	}

	put_first_line (ulDTB);

	if (check_data () == 0)
	{
		put_string ("gantry-test: data ok (");
		put_decimal (TEST_WORDS * 4);
		put_string (" bytes)\r\n");
	}

	u32 nStart = read32 (SYSTIMER_CLO);
	for (u32 nTick = 1; ; nTick++)
	{
		while (read32 (SYSTIMER_CLO) - nStart < nTick * 1000000U)
		{
			/* Wait */
		}

		put_string ("gantry-test: tick ");
		put_decimal (nTick);
		put_string ("\r\n");
	}
}
