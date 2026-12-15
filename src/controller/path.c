/*
 * path.c - File paths. See path.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "path.h"
#include <stdio.h>
#include <string.h>

int path_is_separator (char c)
{
	return c == '/' || c == '\\';
}

const char *path_name_part (const char *pPath)
{
	const char *pName = pPath;
	for (const char *p = pPath; *p != '\0'; p++)
	{
		if (path_is_separator (*p))
		{
			pName = p + 1;
		}
	}

	return pName;
}

int path_join (char *pBuffer, size_t ulSize, const char *pFolder, const char *pName)
{
	size_t ulLength = strlen (pFolder);
	int bSeparated = ulLength > 0 && path_is_separator (pFolder[ulLength - 1]);

	int nLength = snprintf (pBuffer, ulSize, "%s%s%s", pFolder, bSeparated ? "" : "/", pName);

	return nLength >= 0 && (size_t) nLength < ulSize ? 0 : -1;
}
