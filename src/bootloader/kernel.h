/*
 * kernel.h - Checking the bitness and the address of the kernel to start, and starting it
 *
 * The bitness of a kernel is told from its file name. If the name (without the extension) is one of the kernel*.img
 * names (../common/images.h, without the extension), the kernel has the bitness of that name (kernel7.img and
 * kernel7.hex are 32-bit). Letters are not case-sensitive (the same as names in FAT). Any other name is taken to have
 * the same bitness as this image.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef KERNEL_H
#define KERNEL_H

#include "io.h"
#include "error.h"

/* Can this image start a kernel with the bitness of the path pPath? If not, stores "bits" in *pError and returns -1
 * (checked before receiving or reading, so that the kernel does not just stop silently after the jump) */
int kernel_check_name (const char *pPath, TLoaderError *pError);

/* The address where the firmware loads the kernel of the path pPath */
uptr kernel_load_base (const char *pPath);

/* A 32-bit kernel can only be started from EL2. If the kernel at the start address ulEntry cannot be started at the
 * current exception level, stores "el" in *pError and returns -1 */
int kernel_check_entry (uptr ulEntry, TLoaderError *pError);

/* Jump to the kernel at the start address ulEntry (kernel32.h for a 32-bit kernel in a 64-bit image) */
void kernel_start (uptr ulEntry) __attribute__ ((noreturn));

#endif
