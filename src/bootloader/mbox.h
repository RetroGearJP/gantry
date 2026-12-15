/*
 * mbox.h - The mailbox of the VideoCore (property interface)
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef MBOX_H
#define MBOX_H

#include "io.h"

/* Format of the property buffer */
#define MBOX_REQUEST			0x00000000	/* 2nd word of the buffer: request */
#define MBOX_RESPONSE_OK		0x80000000	/* 2nd word of the buffer: processed correctly */
#define MBOX_TAG_RESPONSE		0x80000000	/* added to the 3rd word of a tag (the length of its value): it has an
											 * answer */
#define MBOX_TAG_END			0x00000000	/* after the last tag */

#define CLOCK_ID_UART			2
#define CLOCK_ID_ARM			3

#define TAG_GET_FIRMWARE_REVISION	0x00000001	/* when the firmware was built (UNIX time) */
#define TAG_GET_BOARD_REVISION		0x00010002
#define TAG_GET_ARM_MEMORY			0x00010005	/* address and size of the ARM memory */
#define TAG_GET_VC_MEMORY			0x00010006	/* address and size of the GPU memory */
#define TAG_GET_TEMPERATURE			0x00030006	/* request: 0; answer: 0, SoC temperature (1/1000 degree) */
#define TAG_GET_THROTTLED			0x00030046	/* request: 0; answer: flags for low voltage and clock throttling */
#define TAG_GET_DISPLAY_SIZE		0x00040003	/* width and height of the display */

#define MBOX_COMMAND_LINE_SIZE	2048		/* maximum length of the command line to ask for (the same as Circle) */

/* Send a property buffer (16-byte aligned, below 1 GB) and wait for the answer.
 * Returns 0 if the firmware processed it correctly. */
int mbox_property (volatile u32 *pBuffer);

/*
 * Send a request without waiting for the answer. It is for places that cannot wait for the answer (which can take more
 * than 1 ms), such as while waiting for input. Only one request can be open at a time. Until its answer has been
 * received, other functions can be called, but pBuffer (in the same form as for mbox_property (); it must be static)
 * cannot be used. Returns -1 if it could not be sent (the previous request has no answer yet, or the mailbox is full)
 */
int mbox_begin (volatile u32 *pBuffer);

/* Returns 1 if the answer to the request of mbox_begin () has been received (or if there was no request), 0 if not
 * yet. Does not wait */
int mbox_poll (void);

/* Wait until the answer to the request of mbox_begin () has been received */
void mbox_finish (void);

/* Get the value (up to 2 words) of a tag that needs no request value. Returns 0 on success. */
int mbox_get_tag (u32 nTag, u32 *pValues, unsigned nWords);

/* Query a single tag. Sends the first nRequestWords words of pValues as the request value, and returns the first
 * nAnswerWords words of the answer in pValues (up to 2 words each). Returns 0 on success. */
int mbox_query_tag (u32 nTag, u32 *pValues, unsigned nRequestWords, unsigned nAnswerWords);

/* Copy the kernel command line (cmdline.txt, passed by the firmware) to pBuffer, ended by '\0'. Returns 0 on
 * success. */
int mbox_get_command_line (char *pBuffer, unsigned nSize);

/* Returns the frequency of a clock (Hz), or 0 if it is unknown */
unsigned mbox_get_clock_rate (unsigned nClockID);

/* Returns the highest frequency that a clock can be set to (Hz), or 0 if it is unknown. Call it after
 * mbox_get_clock_rate () */
unsigned mbox_get_max_clock_rate (unsigned nClockID);

#endif
