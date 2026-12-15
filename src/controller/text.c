/*
 * text.c - Small functions for strings. See text.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "text.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <strings.h>

int text_char_is_printable (char c)
{
	return (unsigned char) c >= 0x20 && (unsigned char) c <= 0x7E;
}

int text_is_printable (const char *pText, size_t ulLength)
{
	for (size_t i = 0; i < ulLength; i++)
	{
		if (!text_char_is_printable (pText[i]))
		{
			return 0;
		}
	}

	return 1;
}

int text_ends_with (const char *pText, const char *pEnd)
{
	size_t ulLength = strlen (pText);
	size_t ulEndLength = strlen (pEnd);

	return ulLength >= ulEndLength && strcasecmp (pText + ulLength - ulEndLength, pEnd) == 0;
}

void text_copy (char *pDest, size_t ulDestSize, const char *pSource, size_t ulLength)
{
	size_t ulCopy = ulLength < ulDestSize ? ulLength : ulDestSize - 1;
	memcpy (pDest, pSource, ulCopy);
	pDest[ulCopy] = '\0';
}

void text_append (char *pDest, size_t ulDestSize, const char *pFormat, ...)
{
	size_t ulUsed = strlen (pDest);

	va_list Args;
	va_start (Args, pFormat);
	vsnprintf (pDest + ulUsed, ulDestSize - ulUsed, pFormat, Args);
	va_end (Args);
}
