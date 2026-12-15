/*
 * sys_win32.c - The OS-specific parts (Windows). See sys.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifdef _WIN32

#include "sys.h"
#include "text.h"
#include "msg.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct TSerial
{
	HANDLE	hFile;
};

/* The description of GetLastError () (in English, or in the language of the OS if there is none). Returns a static
 * buffer */
static const char *last_error_message (void)
{
	static char s_Buffer[256];

	DWORD dwError = GetLastError ();
	DWORD dwLength = FormatMessageA (FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
	                                 NULL, dwError, MAKELANGID (LANG_ENGLISH, SUBLANG_DEFAULT),
	                                 s_Buffer, sizeof s_Buffer, NULL);
	if (dwLength == 0)
	{
		dwLength = FormatMessageA (FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
		                           NULL, dwError, 0, s_Buffer, sizeof s_Buffer, NULL);
	}

	if (dwLength == 0)
	{
		snprintf (s_Buffer, sizeof s_Buffer, "error %lu", (unsigned long) dwError);
	}

	/* Remove the line feed and the period at the end */
	size_t ulLength = strlen (s_Buffer);
	while (ulLength > 0 && strchr ("\r\n .", s_Buffer[ulLength - 1]))
	{
		s_Buffer[--ulLength] = '\0';
	}

	return s_Buffer;
}

/* If pName is pPrefix (not case-sensitive) followed by a number of 1 to 3 digits, return the number. -1 if not */
static int port_number (const char *pName, const char *pPrefix)
{
	size_t ulPrefix = strlen (pPrefix);
	if (_strnicmp (pName, pPrefix, ulPrefix) != 0)
	{
		return -1;
	}

	const char *pDigits = pName + ulPrefix;
	size_t ulDigits = strlen (pDigits);
	if (   ulDigits == 0
	    || ulDigits > 3
	    || strspn (pDigits, "0123456789") != ulDigits)
	{
		return -1;
	}

	return atoi (pDigits);
}

/*
 * Turn the name of a port into the name for CreateFile (). "COMn" and "/dev/ttySn" (see sys.h) become "\\.\COMn", and
 * other names are passed as they are.
 */
static void make_device_name (char *pBuffer, size_t ulSize, const char *pName)
{
	int nPort = port_number (pName, "COM");
	if (nPort < 0)
	{
		nPort = port_number (pName, "/dev/ttyS");
	}

	if (nPort >= 0)
	{
		snprintf (pBuffer, ulSize, "\\\\.\\COM%d", nPort);
	}
	else
	{
		snprintf (pBuffer, ulSize, "%s", pName);
	}
}

/* Return all the names from QueryDosDevice () (separated by '\0' and ended by an empty name; from malloc). NULL if
 * they cannot be read */
static char *read_device_names (void)
{
	for (DWORD dwSize = 64 * 1024; dwSize <= 16 * 1024 * 1024; dwSize *= 2)
	{
		char *pNames = malloc (dwSize);
		if (!pNames)
		{
			return NULL;
		}

		if (QueryDosDeviceA (NULL, pNames, dwSize) != 0)
		{
			return pNames;
		}

		DWORD dwError = GetLastError ();
		free (pNames);
		if (dwError != ERROR_INSUFFICIENT_BUFFER)
		{
			return NULL;
		}
	}

	return NULL;
}

/*
 * List the COM ports of this PC by number (a hint when a port cannot be opened).
 * "COMn" is picked out of the device names (this needs only KERNEL32, so no other DLL is used)
 */
static void report_ports (void)
{
	char *pNames = read_device_names ();
	if (!pNames)
	{
		return;
	}

	char Found[1000] = { 0 };	/* port_number () takes up to 3 digits */
	for (const char *pName = pNames; *pName; pName += strlen (pName) + 1)
	{
		int nPort = port_number (pName, "COM");
		if (nPort >= 0)
		{
			Found[nPort] = 1;
		}
	}
	free (pNames);

	char Line[512] = "";
	for (int i = 0; i < (int) sizeof Found; i++)
	{
		if (Found[i])
		{
			text_append (Line, sizeof Line, "%sCOM%d", Line[0] ? ", " : "", i);
		}
	}

	if (Line[0])
	{
		msg_error ("Serial ports on this PC: %s\n", Line);
	}
	else
	{
		msg_error ("No serial ports on this PC (is the USB serial adapter plugged in?)\n");
	}
}

/* Read the current settings of the port into *pDcb. Returns nonzero on success */
static BOOL get_comm_state (HANDLE hFile, DCB *pDcb)
{
	memset (pDcb, 0, sizeof *pDcb);
	pDcb->DCBlength = sizeof *pDcb;

	return GetCommState (hFile, pDcb);
}

/* Explain why the port pName could not be opened. Call it right after the failure */
static void report_open_error (const char *pName)
{
	DWORD dwError = GetLastError ();
	if (dwError == ERROR_FILE_NOT_FOUND || dwError == ERROR_PATH_NOT_FOUND)
	{
		msg_error ("Cannot open %s: no such port\n", pName);	/* the text of Windows is about a file */
		report_ports ();
		return;
	}

	msg_error ("Cannot open %s: %s\n", pName, last_error_message ());
	if (dwError == ERROR_ACCESS_DENIED)
	{
		msg_error ("Close the program that uses %s, such as a terminal program, and try again\n", pName);
	}
}

/* Set the open port pName to nBaud and to the rules of serial_open (). Returns 0 on success, or prints the error and
 * returns -1 */
static int set_up_port (HANDLE hFile, const char *pName, unsigned nBaud)
{
	DCB Dcb;
	if (!get_comm_state (hFile, &Dcb))
	{
		msg_error ("Cannot get the settings of %s: %s\n", pName, last_error_message ());
		return -1;
	}

	Dcb.BaudRate        = nBaud;
	Dcb.ByteSize        = 8;
	Dcb.Parity          = NOPARITY;
	Dcb.StopBits        = ONESTOPBIT;
	Dcb.fBinary         = TRUE;
	Dcb.fParity         = FALSE;
	Dcb.fOutxCtsFlow    = FALSE;
	Dcb.fOutxDsrFlow    = FALSE;
	Dcb.fDsrSensitivity = FALSE;
	Dcb.fOutX           = FALSE;
	Dcb.fInX            = FALSE;
	Dcb.fNull           = FALSE;
	Dcb.fAbortOnError   = FALSE;
	Dcb.fDtrControl     = DTR_CONTROL_DISABLE;	/* if the line wired to RUN stays asserted, the Pi is held in reset */
	Dcb.fRtsControl     = RTS_CONTROL_DISABLE;
	if (!SetCommState (hFile, &Dcb))
	{
		msg_error ("Cannot set up %s at %u baud: %s\n", pName, nBaud, last_error_message ());
		return -1;
	}

	/* ReadFile () returns only what has arrived, without waiting, and WriteFile () waits until everything is written */
	COMMTIMEOUTS Timeouts;
	memset (&Timeouts, 0, sizeof Timeouts);
	Timeouts.ReadIntervalTimeout = MAXDWORD;
	if (!SetCommTimeouts (hFile, &Timeouts))
	{
		msg_error ("Cannot set the timeouts of %s: %s\n", pName, last_error_message ());
		return -1;
	}

	PurgeComm (hFile, PURGE_RXCLEAR);

	return 0;
}

TSerial *serial_open (const char *pName, unsigned nBaud)
{
	char Device[64];
	make_device_name (Device, sizeof Device, pName);

	HANDLE hFile = CreateFileA (Device, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
	if (hFile == INVALID_HANDLE_VALUE)
	{
		report_open_error (pName);
		return NULL;
	}

	if (set_up_port (hFile, pName, nBaud) != 0)
	{
		CloseHandle (hFile);
		return NULL;
	}

	TSerial *pSerial = malloc (sizeof *pSerial);
	if (!pSerial)
	{
		msg_error ("Not enough memory\n");
		CloseHandle (hFile);
		return NULL;
	}
	pSerial->hFile = hFile;

	return pSerial;
}

void serial_close (TSerial *pSerial)
{
	CloseHandle (pSerial->hFile);
	free (pSerial);
}

int serial_set_baud (TSerial *pSerial, unsigned nBaud)
{
	DCB Dcb;
	if (!get_comm_state (pSerial->hFile, &Dcb))
	{
		msg_error ("Cannot get the port settings: %s\n", last_error_message ());
		return -1;
	}

	Dcb.BaudRate = nBaud;
	if (!SetCommState (pSerial->hFile, &Dcb))
	{
		msg_error ("Cannot set %u baud: %s\n", nBaud, last_error_message ());
		return -1;
	}

	return 0;
}

int serial_check_baud (TSerial *pSerial, unsigned nBaud)
{
	/* Find out whether the driver refuses it by setting it, then set it back */
	DCB Dcb;
	if (!get_comm_state (pSerial->hFile, &Dcb))
	{
		return -1;
	}

	DCB New = Dcb;
	New.BaudRate = nBaud;

	return SetCommState (pSerial->hFile, &New) && SetCommState (pSerial->hFile, &Dcb) ? 0 : -1;
}

int serial_set_line (TSerial *pSerial, TSerialLine Line, int bOn)
{
	DWORD dwFunction = Line == SERIAL_RTS ? (bOn ? SETRTS : CLRRTS) : (bOn ? SETDTR : CLRDTR);
	if (!EscapeCommFunction (pSerial->hFile, dwFunction))
	{
		msg_error ("Cannot set %s: %s\n", SERIAL_LINE_NAME (Line), last_error_message ());
		return -1;
	}

	return 0;
}

int serial_write (TSerial *pSerial, const void *pData, size_t ulLength)
{
	const char *p = pData;
	while (ulLength > 0)
	{
		DWORD dwChunk = ulLength > 0x40000000 ? 0x40000000 : (DWORD) ulLength;
		DWORD dwWritten;
		if (!WriteFile (pSerial->hFile, p, dwChunk, &dwWritten, NULL))
		{
			msg_error ("Cannot write to the serial port: %s\n", last_error_message ());
			return -1;
		}

		if (dwWritten == 0)
		{
			msg_error ("Cannot write to the serial port: nothing was written\n");
			return -1;
		}

		p += dwWritten;
		ulLength -= dwWritten;
	}

	return 0;
}

void serial_drain (TSerial *pSerial)
{
	FlushFileBuffers (pSerial->hFile);
}

int serial_read (TSerial *pSerial, void *pBuffer, size_t ulSize)
{
	DWORD dwRead;
	if (!ReadFile (pSerial->hFile, pBuffer, (DWORD) ulSize, &dwRead, NULL))
	{
		msg_error ("Cannot read from the serial port: %s\n", last_error_message ());
		return -1;
	}

	return (int) dwRead;
}

void serial_purge_input (TSerial *pSerial)
{
	PurgeComm (pSerial->hFile, PURGE_RXCLEAR);
}

unsigned long long sys_now_millis (void)
{
	static LARGE_INTEGER s_Frequency;
	if (s_Frequency.QuadPart == 0)
	{
		QueryPerformanceFrequency (&s_Frequency);
	}

	LARGE_INTEGER Counter;
	QueryPerformanceCounter (&Counter);

	unsigned long long ullCount = Counter.QuadPart;
	unsigned long long ullFrequency = s_Frequency.QuadPart;

	return ullCount / ullFrequency * 1000 + ullCount % ullFrequency * 1000 / ullFrequency;
}

void sys_sleep_millis (unsigned nMillis)
{
	Sleep (nMillis);
}

void sys_format_time (char *pBuffer, size_t ulSize)
{
	SYSTEMTIME Time;
	GetLocalTime (&Time);

	snprintf (pBuffer, ulSize, "%02u:%02u:%02u.%03u",
	          Time.wHour, Time.wMinute, Time.wSecond, Time.wMilliseconds);
}

void sys_local_time (struct tm *pTime)
{
	time_t Now = time (NULL);
	if (localtime_s (pTime, &Now) != 0)
	{
		memset (pTime, 0, sizeof *pTime);
	}
}

int sys_is_folder (const char *pPath)
{
	DWORD dwAttributes = GetFileAttributesA (pPath);

	return dwAttributes != INVALID_FILE_ATTRIBUTES && (dwAttributes & FILE_ATTRIBUTE_DIRECTORY);
}

int sys_make_folder (const char *pPath)
{
	if (CreateDirectoryA (pPath, NULL))
	{
		return 0;
	}

	if (GetLastError () == ERROR_ALREADY_EXISTS)
	{
		if (sys_is_folder (pPath))
		{
			return 0;
		}

		msg_error ("Cannot make the folder %s: a file of that name is there\n", pPath);
		return -1;
	}

	msg_error ("Cannot make the folder %s: %s\n", pPath, last_error_message ());

	return -1;
}

int sys_list_folder (const char *pPath, TSysFolderHandler *pHandler, void *pContext)
{
	char Pattern[MAX_PATH + 4];
	if ((size_t) snprintf (Pattern, sizeof Pattern, "%s\\*", pPath) >= sizeof Pattern)
	{
		msg_error ("Cannot read the folder %s: the path is too long\n", pPath);
		return -1;
	}

	WIN32_FIND_DATAA Data;
	HANDLE hFind = FindFirstFileA (Pattern, &Data);
	if (hFind == INVALID_HANDLE_VALUE)
	{
		if (GetLastError () == ERROR_FILE_NOT_FOUND)
		{
			return 0;								/* empty (the root of a drive and so on, where there is not even
													 * ".") */
		}

		msg_error ("Cannot read the folder %s: %s\n", pPath, last_error_message ());
		return -1;
	}

	int nResult = 0;
	do
	{
		if (strcmp (Data.cFileName, ".") != 0 && strcmp (Data.cFileName, "..") != 0)
		{
			nResult = (*pHandler) (pContext, Data.cFileName,
			                       (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0);
		}
	}
	while (nResult == 0 && FindNextFileA (hFind, &Data));

	if (nResult == 0 && GetLastError () != ERROR_NO_MORE_FILES)
	{
		msg_error ("Cannot read the folder %s: %s\n", pPath, last_error_message ());
		nResult = -1;
	}

	FindClose (hFind);

	return nResult;
}

#endif	/* _WIN32 */
