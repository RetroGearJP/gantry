/*
 * kernels.c - The kernel*.img names (the table is in images.h). See kernels.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "kernels.h"
#include "protocol.h"
#include "images.h"
#include "text.h"
#include <stddef.h>
#include <string.h>
#include <strings.h>

/* The names, and the mark of the bootloader image for each (NULL if there is no image). The load address also
 * depends on whether AARCH is 32 or 64 */
static const struct
{
	const char		*pName;
	const char		*pVariant;
	unsigned long	ulLoadAddress;
}
Kernels[] =
{
#define KERNEL_ENTRY(pName, nAArch, nRaspPi) \
	{pName, (nRaspPi) ? VARIANT_PREFIX #nAArch " " #nRaspPi : NULL, (nAArch) == 32 ? KERNEL_BASE_32 : KERNEL_BASE_64},
	IMAGE_TABLE (KERNEL_ENTRY)
#undef KERNEL_ENTRY
};

const char *kernels_names (void)
{
	static char s_Names[128];
	if (s_Names[0] == '\0')
	{
		for (size_t i = 0; i < sizeof Kernels / sizeof Kernels[0]; i++)
		{
			text_append (s_Names, sizeof s_Names, "%s%s", i > 0 ? ", " : "", Kernels[i].pName);
		}
	}

	return s_Names;
}

/* The position of pName in the table. -1 if it is not there */
static int find (const char *pName)
{
	for (size_t i = 0; i < sizeof Kernels / sizeof Kernels[0]; i++)
	{
		if (strcasecmp (pName, Kernels[i].pName) == 0)
		{
			return (int) i;
		}
	}

	return -1;
}

const char *kernels_variant (const char *pName)
{
	int nIndex = find (pName);

	return nIndex < 0 ? NULL : Kernels[nIndex].pVariant;
}

const char *kernels_variant_name (const char *pVariant)
{
	for (size_t i = 0; i < sizeof Kernels / sizeof Kernels[0]; i++)
	{
		if (Kernels[i].pVariant && strcmp (pVariant, Kernels[i].pVariant) == 0)
		{
			return Kernels[i].pName;
		}
	}

	return NULL;
}

unsigned long kernels_load_address (const char *pName)
{
	int nIndex = find (pName);

	return nIndex < 0 ? 0 : Kernels[nIndex].ulLoadAddress;
}
