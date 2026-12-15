/*
 * kernels.h - The kernel*.img names that the firmware reads (the table is in ../common/images.h)
 *
 * Used to check a bootloader that --sdput writes to a kernel*.img in the root folder, and to find the address to place
 * a kernel*.img that gantry sends directly (see "KERNEL" in docs/controller.md).
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef KERNELS_H
#define KERNELS_H

#include "protocol.h"	/* KERNEL_BASE_32 and KERNEL_BASE_64, the addresses where the firmware loads a kernel */

/*
 * Return the mark "#VARIANT:<AARCH> <RASPPI>" of the bootloader image for pName (a name without folders, not
 * case-sensitive). NULL for a name that is not in the table, or one without a bootloader image (kernel8-32.img,
 * kernel7l.img)
 */
const char *kernels_variant (const char *pName);

/* Return the name whose bootloader image has the mark pVariant ("#VARIANT:<AARCH> <RASPPI>"). NULL if there is none */
const char *kernels_variant_name (const char *pVariant);

/*
 * If pName is in the table, return the address where the firmware loads a kernel of that name (KERNEL_BASE_32 or
 * KERNEL_BASE_64). 0 if it is not
 */
unsigned long kernels_load_address (const char *pName);

/* All the names in the table, joined with ", " (used to explain an error) */
const char *kernels_names (void);

#endif
