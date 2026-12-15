/*
 * sd.c - The SD card (SDHCI). See sd.h
 *
 * The names and the layout of the registers follow the EMMC chapter of BCM2835 ARM Peripherals (the same form as SDHCI
 * 3.0).
 * Differences between models (the address of the circuit is EMMC_BASE in board.h):
 *   RASPPI 1-3   The Arasan EMMC. GPIO48 to 53 of the SD card are set to ALT3 while it is used, and set back when it
 *                is closed (on the Pi 3, Zero W and Zero 2, the firmware connects the SD card to SDHOST, and the EMMC
 *                to GPIO34 to 39 for Wi-Fi). Its clock is EMMC (1) of the mailbox
 *   RASPPI 4     EMMC2 (dedicated pins). Its clock is EMMC2 (12). A reset turns off the power of the SD bus, so it is
 *                turned on at 3.3V, and the 1.8V supply is turned off through the mailbox when the card is opened
 *   RASPPI 5     The SDHCI of the BCM2712 (dedicated pins). Its clock is EMMC (1; 200 MHz if there is no answer).
 *                The bus power is the same as on the Pi 4. The data timeout is TMCLK x 2^25
 * Tested on real hardware: the Pi 3 B and the Pi 4 B. The values and the procedures for the other models come from the
 * implementation in addon/SDCard of Circle (only read, not copied) and from the device trees of Linux.
 * The EMMC can lose one of two writes that are closer together than 2 cycles of the SD clock (from a comment in
 * sdhci-iproc of Linux), so there is always a wait after a write (emmc_write ()).
 *
 * Order of the data buffer: the data buffer of the EMMC seems to use two banks in turn, and a reset (SRST) of the EMMC
 * sets back the bank of only one side (toward the card), not of the side that the ARM reads and writes. So if the EMMC
 * is reset when the number of data transfers since the reset of the chip is odd (each block and each SCR counts as
 * one), every read after that returns the data of the transfer before it (seen on a Pi 3 B: CMD17 after the SCR
 * returned the SCR; U-Boot, Linux and Circle have no handling for this). sd_close () makes the number of transfers even
 * before the reset (by reading block 0 once more), so the application gets an EMMC that is in step. sd_open () reads
 * the SCR twice after the initialization and compares them (check_buffer ()); if they are out of step, it adds one
 * transfer and resets again.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "sd.h"
#include "board.h"
#include "io.h"
#include "mbox.h"
#include "timer.h"

#define EMMC_BLKSIZECNT			(EMMC_BASE + 0x04)
#define EMMC_ARG1				(EMMC_BASE + 0x08)
#define EMMC_CMDTM				(EMMC_BASE + 0x0C)
	#define CMD_INDEX(n)			((u32) (n) << 24)
	#define CMD_RSPNS_NONE			(0 << 16)
	#define CMD_RSPNS_136			(1 << 16)
	#define CMD_RSPNS_48			(2 << 16)
	#define CMD_RSPNS_48_BUSY		(3 << 16)
	#define CMD_RSPNS_MASK			(3 << 16)
	#define CMD_CRCCHK_EN			(1 << 19)
	#define CMD_IXCHK_EN			(1 << 20)
	#define CMD_ISDATA				(1 << 21)
	#define TM_BLKCNT_EN			(1 << 1)
	#define TM_AUTO_CMD12			(1 << 2)
	#define TM_DAT_DIR_READ			(1 << 4)
	#define TM_MULTI_BLOCK			(1 << 5)
#define EMMC_RESP0				(EMMC_BASE + 0x10)
#define EMMC_DATA				(EMMC_BASE + 0x20)
#define EMMC_STATUS				(EMMC_BASE + 0x24)
	#define STATUS_CMD_INHIBIT		(1 << 0)
	#define STATUS_DAT_INHIBIT		(1 << 1)
	#define STATUS_WRITE_AVAILABLE	(1 << 10)	/* one block can be written to the buffer */
	#define STATUS_READ_AVAILABLE	(1 << 11)	/* one block can be read from the buffer */
	#define STATUS_CARD_INSERTED	(1 << 16)
#define EMMC_CONTROL0			(EMMC_BASE + 0x28)
	#define C0_BUS_POWER			(1 << 8)	/* power of the SD bus (RASPPI 4 and 5) */
	#define C0_BUS_VOLTAGE_3V3		(7 << 9)
#define EMMC_CONTROL1			(EMMC_BASE + 0x2C)
	#define C1_CLK_INTLEN			(1 << 0)
	#define C1_CLK_STABLE			(1 << 1)
	#define C1_CLK_EN				(1 << 2)
	#define C1_CLK_SETTINGS			0xFFE0		/* divider (10 bits) and how the clock is selected */
	#define C1_DATA_TOUNIT(n)		((u32) (n) << 16)
	#define C1_DATA_TOUNIT_MASK		(0xF << 16)
	#define C1_SRST_HC				(1 << 24)
	#define C1_SRST_CMD				(1 << 25)
	#define C1_SRST_DATA			(1 << 26)
	#define C1_SRST_ALL				(7 << 24)
#define EMMC_INTERRUPT			(EMMC_BASE + 0x30)
	#define INT_CMD_DONE			(1 << 0)
	#define INT_DATA_DONE			(1 << 1)
	#define INT_WRITE_RDY			(1 << 4)
	#define INT_READ_RDY			(1 << 5)
	#define INT_CARD				(1 << 8)
	#define INT_ERR					(1 << 15)
	#define INT_CTO_ERR				(1 << 16)	/* no response to the command */
	#define INT_DTO_ERR				(1 << 20)	/* data timeout */
	#define INT_ERRORS				0xFFFF0000
#define EMMC_IRPT_MASK			(EMMC_BASE + 0x34)
#define EMMC_IRPT_EN			(EMMC_BASE + 0x38)
#define EMMC_CONTROL2			(EMMC_BASE + 0x3C)
#define EMMC_SLOTISR_VER		(EMMC_BASE + 0xFC)
	#define SDVERSION(v)			(((v) >> 16) & 0xFF)
	#define SDVERSION_3_00			2

#if RASPPI == 4
#define CLOCK_ID_EMMC			12			/* EMMC2 */
#else
#define CLOCK_ID_EMMC			1
#endif
#if RASPPI == 5
#define DEFAULT_BASE_CLOCK_HZ	200000000	/* clock of the EMMC if the mailbox does not answer */
#endif
#if RASPPI >= 4
#define POWER_SETTLE_US			2000		/* wait after turning on the bus power */
#endif
#if RASPPI == 4
#define TAG_SET_GPIO_STATE		0x00038041	/* request: GPIO number, value */
#define EXP_GPIO_SD_1V8			(128 + 4)	/* no. 4 of the GPIO expander: 1.8V for the SD signals (0 for 3.3V) */
#define SD_1V8_OFF_US			5000
#endif
#define IDENT_CLOCK_HZ			400000		/* while the card is initialized */
#define DATA_CLOCK_HZ			25000000	/* normal speed (Default Speed) */
#define SLOW_CLOCK_HZ			400000		/* at this speed or below, wait longer after a write */
#define SLOW_WRITE_DELAY_US		10			/* 4 cycles at 400 kHz */
#define FAST_WRITE_DELAY_US		2			/* at 25 MHz, this is at least 1 microsecond (25 cycles) */
#if RASPPI == 5
#define DATA_TIMEOUT_UNIT		12			/* data timeout: TMCLK x 2^25 */
#else
#define DATA_TIMEOUT_UNIT		11			/* data timeout: TMCLK x 2^24 */
#endif

#define RESET_TIMEOUT_US		1000000
#define CLOCK_TIMEOUT_US		1000000
#define CLOCK_SETTLE_US			2000		/* wait after changing the clock */
#define CARD_TIMEOUT_US			500000		/* until it is known that a card is inserted */
#define CMD_TIMEOUT_US			100000
#define DATA_TIMEOUT_US			1000000
#define READY_TIMEOUT_US		1000000		/* for ACMD41, and for CMD13 after a write */
#define READY_POLL_US			10000		/* interval of ACMD41 */

/* Command numbers, and the form of the response to write to CMDTM */
#define GO_IDLE_STATE			0
#define ALL_SEND_CID			2
#define SEND_RELATIVE_ADDR		3
#define SELECT_CARD				7
#define SEND_IF_COND			8
#define SEND_STATUS				13
#define SET_BLOCKLEN			16
#define READ_SINGLE_BLOCK		17
#define STOP_TRANSMISSION		12
#define WRITE_BLOCK				24
#define WRITE_MULTIPLE_BLOCK	25
#define APP_CMD					55
#define SD_SEND_OP_COND			41			/* application command (after APP_CMD) */
#define SEND_SCR				51			/* application command; reads the SCR of 8 bytes */

#define SCR_SIZE				8
#define MAX_BLOCK_COUNT			0xFFFF		/* number of blocks in BLKSIZECNT (16 bits) */
#define BUFFER_CHECK_TRIES		2			/* how many times the order of the buffer is checked (including the one
											 * correction) */

#define RESP_R1					(CMD_RSPNS_48 | CMD_CRCCHK_EN | CMD_IXCHK_EN)
#define RESP_R1B				(CMD_RSPNS_48_BUSY | CMD_CRCCHK_EN | CMD_IXCHK_EN)
#define RESP_R2					(CMD_RSPNS_136 | CMD_CRCCHK_EN)
#define RESP_R3					CMD_RSPNS_48	/* has neither a CRC nor a number */

#define IF_COND_CHECK			0x1AA		/* 2.7 to 3.6V, and the check pattern */
#define OCR_BUSY				(1U << 31)	/* 0 while the card is initializing */
#define OCR_CCS					(1 << 30)	/* SDHC or SDXC (addressed by block number) */
#define OCR_HCS					(1 << 30)	/* ACMD41: SDHC and SDXC are accepted */
#define OCR_VOLTAGES			0x00FF8000	/* 2.7 to 3.6V */
#define R1_READY_FOR_DATA		(1 << 8)
#define R1_STATE(r)				(((r) >> 9) & 0xF)
#define R1_STATE_TRAN			4

#if RASPPI <= 3
#define GPIO_FUNCTION_INPUT		0
#define GPIO_FUNCTION_ALT3		7
#endif

static int s_bOpen;
#if RASPPI <= 3
static u32 s_SavedFunctions[3];		/* original values of GPFSEL3 to 5 */
#endif
static unsigned s_nBaseClock;		/* clock of the EMMC (Hz) */
static unsigned s_nClock;			/* current SD clock (Hz; 0 if not set) */
static u32 s_nRCA;					/* address of the card (CMD3), shifted left by 16 bits */
static int s_bBlockAddressing;		/* SDHC or SDXC (otherwise SDSC, which is addressed by byte) */
static unsigned s_nLastError;
static unsigned s_nTransfers;		/* number of data transfers since the reset of the EMMC ("Order of the data
									 * buffer" above) */

/*
 * Write to a register of the EMMC, and wait longer than 2 cycles of the SD clock so that the next write is not lost. It
 * waits at 25 MHz too: when BLKSIZECNT, ARG1 and CMDTM were written one after another without a wait, ARG1 was
 * sometimes lost, and the block at the address of the previous command was read (Pi 3 B; FatFs returned "#ERR:fs 13")
 */
static void emmc_write (uptr ulAddress, u32 nValue)
{
	write32 (ulAddress, nValue);

	timer_delay_micros (s_nClock <= SLOW_CLOCK_HZ ? SLOW_WRITE_DELAY_US : FAST_WRITE_DELAY_US);
}

/* Wait up to nTimeoutMicros until (read32 (ulAddress) & nMask) becomes nValue. Returns 0 if it does */
static int wait_register (uptr ulAddress, u32 nMask, u32 nValue, unsigned nTimeoutMicros)
{
	unsigned nStart = timer_micros ();
	while ((read32 (ulAddress) & nMask) != nValue)
	{
		if (timer_micros () - nStart >= nTimeoutMicros)
		{
			return -1;
		}
	}

	return 0;
}

/* Wait for any bit of nMask in the interrupt status, or for an error (INT_ERR). Returns 0 on a timeout */
static u32 wait_interrupt (u32 nMask, unsigned nTimeoutMicros)
{
	unsigned nStart = timer_micros ();
	for (;;)
	{
		u32 nInterrupt = read32 (EMMC_INTERRUPT);
		if (nInterrupt & (nMask | INT_ERR))
		{
			return nInterrupt;
		}

		if (timer_micros () - nStart >= nTimeoutMicros)
		{
			return 0;
		}
	}
}

static unsigned set_error (unsigned nKind, unsigned nCommand)
{
	s_nLastError = SD_ERROR_CODE (nKind, nCommand);

	return s_nLastError;
}

#if RASPPI <= 3

/* Set the function of the GPIO nPin to nFunction (in the range of GPFSEL3 to 5) */
static void set_pin_function (unsigned nPin, u32 nFunction)
{
	uptr ulRegister = GPFSEL3 + (nPin / 10 - 3) * 4;
	unsigned nShift = nPin % 10 * 3;

	u32 nValue = read32 (ulRegister);
	nValue &= ~(7 << nShift);
	nValue |= nFunction << nShift;
	write32 (ulRegister, nValue);
}

/* Set GPIO48 to 53 of the SD card to the EMMC (ALT3), and GPIO34 to 39 of Wi-Fi to input (the original values are
 * kept) */
static void select_pins (void)
{
	for (unsigned i = 0; i < 3; i++)
	{
		s_SavedFunctions[i] = read32 (GPFSEL3 + i * 4);
	}

	for (unsigned i = 0; i < 6; i++)
	{
		set_pin_function (34 + i, GPIO_FUNCTION_INPUT);
		set_pin_function (48 + i, GPIO_FUNCTION_ALT3);
	}
}

static void restore_pins (void)
{
	for (unsigned i = 0; i < 3; i++)
	{
		write32 (GPFSEL3 + i * 4, s_SavedFunctions[i]);
	}
}

#else

/* On RASPPI 4 and 5, the SD card has dedicated pins, which are not switched */
static void select_pins (void)
{
}

static void restore_pins (void)
{
}

#endif

#if RASPPI >= 4

/* Turn on the power of the SD bus at 3.3V (a reset of the EMMC turns it off) */
static void power_on_bus (void)
{
	emmc_write (EMMC_CONTROL0, read32 (EMMC_CONTROL0) | C0_BUS_POWER | C0_BUS_VOLTAGE_3V3);
	timer_delay_micros (POWER_SETTLE_US);
}

#endif

#if RASPPI == 4

/* Set the SD signals to 3.3V (SD_1V8 of the GPIO expander to 0). Goes on even if the firmware does not answer (they
 * should be at 3.3V after power-on) */
static void select_3v3_signals (void)
{
	u32 Values[2] = {EXP_GPIO_SD_1V8, 0};
	(void) mbox_query_tag (TAG_SET_GPIO_STATE, Values, 2, 2);
	timer_delay_micros (SD_1V8_OFF_US);
}

#endif

/* Reset the whole EMMC (the clock also stops), or the CMD or DAT lines (nReset is C1_SRST_*). Returns 0 when it has
 * finished */
static int reset_host (u32 nReset)
{
	u32 nControl1 = read32 (EMMC_CONTROL1) | nReset;
	if (nReset == C1_SRST_HC)
	{
		nControl1 &= ~(C1_CLK_EN | C1_CLK_INTLEN);
		s_nClock = 0;
	}
	emmc_write (EMMC_CONTROL1, nControl1);

	return wait_register (EMMC_CONTROL1, C1_SRST_ALL, 0, RESET_TIMEOUT_US);
}

/* The divider that brings the SD clock closest to nHz without exceeding it (in the form of C1_CLK_SETTINGS in
 * CONTROL1) */
static u32 clock_divider (unsigned nHz)
{
	/* SD clock = base clock / (2 x N). N has 10 bits (0 means the base clock as it is) */
	unsigned nDivisor = (s_nBaseClock + 2 * nHz - 1) / (2 * nHz);
	if (nDivisor > 0x3FF)
	{
		nDivisor = 0x3FF;
	}

	return (nDivisor & 0xFF) << 8 | (nDivisor >> 8) << 6;
}

/* Stop the SD clock, change it to nHz, and turn it on again. Returns 0 on success */
static int set_clock (unsigned nHz)
{
	if (wait_register (EMMC_STATUS, STATUS_CMD_INHIBIT | STATUS_DAT_INHIBIT, 0, CMD_TIMEOUT_US) != 0)
	{
		return -1;
	}

	u32 nControl1 = read32 (EMMC_CONTROL1) & ~C1_CLK_EN;
	emmc_write (EMMC_CONTROL1, nControl1);
	timer_delay_micros (CLOCK_SETTLE_US);

	nControl1 = (nControl1 & ~C1_CLK_SETTINGS) | clock_divider (nHz);
	emmc_write (EMMC_CONTROL1, nControl1);
	timer_delay_micros (CLOCK_SETTLE_US);

	emmc_write (EMMC_CONTROL1, nControl1 | C1_CLK_EN);
	timer_delay_micros (CLOCK_SETTLE_US);

	s_nClock = nHz;

	return 0;
}

/* Start the clock of the EMMC at 400 kHz. Returns 0 on success */
static int start_clock (void)
{
	u32 nControl1 = read32 (EMMC_CONTROL1);
	nControl1 &= ~(C1_CLK_SETTINGS | C1_DATA_TOUNIT_MASK);
	nControl1 |= C1_CLK_INTLEN | clock_divider (IDENT_CLOCK_HZ) | C1_DATA_TOUNIT (DATA_TIMEOUT_UNIT);
	emmc_write (EMMC_CONTROL1, nControl1);

	if (wait_register (EMMC_CONTROL1, C1_CLK_STABLE, C1_CLK_STABLE, CLOCK_TIMEOUT_US) != 0)
	{
		return -1;
	}

	timer_delay_micros (CLOCK_SETTLE_US);
	emmc_write (EMMC_CONTROL1, nControl1 | C1_CLK_EN);
	timer_delay_micros (CLOCK_SETTLE_US);

	s_nClock = IDENT_CLOCK_HZ;

	return 0;
}

/*
 * Send a command and wait for the response. nFlags has the form of the response and the data flag of CMDTM. A command
 * with data becomes a transfer of nBlocks blocks of nBlockSize bytes (the caller reads or writes the data itself). The
 * 32 bits of the response are stored in *pnResponse (discarded if NULL). Returns 0 on success, or the error number (the
 * line concerned has been reset)
 */
static int command_data (unsigned nIndex, u32 nFlags, u32 nArgument, u32 *pnResponse,
                         unsigned nBlockSize, unsigned nBlocks)
{
	u32 nInhibit = STATUS_CMD_INHIBIT;
	if ((nFlags & CMD_ISDATA) || (nFlags & CMD_RSPNS_MASK) == CMD_RSPNS_48_BUSY)
	{
		nInhibit |= STATUS_DAT_INHIBIT;
	}

	if (wait_register (EMMC_STATUS, nInhibit, 0, CMD_TIMEOUT_US) != 0)
	{
		reset_host (C1_SRST_CMD | C1_SRST_DATA);
		return set_error (SD_ERROR_CMD_TIMEOUT, nIndex);
	}

	emmc_write (EMMC_INTERRUPT, 0xFFFFFFFF);
	if (nFlags & CMD_ISDATA)
	{
		emmc_write (EMMC_BLKSIZECNT, (u32) nBlocks << 16 | nBlockSize);
		s_nTransfers += nBlocks;			/* assumes that the bank of the buffer changes with each block */
	}
	emmc_write (EMMC_ARG1, nArgument);
	emmc_write (EMMC_CMDTM, CMD_INDEX (nIndex) | nFlags);

	u32 nInterrupt = wait_interrupt (INT_CMD_DONE, CMD_TIMEOUT_US);
	emmc_write (EMMC_INTERRUPT, INT_ERRORS | INT_CMD_DONE);

	if (nInterrupt == 0 || (nInterrupt & INT_CTO_ERR))
	{
		reset_host (C1_SRST_CMD);
		return set_error (SD_ERROR_CMD_TIMEOUT, nIndex);
	}

	if (nInterrupt & INT_ERRORS)
	{
		reset_host (C1_SRST_CMD);
		return set_error (SD_ERROR_CMD, nIndex);
	}

	if (pnResponse)
	{
		*pnResponse = read32 (EMMC_RESP0);
	}

	/* Wait until busy after the response (R1b) has ended */
	if ((nFlags & CMD_RSPNS_MASK) == CMD_RSPNS_48_BUSY)
	{
		nInterrupt = wait_interrupt (INT_DATA_DONE, DATA_TIMEOUT_US);
		emmc_write (EMMC_INTERRUPT, INT_ERRORS | INT_DATA_DONE);

		if (nInterrupt == 0 || (nInterrupt & INT_ERRORS))
		{
			reset_host (C1_SRST_CMD | C1_SRST_DATA);
			return set_error (SD_ERROR_DATA, nIndex);
		}
	}

	return 0;
}

/* command_data () for a command without data */
static int command (unsigned nIndex, u32 nFlags, u32 nArgument, u32 *pnResponse)
{
	return command_data (nIndex, nFlags, nArgument, pnResponse, 0, 0);
}

/* Wait for the end of a data transfer (INT_DATA_DONE). Returns 0 on success, or the error number */
static int wait_data_done (unsigned nIndex)
{
	u32 nInterrupt = wait_interrupt (INT_DATA_DONE, DATA_TIMEOUT_US);
	emmc_write (EMMC_INTERRUPT, INT_ERRORS | INT_DATA_DONE);

	/* When both the end of the transfer and the timeout are set, the end is right (as defined by SDHCI) */
	u32 nErrors = nInterrupt & INT_ERRORS;
	if ((nInterrupt & INT_DATA_DONE) && nErrors == INT_DTO_ERR)
	{
		nErrors = 0;
	}

	if (nInterrupt == 0 || nErrors)
	{
		reset_host (C1_SRST_CMD | C1_SRST_DATA);
		return set_error (SD_ERROR_DATA, nIndex);
	}

	return 0;
}

/* Wait until data can be read or written (nReady is INT_READ_RDY or INT_WRITE_RDY). Returns 0 on success */
static int wait_data_ready (u32 nReady, unsigned nIndex)
{
	u32 nInterrupt = wait_interrupt (nReady, DATA_TIMEOUT_US);
	emmc_write (EMMC_INTERRUPT, INT_ERRORS | nReady);

	/*
	 * Check not only the interrupt status but also in STATUS that the buffer can be read (or written), the same as
	 * sdhci_transfer_data () of U-Boot. When only READ_RDY was checked before reading, it sometimes read the block that
	 * had been read before (which stays even after a reset of the EMMC), and from then on always the block before the
	 * right one (Pi 3 B; FatFs returned "#ERR:fs 13")
	 */
	u32 nAvailable = nReady == INT_READ_RDY ? STATUS_READ_AVAILABLE : STATUS_WRITE_AVAILABLE;
	if (   nInterrupt == 0
	    || (nInterrupt & INT_ERRORS)
	    || wait_register (EMMC_STATUS, nAvailable, nAvailable, DATA_TIMEOUT_US) != 0)
	{
		reset_host (C1_SRST_CMD | C1_SRST_DATA);
		return set_error (SD_ERROR_DATA, nIndex);
	}

	return 0;
}

/* Send a command that reads one block of nBlockSize bytes, and wait until the data can be read. Returns 0 on success */
static int start_read (unsigned nIndex, u32 nArgument, unsigned nBlockSize)
{
	int nError = command_data (nIndex, RESP_R1 | CMD_ISDATA | TM_DAT_DIR_READ, nArgument, 0, nBlockSize, 1);

	return nError != 0 ? nError : wait_data_ready (INT_READ_RDY, nIndex);
}

/* Store in *pbVersion2 whether the card is SD 2.0 or later (whether it answers CMD8). Returns 0 on success */
static int check_version (int *pbVersion2)
{
	*pbVersion2 = 0;

	u32 nResponse;
	int nError = command (SEND_IF_COND, RESP_R1, IF_COND_CHECK, &nResponse);
	if (nError == SD_ERROR_CODE (SD_ERROR_CMD_TIMEOUT, SEND_IF_COND))
	{
		return 0;
	}

	if (nError != 0)
	{
		return nError;
	}

	if ((nResponse & 0xFFF) != IF_COND_CHECK)
	{
		return set_error (SD_ERROR_CMD, SEND_IF_COND);
	}

	*pbVersion2 = 1;

	return 0;
}

/* Repeat ACMD41 until the card has finished its internal initialization, and decide how blocks are addressed.
 * Returns 0 on success */
static int wait_card_initialized (int bVersion2)
{
	u32 nArgument = OCR_VOLTAGES | (bVersion2 ? OCR_HCS : 0);
	unsigned nStart = timer_micros ();
	for (;;)
	{
		u32 nResponse;
		int nError = command (APP_CMD, RESP_R1, s_nRCA, 0);
		if (nError == 0)
		{
			nError = command (SD_SEND_OP_COND, RESP_R3, nArgument, &nResponse);
		}
		if (nError != 0)
		{
			return nError;
		}

		if (nResponse & OCR_BUSY)
		{
			s_bBlockAddressing = (nResponse & OCR_CCS) != 0;
			return 0;
		}

		if (timer_micros () - nStart >= READY_TIMEOUT_US)
		{
			return set_error (SD_ERROR_NOT_READY, SD_SEND_OP_COND);
		}

		timer_delay_micros (READY_POLL_US);
	}
}

/* Identify and initialize the card, and receive its address (RCA). Returns 0 on success */
static int identify_card (void)
{
	s_nRCA = 0;

	int bVersion2;
	u32 nResponse;
	int nError = command (GO_IDLE_STATE, CMD_RSPNS_NONE, 0, 0);
	if (nError == 0)
	{
		nError = check_version (&bVersion2);
	}
	if (nError == 0)
	{
		nError = wait_card_initialized (bVersion2);
	}
	if (nError == 0)
	{
		nError = command (ALL_SEND_CID, RESP_R2, 0, 0);
	}
	if (nError == 0)
	{
		nError = command (SEND_RELATIVE_ADDR, RESP_R1, 0, &nResponse);
	}
	if (nError == 0)
	{
		s_nRCA = nResponse & 0xFFFF0000;
	}

	return nError;
}

/* Raise the clock, and put the card into the state where data can be transferred (transfer state). Returns 0 on
 * success */
static int select_card (void)
{
	if (set_clock (DATA_CLOCK_HZ) != 0)
	{
		return set_error (SD_ERROR_CLOCK, 0);
	}

	int nError = command (SELECT_CARD, RESP_R1B, s_nRCA, 0);
	if (nError == 0 && !s_bBlockAddressing)
	{
		nError = command (SET_BLOCKLEN, RESP_R1, SD_BLOCK_SIZE, 0);
	}

	return nError;
}

/* Read the SCR (8 bytes). Returns 0 on success, or the error number */
static int read_scr (u32 Scr[2])
{
	int nError = command (APP_CMD, RESP_R1, s_nRCA, 0);
	if (nError == 0)
	{
		nError = start_read (SEND_SCR, 0, SCR_SIZE);
	}
	if (nError != 0)
	{
		return nError;
	}

	Scr[0] = read32 (EMMC_DATA);
	Scr[1] = read32 (EMMC_DATA);

	return wait_data_done (SEND_SCR);
}

/* Is the data buffer in step ("Order of the data buffer" above)? Reads the SCR twice and returns 0 if both are the
 * same, 1 if they differ, or the error number (if it is out of step, the first one is the data of the previous
 * transfer) */
static int check_buffer (void)
{
	u32 First[2], Second[2];
	int nError = read_scr (First);
	if (nError == 0)
	{
		nError = read_scr (Second);
	}
	if (nError != 0)
	{
		return nError;
	}

	return First[0] != Second[0] || First[1] != Second[1];
}

/* Reset the EMMC, turn on the clock, and initialize the card. Returns 0 on success, or the error number */
static int start_card (void)
{
	if (reset_host (C1_SRST_HC) != 0)
	{
		return set_error (SD_ERROR_RESET, 0);
	}

#if RASPPI >= 4
	power_on_bus ();
#endif

	if (wait_register (EMMC_STATUS, STATUS_CARD_INSERTED, STATUS_CARD_INSERTED, CARD_TIMEOUT_US) != 0)
	{
		return set_error (SD_ERROR_NO_CARD, 0);
	}

	emmc_write (EMMC_CONTROL2, 0);

	if (start_clock () != 0)
	{
		return set_error (SD_ERROR_CLOCK, 0);
	}

	/* Interrupts are not used; only their status is read from INTERRUPT (without the card interrupt) */
	emmc_write (EMMC_IRPT_EN, 0);
	emmc_write (EMMC_INTERRUPT, 0xFFFFFFFF);
	emmc_write (EMMC_IRPT_MASK, 0xFFFFFFFF & ~INT_CARD);
	timer_delay_micros (CLOCK_SETTLE_US);

	s_nTransfers = 0;

	int nError = identify_card ();

	return nError != 0 ? nError : select_card ();
}

int sd_open (void)
{
	s_nLastError = 0;
	s_nClock = 0;

	select_pins ();
	s_bOpen = 1;

	if (SDVERSION (read32 (EMMC_SLOTISR_VER)) < SDVERSION_3_00)
	{
		return set_error (SD_ERROR_VERSION, 0);
	}

	s_nBaseClock = mbox_get_clock_rate (CLOCK_ID_EMMC);
#if RASPPI == 5
	if (s_nBaseClock == 0)
	{
		s_nBaseClock = DEFAULT_BASE_CLOCK_HZ;
	}
#endif
	if (s_nBaseClock == 0)
	{
		return set_error (SD_ERROR_CLOCK, 0);
	}

#if RASPPI == 4
	select_3v3_signals ();
#endif

	int nError = 0;
	for (unsigned nTry = 0; nTry < BUFFER_CHECK_TRIES; nTry++)
	{
		nError = start_card ();
		if (nError == 0)
		{
			nError = check_buffer ();
		}
		if (nError != 1)
		{
			break;							/* in step (0), or an error */
		}

		/* Out of step. Add one transfer to make the number even instead of odd, and reset again */
		u32 Scr[2];
		read_scr (Scr);
		nError = set_error (SD_ERROR_BUFFER, SEND_SCR);
	}

	s_nLastError = (unsigned) nError;		/* if it could be corrected, clear the error of the previous try */

	return nError;
}

void sd_close (void)
{
	if (!s_bOpen)
	{
		return;
	}

	/* Make the number of transfers even before the reset ("Order of the data buffer" above). If the card is not
	 * initialized (there is no RCA), there has been no transfer */
	if ((s_nTransfers & 1) && s_nRCA != 0)
	{
		u8 Block[SD_BLOCK_SIZE];
		sd_read_block (0, Block);
	}

	reset_host (C1_SRST_HC);		/* the clock also stops; the application initializes it from the beginning */
	restore_pins ();

	s_bOpen = 0;
}

int sd_is_open (void)
{
	return s_bOpen && s_nLastError == 0;
}

/* Turn a block number into the argument of a command (blocks for SDHC and SDXC, bytes for SDSC) */
static u32 block_argument (u32 nBlock)
{
	return s_bBlockAddressing ? nBlock : nBlock * SD_BLOCK_SIZE;
}

int sd_read_block (u32 nBlock, u8 *pBuffer)
{
	int nError = start_read (READ_SINGLE_BLOCK, block_argument (nBlock), SD_BLOCK_SIZE);
	if (nError != 0)
	{
		return nError;
	}

	for (unsigned i = 0; i < SD_BLOCK_SIZE; i += 4)
	{
		u32 nWord = read32 (EMMC_DATA);
		pBuffer[i] = (u8) nWord;
		pBuffer[i + 1] = (u8) (nWord >> 8);
		pBuffer[i + 2] = (u8) (nWord >> 16);
		pBuffer[i + 3] = (u8) (nWord >> 24);
	}

	return wait_data_done (READ_SINGLE_BLOCK);
}

/* After a write, wait until the card has finished writing and can accept the next command. Returns 0 on success */
static int wait_card_ready (void)
{
	unsigned nStart = timer_micros ();
	for (;;)
	{
		u32 nStatus;
		int nError = command (SEND_STATUS, RESP_R1, s_nRCA, &nStatus);
		if (nError != 0)
		{
			return nError;
		}

		if ((nStatus & R1_READY_FOR_DATA) && R1_STATE (nStatus) == R1_STATE_TRAN)
		{
			return 0;
		}

		if (timer_micros () - nStart >= READY_TIMEOUT_US)
		{
			return set_error (SD_ERROR_NOT_READY, SEND_STATUS);
		}
	}
}

/*
 * Write nBlocks blocks (1 to MAX_BLOCK_COUNT) with one command. For 2 or more blocks it uses CMD25, and the EMMC sends
 * the CMD12 at the end (with a series of CMD24, an old SDSC card erases and rewrites for every block and is slow: about
 * 40 ms per block with an SDSC card in a Pi 3 B)
 */
static int write_blocks (u32 nBlock, unsigned nBlocks, const u8 *pBuffer)
{
	unsigned nIndex = WRITE_BLOCK;
	u32 nFlags = RESP_R1 | CMD_ISDATA;
	if (nBlocks > 1)
	{
		nIndex = WRITE_MULTIPLE_BLOCK;
		nFlags |= TM_BLKCNT_EN | TM_AUTO_CMD12 | TM_MULTI_BLOCK;
	}

	int nError = command_data (nIndex, nFlags, block_argument (nBlock), 0, SD_BLOCK_SIZE, nBlocks);

	for (unsigned n = 0; nError == 0 && n < nBlocks; n++)
	{
		nError = wait_data_ready (INT_WRITE_RDY, nIndex);
		if (nError != 0)
		{
			break;
		}

		const u8 *p = pBuffer + n * SD_BLOCK_SIZE;
		for (unsigned i = 0; i < SD_BLOCK_SIZE; i += 4)
		{
			u32 nWord = (u32) p[i] | (u32) p[i + 1] << 8 | (u32) p[i + 2] << 16 | (u32) p[i + 3] << 24;
			write32 (EMMC_DATA, nWord);
		}
	}

	if (nError == 0)
	{
		nError = wait_data_done (nIndex);
	}

	if (nError != 0)
	{
		if (nBlocks > 1)
		{
			/* Make a card that stopped in the middle give up receiving (the first error is returned) */
			unsigned nLastError = s_nLastError;
			(void) command (STOP_TRANSMISSION, RESP_R1B, 0, 0);
			s_nLastError = nLastError;
		}

		return nError;
	}

	return wait_card_ready ();
}

int sd_write_blocks (u32 nBlock, unsigned nCount, const u8 *pBuffer)
{
	while (nCount > 0)
	{
		unsigned nBlocks = nCount < MAX_BLOCK_COUNT ? nCount : MAX_BLOCK_COUNT;
		int nError = write_blocks (nBlock, nBlocks, pBuffer);
		if (nError != 0)
		{
			return nError;
		}

		nBlock += nBlocks;
		nCount -= nBlocks;
		pBuffer += nBlocks * SD_BLOCK_SIZE;
	}

	return 0;
}

unsigned sd_last_error (void)
{
	return s_nLastError;
}
