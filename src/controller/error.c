/*
 * error.c - Turns an error of the bootloader into text. See error.h
 *
 * The text for each error name is in ErrorTexts of ../common/errtext.h, so that it is the same as in the log on the
 * bootloader's screen.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "error.h"
#include "protocol.h"
#include "errtext.h"
#include "text.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The text for the error pErrorName, whose name is ulLength long. NULL if there is none */
static const char *find_text (const char *pErrorName, size_t ulLength)
{
	for (size_t i = 0; i < sizeof ErrorTexts / sizeof ErrorTexts[0]; i++)
	{
		if (   strlen (ErrorTexts[i].pName) == ulLength
		    && strncmp (pErrorName, ErrorTexts[i].pName, ulLength) == 0)
		{
			return ErrorTexts[i].pText;
		}
	}

	return NULL;
}

/*
 * The words to add after the text of an error (" (<words>)", or empty if there are none). Only for common cases of the
 * SD card error kinds (SdErrorKinds in errtext.h) and the FatFs errors (FRESULT of "fs"). It is the same as find_detail
 * in src/bootloader/error.c, used for the log on the bootloader's screen, except that the screen of the Pi 5 image also
 * adds a hint about 32-bit kernels to "address"; gantry prints that on a separate line: error_explain_kernel ()
 */
static const char *find_detail (const char *pErrorName, const char *pValue)
{
	unsigned long ulValue = strtoul (pValue, NULL, 10);

	if (   strncmp (pErrorName, "sd ", 3) == 0
	    && ulValue / 100 < sizeof SdErrorKinds / sizeof SdErrorKinds[0]
	    && SdErrorKinds[ulValue / 100])
	{
		return SdErrorKinds[ulValue / 100];
	}

	if (strncmp (pErrorName, "fs ", 3) == 0 && ulValue == FS_ERROR_NO_FILESYSTEM)
	{
		return FS_NO_FILESYSTEM_TEXT;
	}

	return "";
}

const char *error_describe (const char *pErrorName)
{
	size_t ulLength = strcspn (pErrorName, " ");	/* up to before the value (" 0x..." and so on) */
	const char *pValue = pErrorName[ulLength] == ' ' ? pErrorName + ulLength + 1 : "";

	const char *pTemplate = find_text (pErrorName, ulLength);
	if (!pTemplate)
	{
		return pErrorName;			/* unknown names, and reasons written by gantry itself, as they are */
	}

	static char s_Text[160];
	s_Text[0] = '\0';
	for (const char *p = pTemplate; *p != '\0'; p++)
	{
		if (p[0] != '%' || (p[1] != 'v' && p[1] != 'c'))
		{
			text_append (s_Text, sizeof s_Text, "%c", *p);
			continue;
		}

		p++;						/* "%v" or "%c" */
		text_append (s_Text, sizeof s_Text, "%s", pValue);
		unsigned long ulChar = strtoul (pValue, NULL, 16);
		if (*p == 'c' && ulChar > ' ' && ulChar < 0x7F)
		{
			text_append (s_Text, sizeof s_Text, " ('%c')", (int) ulChar);
		}
	}

	text_append (s_Text, sizeof s_Text, "%s", find_detail (pErrorName, pValue));

	return s_Text;
}

const char *error_explain_kernel (const char *pErrorName)
{
	/* If the address is between the lower limits of the 32-bit and the 64-bit images, it was rejected by the Pi 5
	 * image (in the other images, writing is allowed from 0x8000; WRITE_BASE in src/bootloader/board.h), and it
	 * looks like a 32-bit kernel (linked at 0x8000) was sent */
	unsigned long ulAddress;
	if (   sscanf (pErrorName, "address 0x%lx", &ulAddress) == 1
	    && ulAddress >= KERNEL_BASE_32 && ulAddress < KERNEL_BASE_64)
	{
		return "This looks like a 32-bit kernel, which the Pi 5 cannot run";
	}

	/* A 32-bit image received data above 0x8000 without a start address (a hex file without a start address record,
	 * or an img), so it looks like a 64-bit kernel (from 0x80000) was sent */
	if (sscanf (pErrorName, "entry 0x%lx", &ulAddress) == 1 && ulAddress == KERNEL_BASE_32)
	{
		return "This looks like a 64-bit kernel, which needs a 64-bit bootloader";
	}

	/* The bootloader told the bitness from the file name (a kernel*.img name without the extension) and rejected it,
	 * so add that the name was used */
	if (strncmp (pErrorName, "bits ", 5) == 0)
	{
		return "The file name decides this (kernel8 is 64-bit, kernel7 is 32-bit); if it is wrong, rename the file";
	}

	return NULL;
}
