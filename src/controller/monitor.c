/*
 * monitor.c - Shows the output of the started program. See monitor.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "monitor.h"
#include <stdio.h>

/* Print the line pLine (*pulLength characters, with room for a '\0') with the time in front, and empty it */
static void emit_line (char *pLine, size_t *pulLength)
{
	char Stamp[32];
	sys_format_time (Stamp, sizeof Stamp);

	pLine[*pulLength] = '\0';
	printf ("%s %s\n", Stamp, pLine);
	fflush (stdout);

	*pulLength = 0;
}

int monitor_output (TSerial *pSerial, unsigned nSeconds)
{
	char Line[1024];
	size_t ulLength = 0;

	unsigned long long ullStart = sys_now_millis ();
	while (   nSeconds == 0
	       || sys_now_millis () - ullStart < (unsigned long long) nSeconds * 1000)
	{
		char Buffer[256];
		int nRead = serial_read (pSerial, Buffer, sizeof Buffer);
		if (nRead < 0)
		{
			return -1;
		}

		if (nRead == 0)
		{
			sys_sleep_millis (10);
			continue;
		}

		for (int i = 0; i < nRead; i++)
		{
			char c = Buffer[i];
			if (c == '\r')
			{
				continue;
			}

			/* A line that is too long is split */
			if (c == '\n' || ulLength == sizeof Line - 1)
			{
				emit_line (Line, &ulLength);
			}

			if (c != '\n')
			{
				Line[ulLength++] = c;
			}
		}
	}

	if (ulLength > 0)
	{
		emit_line (Line, &ulLength);
	}

	return 0;
}
