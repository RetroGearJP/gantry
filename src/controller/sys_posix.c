/*
 * sys_posix.c - The OS-specific parts (Linux and macOS). See sys.h
 *
 * On Linux, the driver asserts DTR and RTS as soon as the port is opened (they are turned off after that), so the Pi
 * may be reset even without --reset (not tested).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef _WIN32

#include "sys.h"
#include "text.h"
#include "msg.h"
#include <termios.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <time.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <glob.h>
#include <dirent.h>
#include <sys/ioctl.h>
#include <sys/stat.h>

struct TSerial
{
	int	nFile;
};

/*
 * Select only the termios speed constants that the headers of this OS have (POSIX defines them only up to 38400; higher
 * ones depend on the OS, and macOS has none above 230400).
 * Returns B0 for a speed that cannot be used.
 */
static speed_t baud_to_speed (unsigned nBaud)
{
	switch (nBaud)
	{
#define SPEED(n)	case n: return B##n;
	SPEED (1200)
	SPEED (2400)
	SPEED (4800)
	SPEED (9600)
	SPEED (19200)
	SPEED (38400)
#ifdef B57600
	SPEED (57600)
#endif
#ifdef B115200
	SPEED (115200)
#endif
#ifdef B230400
	SPEED (230400)
#endif
#ifdef B460800
	SPEED (460800)
#endif
#ifdef B500000
	SPEED (500000)
#endif
#ifdef B576000
	SPEED (576000)
#endif
#ifdef B921600
	SPEED (921600)
#endif
#ifdef B1000000
	SPEED (1000000)
#endif
#ifdef B1152000
	SPEED (1152000)
#endif
#ifdef B1500000
	SPEED (1500000)
#endif
#ifdef B2000000
	SPEED (2000000)
#endif
#ifdef B2500000
	SPEED (2500000)
#endif
#ifdef B3000000
	SPEED (3000000)
#endif
#ifdef B3500000
	SPEED (3500000)
#endif
#ifdef B4000000
	SPEED (4000000)
#endif
#undef SPEED
	default:
		return B0;
	}
}

/* As a hint when a port cannot be opened, list the ports that look like USB serial adapters (by their names on Linux
 * and macOS) */
static void report_ports (void)
{
	static const char *const Patterns[] = { "/dev/ttyUSB*", "/dev/ttyACM*", "/dev/cu.usb*" };

	char Line[512] = "";
	for (size_t i = 0; i < sizeof Patterns / sizeof Patterns[0]; i++)
	{
		glob_t Found;
		if (glob (Patterns[i], 0, NULL, &Found) != 0)
		{
			continue;
		}

		for (size_t j = 0; j < Found.gl_pathc; j++)
		{
			text_append (Line, sizeof Line, "%s%s", Line[0] ? ", " : "", Found.gl_pathv[j]);
		}
		globfree (&Found);
	}

	if (Line[0])
	{
		msg_error ("Serial ports on this PC: %s\n", Line);
	}
	else
	{
		msg_error ("No USB serial ports on this PC (is the USB serial adapter plugged in?)\n");
	}
}

/* Explain why the port pName could not be opened. Call it right after the failure */
static void report_open_error (const char *pName)
{
	int nError = errno;
	msg_error ("Cannot open %s: %s\n", pName, nError == ENOENT ? "no such port" : strerror (nError));

	if (nError == EBUSY)
	{
		msg_error ("Close the program that uses %s, such as a terminal program, and try again\n", pName);
	}
	else if (nError == EACCES)
	{
		msg_error ("On Linux, the user may need to be in the group of %s (often dialout)\n", pName);
	}
	else if (nError == ENOENT)
	{
		report_ports ();
	}
}

/* Set both the sending and the receiving speed to Speed */
static void set_speed (struct termios *pTty, speed_t Speed)
{
	cfsetospeed (pTty, Speed);
	cfsetispeed (pTty, Speed);
}

/* Set the open port pName to nBaud (Speed) and to the rules of serial_open (). Returns 0 on success, or prints the
 * error and returns -1 */
static int set_up_port (int nFile, const char *pName, unsigned nBaud, speed_t Speed)
{
	int nFlags = fcntl (nFile, F_GETFL, 0);
	if (nFlags < 0 || fcntl (nFile, F_SETFL, nFlags & ~O_NONBLOCK) < 0)
	{
		msg_error ("Cannot set up %s: %s\n", pName, strerror (errno));
		return -1;
	}

	struct termios Tty;
	if (tcgetattr (nFile, &Tty) < 0)
	{
		msg_error ("Cannot get the settings of %s: %s\n", pName, strerror (errno));
		return -1;
	}

	cfmakeraw (&Tty);					/* 8 bits, no parity, no conversion */
	Tty.c_cflag |= CLOCAL | CREAD;		/* ignore the modem control lines */
	Tty.c_cflag &= ~(CSTOPB | CRTSCTS);	/* 1 stop bit, no flow control */
	Tty.c_cc[VMIN] = 0;					/* read () returns only what has arrived, without waiting */
	Tty.c_cc[VTIME] = 0;
	set_speed (&Tty, Speed);

	if (tcsetattr (nFile, TCSANOW, &Tty) < 0)
	{
		msg_error ("Cannot set up %s at %u baud: %s\n", pName, nBaud, strerror (errno));
		return -1;
	}

	/* If the line wired to RUN stays asserted, the Pi is held in reset */
	int nBits = TIOCM_DTR | TIOCM_RTS;
	ioctl (nFile, TIOCMBIC, &nBits);

	tcflush (nFile, TCIFLUSH);

	return 0;
}

TSerial *serial_open (const char *pName, unsigned nBaud)
{
	speed_t Speed = baud_to_speed (nBaud);
	if (Speed == B0)
	{
		msg_error ("This system cannot use %u baud\n", nBaud);
		return NULL;
	}

	/* O_NONBLOCK: do not wait for the modem control lines when opening (needed on macOS). set_up_port () removes it */
	int nFile = open (pName, O_RDWR | O_NOCTTY | O_NONBLOCK);
	if (nFile < 0)
	{
		report_open_error (pName);
		return NULL;
	}

	if (set_up_port (nFile, pName, nBaud, Speed) != 0)
	{
		close (nFile);
		return NULL;
	}

	TSerial *pSerial = malloc (sizeof *pSerial);
	if (!pSerial)
	{
		msg_error ("Not enough memory\n");
		close (nFile);
		return NULL;
	}
	pSerial->nFile = nFile;

	return pSerial;
}

void serial_close (TSerial *pSerial)
{
	close (pSerial->nFile);
	free (pSerial);
}

int serial_set_baud (TSerial *pSerial, unsigned nBaud)
{
	speed_t Speed = baud_to_speed (nBaud);
	if (Speed == B0)
	{
		msg_error ("This system cannot use %u baud\n", nBaud);
		return -1;
	}

	struct termios Tty;
	if (tcgetattr (pSerial->nFile, &Tty) < 0)
	{
		msg_error ("Cannot get the port settings: %s\n", strerror (errno));
		return -1;
	}

	set_speed (&Tty, Speed);
	if (tcsetattr (pSerial->nFile, TCSANOW, &Tty) < 0)
	{
		msg_error ("Cannot set %u baud: %s\n", nBaud, strerror (errno));
		return -1;
	}

	return 0;
}

int serial_check_baud (TSerial *pSerial, unsigned nBaud)
{
	speed_t Speed = baud_to_speed (nBaud);
	if (Speed == B0)
	{
		return -1;
	}

	/* Find out whether the driver refuses it by setting it, then set it back (the same as in sys_win32.c).
	 * tcsetattr () returns success even if only part of it took effect, so read the settings back and compare the
	 * speed */
	struct termios Old;
	if (tcgetattr (pSerial->nFile, &Old) < 0)
	{
		return -1;
	}

	struct termios Tty = Old;
	set_speed (&Tty, Speed);

	struct termios Set;
	int nResult =    tcsetattr (pSerial->nFile, TCSANOW, &Tty) == 0
	              && tcgetattr (pSerial->nFile, &Set) == 0
	              && cfgetospeed (&Set) == Speed ? 0 : -1;

	return tcsetattr (pSerial->nFile, TCSANOW, &Old) == 0 ? nResult : -1;
}

int serial_set_line (TSerial *pSerial, TSerialLine Line, int bOn)
{
	int nBits = Line == SERIAL_RTS ? TIOCM_RTS : TIOCM_DTR;
	if (ioctl (pSerial->nFile, bOn ? TIOCMBIS : TIOCMBIC, &nBits) < 0)
	{
		msg_error ("Cannot set %s: %s\n", SERIAL_LINE_NAME (Line), strerror (errno));
		return -1;
	}

	return 0;
}

int serial_write (TSerial *pSerial, const void *pData, size_t ulLength)
{
	const char *p = pData;
	while (ulLength > 0)
	{
		ssize_t nWritten = write (pSerial->nFile, p, ulLength);
		if (nWritten < 0)
		{
			if (errno == EINTR)
			{
				continue;
			}

			msg_error ("Cannot write to the serial port: %s\n", strerror (errno));
			return -1;
		}

		p += nWritten;
		ulLength -= (size_t) nWritten;
	}

	return 0;
}

void serial_drain (TSerial *pSerial)
{
	tcdrain (pSerial->nFile);
}

/* Is the port gone (the USB serial adapter was unplugged)? Even then, read () returns 0, the same as when nothing
 * has arrived */
static int port_is_gone (TSerial *pSerial)
{
	struct pollfd Poll = {.fd = pSerial->nFile, .events = POLLIN};

	return poll (&Poll, 1, 0) > 0 && (Poll.revents & (POLLHUP | POLLERR));
}

int serial_read (TSerial *pSerial, void *pBuffer, size_t ulSize)
{
	ssize_t nRead = read (pSerial->nFile, pBuffer, ulSize);
	if (nRead < 0)
	{
		if (errno == EINTR || errno == EAGAIN)
		{
			return 0;
		}

		msg_error ("Cannot read from the serial port: %s\n", strerror (errno));
		return -1;
	}

	if (nRead == 0 && port_is_gone (pSerial))
	{
		msg_error ("Cannot read from the serial port: it is gone (is the USB serial adapter plugged in?)\n");
		return -1;
	}

	return (int) nRead;
}

void serial_purge_input (TSerial *pSerial)
{
	tcflush (pSerial->nFile, TCIFLUSH);
}

unsigned long long sys_now_millis (void)
{
	struct timespec Now;
	clock_gettime (CLOCK_MONOTONIC, &Now);

	return (unsigned long long) Now.tv_sec * 1000 + Now.tv_nsec / 1000000;
}

void sys_sleep_millis (unsigned nMillis)
{
	struct timespec Duration;
	Duration.tv_sec = nMillis / 1000;
	Duration.tv_nsec = (long) (nMillis % 1000) * 1000000;

	while (nanosleep (&Duration, &Duration) < 0 && errno == EINTR)
	{
		/* wait for the rest */
	}
}

void sys_format_time (char *pBuffer, size_t ulSize)
{
	struct timespec Now;
	clock_gettime (CLOCK_REALTIME, &Now);

	struct tm Time;
	localtime_r (&Now.tv_sec, &Time);

	snprintf (pBuffer, ulSize, "%02d:%02d:%02d.%03ld",
	          Time.tm_hour, Time.tm_min, Time.tm_sec, Now.tv_nsec / 1000000);
}

void sys_local_time (struct tm *pTime)
{
	time_t Now = time (NULL);
	if (!localtime_r (&Now, pTime))
	{
		memset (pTime, 0, sizeof *pTime);
	}
}

int sys_is_folder (const char *pPath)
{
	struct stat Status;

	return stat (pPath, &Status) == 0 && S_ISDIR (Status.st_mode);
}

int sys_make_folder (const char *pPath)
{
	if (mkdir (pPath, 0777) == 0 || (errno == EEXIST && sys_is_folder (pPath)))
	{
		return 0;
	}

	if (errno == EEXIST)
	{
		msg_error ("Cannot make the folder %s: a file of that name is there\n", pPath);
		return -1;
	}

	msg_error ("Cannot make the folder %s: %s\n", pPath, strerror (errno));

	return -1;
}

int sys_list_folder (const char *pPath, TSysFolderHandler *pHandler, void *pContext)
{
	DIR *pFolder = opendir (pPath);
	if (!pFolder)
	{
		msg_error ("Cannot read the folder %s: %s\n", pPath, strerror (errno));
		return -1;
	}

	int nResult = 0;
	struct dirent *pEntry;
	while (nResult == 0 && (pEntry = readdir (pFolder)) != NULL)
	{
		if (strcmp (pEntry->d_name, ".") == 0 || strcmp (pEntry->d_name, "..") == 0)
		{
			continue;
		}

		char Child[4096];
		snprintf (Child, sizeof Child, "%s/%s", pPath, pEntry->d_name);
		nResult = (*pHandler) (pContext, pEntry->d_name, sys_is_folder (Child));
	}

	closedir (pFolder);

	return nResult;
}

#endif	/* !_WIN32 */
