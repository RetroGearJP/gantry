/*
 * msg.c - Printing errors and warnings
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "msg.h"
#include "path.h"
#include "text.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

static char s_ProgramName[64] = "gantry";

static int s_nProgressLength;	/* number of characters of progress shown on the current line of standard output (0
								 * if none) */

void msg_set_program_name (const char *pArgV0)
{
	if (!pArgV0)
	{
		return;
	}

	const char *pName = path_name_part (pArgV0);
	if (*pName == '\0')
	{
		return;
	}

	snprintf (s_ProgramName, sizeof s_ProgramName, "%s", pName);

	size_t ulLength = strlen (s_ProgramName);
	if (ulLength > 4 && text_ends_with (s_ProgramName, ".exe"))
	{
		s_ProgramName[ulLength - 4] = '\0';
	}
}

void msg_error (const char *pFormat, ...)
{
	/* Leave the progress line (it tells how far it got) and start a new line */
	if (s_nProgressLength != 0)
	{
		putchar ('\n');
		s_nProgressLength = 0;
	}
	fflush (stdout);

	fprintf (stderr, "%s: ", s_ProgramName);

	va_list Args;
	va_start (Args, pFormat);
	vfprintf (stderr, pFormat, Args);
	va_end (Args);

	fflush (stderr);
}

void msg_progress (const char *pFormat, ...)
{
	putchar ('\r');

	va_list Args;
	va_start (Args, pFormat);
	int nLength = vprintf (pFormat, Args);
	va_end (Args);

	fflush (stdout);

	/* The line is rewritten from its start, so the number of characters to clear is the longest so far */
	if (nLength > s_nProgressLength)
	{
		s_nProgressLength = nLength;
	}
}

void msg_progress_percent (const char *pAction, const char *pName, size_t ulDone, size_t ulTotal)
{
	unsigned nPercent = ulTotal ? (unsigned) ((unsigned long long) ulDone * 100 / ulTotal) : 100;
	msg_progress ("%s %s ... %u%%", pAction, pName, nPercent);
}

void msg_progress_clear (void)
{
	if (s_nProgressLength == 0)
	{
		return;
	}

	printf ("\r%*s\r", s_nProgressLength, "");
	fflush (stdout);

	s_nProgressLength = 0;
}

void msg_line (const char *pText, size_t ulLength)
{
	msg_progress_clear ();

	fwrite (pText, 1, ulLength, stdout);
	putchar ('\n');
	fflush (stdout);
}
