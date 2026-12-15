/*
 * cmdline.c - Options on the kernel command line (cmdline.txt)
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "cmdline.h"
#include "mbox.h"

/* If pString starts with pPrefix, return what follows it; 0 if not */
static const char *skip_prefix (const char *pString, const char *pPrefix)
{
	for (; *pPrefix != '\0'; pString++, pPrefix++)
	{
		if (*pString != *pPrefix)
		{
			return 0;
		}
	}

	return pString;
}

/*
 * Read the command line into CommandLine, and return the start of the value of the option "pName=". Returns 0 if it
 * cannot be read or there is no such option. The caller has CommandLine on its stack (this is called only at start, so
 * it does not use .bss inside LOADER_MAX_SIZE)
 */
static const char *find_option (char CommandLine[MBOX_COMMAND_LINE_SIZE], const char *pName)
{
	if (mbox_get_command_line (CommandLine, MBOX_COMMAND_LINE_SIZE) != 0)
	{
		return 0;
	}

	for (const char *p = CommandLine; *p != '\0'; p++)
	{
		/* An option starts at the beginning or after white space */
		if (p != CommandLine && p[-1] != ' ' && p[-1] != '\t' && p[-1] != '\n')
		{
			continue;
		}

		const char *pValue = skip_prefix (p, pName);
		if (pValue && *pValue == '=')
		{
			return pValue + 1;
		}
	}

	return 0;
}

unsigned cmdline_get_number (const char *pName, unsigned nDefault, unsigned nMax)
{
	char CommandLine[MBOX_COMMAND_LINE_SIZE];
	const char *p = find_option (CommandLine, pName);
	if (!p || *p < '0' || *p > '9')
	{
		return nDefault;
	}

	unsigned nValue = 0;
	for (; *p >= '0' && *p <= '9'; p++)
	{
		if (nValue <= nMax)	/* stop once it is larger, so that it does not overflow */
		{
			nValue = nValue * 10 + (*p - '0');
		}
	}

	return nValue <= nMax ? nValue : nMax;
}

unsigned cmdline_get_text (const char *pName, char *pBuffer, unsigned nSize)
{
	pBuffer[0] = '\0';

	char CommandLine[MBOX_COMMAND_LINE_SIZE];
	const char *p = find_option (CommandLine, pName);
	if (!p)
	{
		return 0;
	}

	unsigned nLength = 0;
	for (; *p != '\0' && *p != ' ' && *p != '\t' && *p != '\n'; p++)
	{
		if (*p < 0x21 || *p > 0x7E || nLength + 1 >= nSize)
		{
			pBuffer[0] = '\0';
			return 0;
		}

		pBuffer[nLength++] = *p;
	}
	pBuffer[nLength] = '\0';

	return nLength;
}
