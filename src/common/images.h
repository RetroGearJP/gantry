/*
 * images.h - The kernel*.img names (the same names as the make of Circle gives) and the bootloader image for each name
 * (the same as the table of images in src/bootloader/Makefile)
 *
 * gantry (kernels.c) uses it to check a bootloader that --sdput writes to the root folder, and to find the address when
 * it sends a kernel*.img. The bootloader (kernel.c) uses it to tell the bitness of the kernel to start from its name.
 * IMAGE_TABLE (X) lists X (<name>, <AARCH>, <RASPPI>) for each name (loaded at KERNEL_BASE_32 if AARCH is 32, at
 * KERNEL_BASE_64 if it is 64). RASPPI 0 means that there is no bootloader image with that name (kernel8-32.img, 32-bit
 * for the RPi 3, and kernel7l.img, 32-bit for the RPi 4; they are used as names of kernels to send).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef IMAGES_H
#define IMAGES_H

#define IMAGE_TABLE(X)						\
	X ("kernel.img",		32,	1)			\
	X ("kernel7.img",		32,	2)			\
	X ("kernel8-32.img",	32,	0)			\
	X ("kernel7l.img",		32,	0)			\
	X ("kernel8.img",		64,	3)			\
	X ("kernel8-rpi4.img",	64,	4)			\
	X ("kernel_2712.img",	64,	5)

#endif
