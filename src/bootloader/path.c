/*
 * path.c - File paths and names. See path.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "path.h"

unsigned path_folder_length (const char *pPath)
{
	unsigned nLength = 0;
	for (unsigned i = 0; pPath[i] != '\0'; i++)
	{
		if (pPath[i] == '/' || pPath[i] == '\\')
		{
			nLength = i + 1;
		}
	}

	return nLength;
}

static char to_lower (char c)
{
	return c >= 'A' && c <= 'Z' ? (char) (c - 'A' + 'a') : c;
}

int path_same_start (const char *pName1, const char *pName2, unsigned nLength)
{
	for (unsigned i = 0; i < nLength; i++)
	{
		if (to_lower (pName1[i]) != to_lower (pName2[i]))
		{
			return 0;
		}

		if (pName1[i] == '\0')
		{
			return 1;
		}
	}

	return 1;
}
