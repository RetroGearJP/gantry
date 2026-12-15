/*
 * kernel.c - Checking the bitness and the address of the kernel to start, and starting it. See kernel.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "kernel.h"
#include "board.h"
#include "kernel32.h"
#include "path.h"
#include "protocol.h"
#include "images.h"

/* The kernel*.img names and their bitness */
static const struct
{
	const char	*pName;				/* the extension is ".img" */
	unsigned	nBits;
}
Images[] =
{
#define IMAGE_ENTRY(pName, nAArch, nRaspPi)	{pName, nAArch},
	IMAGE_TABLE (IMAGE_ENTRY)
#undef IMAGE_ENTRY
};

void jump_to_kernel (uptr ulEntry) __attribute__ ((noreturn));		/* boot*.S */

/* The length of a name without its extension (from the last '.') */
static unsigned stem_length (const char *pName)
{
	unsigned nLength = 0;
	unsigned nStem = 0;
	for (; pName[nLength] != '\0'; nLength++)
	{
		if (pName[nLength] == '.')
		{
			nStem = nLength;
		}
	}

	return nStem != 0 ? nStem : nLength;
}

/* If the name without its extension is the same as a name in the table without its extension, the bitness of that
 * name; otherwise, the bitness of this image */
static unsigned name_bits (const char *pPath)
{
	const char *pName = pPath + path_folder_length (pPath);
	unsigned nLength = stem_length (pName);
	for (unsigned i = 0; i < sizeof Images / sizeof Images[0]; i++)
	{
		const char *pImage = Images[i].pName;
		if (path_same_start (pName, pImage, nLength) && pImage[nLength] == '.')
		{
			return Images[i].nBits;
		}
	}

	return AARCH;
}

int kernel_check_name (const char *pPath, TLoaderError *pError)
{
	unsigned nBits = name_bits (pPath);
	if (nBits == AARCH || (KERNEL32 && nBits == 32))
	{
		return 0;
	}

	*pError = error_dec ("bits", nBits);

	return -1;
}

uptr kernel_load_base (const char *pPath)
{
	return name_bits (pPath) == 32 ? KERNEL_BASE_32 : KERNEL_BASE_64;
}

int kernel_check_entry (uptr ulEntry, TLoaderError *pError)
{
#if KERNEL32
	if (kernel32_entry (ulEntry) && kernel32_current_el () != 2)
	{
		*pError = error_dec ("el", kernel32_current_el ());
		return -1;
	}
#else
	(void) ulEntry;
	(void) pError;
#endif

	return 0;
}

void kernel_start (uptr ulEntry)
{
#if KERNEL32
	if (kernel32_entry (ulEntry))
	{
		kernel32_start (ulEntry);
	}
#endif

	jump_to_kernel (ulEntry);
}
