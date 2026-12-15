/*
 * sdpath.h - Tells paths on the SD card apart (kernel*.img in the root folder, boot files, paths that can be written)
 *
 * The separator can be '/' or '\\', and names are not case-sensitive (the same as FatFs).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef SDPATH_H
#define SDPATH_H

/* The path without any '/' (or '\\') at the start */
const char *sdpath_skip_root (const char *pRemote);

/* 1 if pRemote is a "kernel*.img" in the root folder (or looks like the short name of one, such as KERNEL~1.IMG) */
int sdpath_is_root_kernel (const char *pRemote);

/* 1 if the file takes effect after a reboot (config.txt, cmdline.txt and kernel*.img in the root folder) */
int sdpath_needs_reboot (const char *pRemote);

/* 1 if it is a boot file (bootcode.bin, start.elf, fixup.dat, start4.elf, fixup4.dat, config.txt, cmdline.txt, *.dtb
 * and kernel*.img in the root folder). These are deleted or moved only with --force */
int sdpath_is_boot_file (const char *pRemote);

/*
 * Check the names in a path whose file or folder is written, deleted, renamed or made: no "." or "..", and none ends
 * with "." or a space. Returns 0 if they are good, or prints the error and returns -1 (pOption is the start of the
 * error message, such as "--sdput")
 */
int sdpath_check_names (const char *pOption, const char *pRemote);

/*
 * Check that the path can be used for a file to write (sdpath_check_names, does not end with a separator, and the name
 * is not SD_TEMP_NAME). Returns 0 if it can, or prints the error and returns -1 (pOption is the start of the error
 * message, such as "--sdput")
 */
int sdpath_check_file (const char *pOption, const char *pRemote);

#endif
