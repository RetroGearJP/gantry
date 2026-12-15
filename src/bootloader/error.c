/*
 * error.c - Turns an error of the protocol into text. See error.h
 *
 * The text for each error name is in ErrorTexts of ../common/errtext.h, so that it is the same as in the output of
 * gantry.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "error.h"
#include "board.h"
#include "ff.h"
#include "protocol.h"
#include "errtext.h"

/* The value of an "fs" error is FRESULT of FatFs (gantry does not read ff.h, so protocol.h has a copy of the value) */
_Static_assert (FS_ERROR_NO_FILESYSTEM == FR_NO_FILESYSTEM, "FS_ERROR_NO_FILESYSTEM must be FR_NO_FILESYSTEM");

static int same_text (const char *p1, const char *p2)
{
	while (*p1 != '\0' && *p1 == *p2)
	{
		p1++;
		p2++;
	}

	return *p1 == *p2;
}

/* The text for an error name. 0 if there is none */
static const char *find_text (const char *pName)
{
	for (unsigned i = 0; i < sizeof ErrorTexts / sizeof ErrorTexts[0]; i++)
	{
		if (same_text (pName, ErrorTexts[i].pName))
		{
			return ErrorTexts[i].pText;
		}
	}

	return 0;
}

/* Append the value of the error (decimal, hex, or CRC-32) */
static void add_value (TLine *pLine, const TLoaderError *pError)
{
	if (pError->nValueFormat == ERROR_VALUE_DEC)
	{
		line_dec (pLine, (unsigned) pError->ulValue);
	}
	else if (pError->nValueFormat == ERROR_VALUE_CRC)
	{
		line_crc (pLine, (u32) pError->ulValue);
	}
	else
	{
		line_hex (pLine, pError->ulValue);
	}
}

/*
 * The words to add after the text of an error (" (<words>)", or empty if there are none). For the SD card error kinds
 * (SdErrorKinds in errtext.h) and the FatFs errors (FRESULT of "fs"), only for common cases (the same as find_detail in
 * src/controller/error.c). In a 64-bit image that does not start 32-bit kernels (the RPi 5 image), "address" from where
 * 32-bit kernels go (0x8000) to KERNEL_BASE gets a note that a 32-bit kernel seems to have been sent (gantry prints
 * that on a separate line; error_explain_kernel)
 */
static const char *find_detail (const TLoaderError *pError)
{
#if AARCH == 64 && !KERNEL32
	if (same_text (pError->pName, "address") && pError->ulValue >= KERNEL_BASE_32 && pError->ulValue < KERNEL_BASE)
	{
		return " (32-bit kernel? this loader starts 64-bit kernels only)";
	}
#endif

	if (   same_text (pError->pName, "sd")
	    && pError->ulValue / 100 < sizeof SdErrorKinds / sizeof SdErrorKinds[0]
	    && SdErrorKinds[pError->ulValue / 100])
	{
		return SdErrorKinds[pError->ulValue / 100];
	}

	if (same_text (pError->pName, "fs") && pError->ulValue == FS_ERROR_NO_FILESYSTEM)
	{
		return FS_NO_FILESYSTEM_TEXT;
	}

	return "";
}

void error_describe (TLine *pLine, const TLoaderError *pError)
{
	/* For a name that is not in the table (there should be none), the name and the value */
	const char *pText = find_text (pError->pName);
	if (!pText)
	{
		line_str (pLine, pError->pName);
		if (pError->nValueFormat != ERROR_VALUE_NONE)
		{
			line_char (pLine, ' ');
			add_value (pLine, pError);
		}

		return;
	}

	for (; *pText != '\0'; pText++)
	{
		if (pText[0] != '%' || (pText[1] != 'v' && pText[1] != 'c'))
		{
			line_char (pLine, *pText);
			continue;
		}

		add_value (pLine, pError);
		if (pText[1] == 'c' && pError->ulValue > ' ' && pError->ulValue < 0x7F)
		{
			line_str (pLine, " ('");
			line_char (pLine, (char) pError->ulValue);
			line_str (pLine, "')");
		}
		pText++;
	}

	line_str (pLine, find_detail (pError));
}
