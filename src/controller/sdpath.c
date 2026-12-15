/*
 * sdpath.c - Tells paths on the SD card apart. See sdpath.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "sdpath.h"
#include "protocol.h"
#include "path.h"
#include "text.h"
#include "msg.h"
#include <stddef.h>
#include <string.h>
#include <strings.h>

#define KERNEL_PREFIX	"kernel"	/* start and end of the name of a kernel*.img in the root folder */
#define KERNEL_SUFFIX	".img"
#define SHORT_PREFIX_LENGTH	2		/* a short name keeps at least this many characters of the long name */
#define DTB_SUFFIX		".dtb"		/* a DTB in the root folder (the Pi 4 does not boot without it) */

const char *sdpath_skip_root (const char *pRemote)
{
	return pRemote + strspn (pRemote, PATH_SEPARATORS);
}

/* If pRemote is in the root folder (not inside another folder), its name. NULL if not */
static const char *root_name (const char *pRemote)
{
	const char *pName = sdpath_skip_root (pRemote);

	return strpbrk (pName, PATH_SEPARATORS) ? NULL : pName;
}

int sdpath_is_root_kernel (const char *pRemote)
{
	const char *pName = root_name (pRemote);
	if (!pName || !text_ends_with (pName, KERNEL_SUFFIX))
	{
		return 0;
	}

	/* FatFs also finds a file by its short name. That of kernel8-rpi4.img is KERNEL~1.IMG, for example, or
	 * KE1A2B~1.IMG if the card has many similar names */
	return    strncasecmp (pName, KERNEL_PREFIX, strlen (KERNEL_PREFIX)) == 0
	       || (   strncasecmp (pName, KERNEL_PREFIX, SHORT_PREFIX_LENGTH) == 0
	           && strchr (pName, '~'));
}

int sdpath_needs_reboot (const char *pRemote)
{
	const char *pName = sdpath_skip_root (pRemote);

	return    sdpath_is_root_kernel (pRemote)
	       || strcasecmp (pName, "config.txt") == 0
	       || strcasecmp (pName, "cmdline.txt") == 0;
}

int sdpath_is_boot_file (const char *pRemote)
{
	/* Files of the firmware (start.elf and fixup.dat for the Pi 1 to 3, start4.elf and fixup4.dat for the Pi 4) and
	 * its settings */
	static const char *const Names[] = {"bootcode.bin", "start.elf", "fixup.dat", "start4.elf", "fixup4.dat",
	                                    "config.txt", "cmdline.txt"};

	const char *pName = root_name (pRemote);
	if (!pName)
	{
		return 0;
	}

	if (strlen (pName) > strlen (DTB_SUFFIX) && text_ends_with (pName, DTB_SUFFIX))
	{
		return 1;
	}

	for (size_t i = 0; i < sizeof Names / sizeof Names[0]; i++)
	{
		if (strcasecmp (pName, Names[i]) == 0)
		{
			return 1;
		}
	}

	return sdpath_is_root_kernel (pRemote);
}

int sdpath_check_names (const char *pOption, const char *pRemote)
{
	const char *p = sdpath_skip_root (pRemote);
	while (*p != '\0')
	{
		size_t ulLength = strcspn (p, PATH_SEPARATORS);

		/* FatFs in the bootloader does not handle relative paths (FF_FS_RPATH 0) */
		if (   (ulLength == 1 && p[0] == '.')
		    || (ulLength == 2 && p[0] == '.' && p[1] == '.'))
		{
			msg_error ("%s: \".\" and \"..\" are not allowed in the path on the SD card: %s\n", pOption, pRemote);
			return -1;
		}

		/* FatFs ignores these at the end of a name, so "kernel8.img." would be kernel8.img */
		if (p[ulLength - 1] == '.' || p[ulLength - 1] == ' ')
		{
			msg_error ("%s: a name on the SD card cannot end with \".\" or a space: \"%s\"\n", pOption, pRemote);
			return -1;
		}

		p += ulLength;
		p += strspn (p, PATH_SEPARATORS);
	}

	return 0;
}

int sdpath_check_file (const char *pOption, const char *pRemote)
{
	if (sdpath_check_names (pOption, pRemote) != 0)
	{
		return -1;
	}

	/* FatFs skips a separator at the end, so "dir/" would become a file named dir */
	const char *pName = path_name_part (pRemote);
	if (*pName == '\0')
	{
		msg_error ("%s: the path on the SD card must end with a file name: %s\n", pOption, pRemote);
		return -1;
	}

	/* The name of the temporary file that the bootloader uses to replace a file ('P' rejects it too) */
	if (strcasecmp (pName, SD_TEMP_NAME) == 0)
	{
		msg_error ("%s: the name %s is reserved for the bootloader: %s\n", pOption, SD_TEMP_NAME, pRemote);
		return -1;
	}

	return 0;
}
