/*
 * lib.c - Functions with standard C names (the standard library is not used)
 *
 * These are functions that GCC may call even with -ffreestanding (to initialize an array on the stack, for example) and
 * those that FatFs (fatfs/ff.c) uses. They are built with -fno-tree-loop-distribute-patterns, so the loops in them are
 * never replaced with calls to the functions themselves.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
typedef __SIZE_TYPE__ size_t;

void *memset (void *pBuffer, int nValue, size_t ulLength);
void *memcpy (void *pDest, const void *pSource, size_t ulLength);
int memcmp (const void *pBuffer1, const void *pBuffer2, size_t ulLength);
char *strchr (const char *pString, int nChar);

void *memset (void *pBuffer, int nValue, size_t ulLength)
{
	unsigned char *p = pBuffer;
	while (ulLength--)
	{
		*p++ = (unsigned char) nValue;
	}

	return pBuffer;
}

void *memcpy (void *pDest, const void *pSource, size_t ulLength)
{
	unsigned char *pd = pDest;
	const unsigned char *ps = pSource;
	while (ulLength--)
	{
		*pd++ = *ps++;
	}

	return pDest;
}

int memcmp (const void *pBuffer1, const void *pBuffer2, size_t ulLength)
{
	const unsigned char *p1 = pBuffer1;
	const unsigned char *p2 = pBuffer2;
	for (; ulLength > 0; ulLength--, p1++, p2++)
	{
		if (*p1 != *p2)
		{
			return *p1 - *p2;
		}
	}

	return 0;
}

char *strchr (const char *pString, int nChar)
{
	for (;; pString++)
	{
		if (*pString == (char) nChar)
		{
			return (char *) pString;
		}

		if (*pString == '\0')
		{
			return 0;
		}
	}
}
