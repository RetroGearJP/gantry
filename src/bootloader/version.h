/*
 * version.h - The version of the bootloader and the image mark (the protocol version is PROTOCOL_VERSION in
 * ../common/protocol.h)
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef VERSION_H
#define VERSION_H

#include "protocol.h"

/* The Makefile passes it from git describe as -DLOADER_VERSION=... */
#ifndef LOADER_VERSION
#define LOADER_VERSION		"unknown"
#endif

/* The Makefile passes the name of the img that it builds as -DLOADER_IMAGE=... (shown on the title line of the
 * screen) */
#ifndef LOADER_IMAGE
#define LOADER_IMAGE		"unknown"
#endif

/* The image mark "#VARIANT:<AARCH> <RASPPI>" (placed in the img; gantry checks it before it writes the img to the SD
 * card) */
#define VARIANT_STRING(x)	#x
#define VARIANT_VALUE(x)	VARIANT_STRING (x)
#define VARIANT_MARK		VARIANT_PREFIX VARIANT_VALUE (AARCH) " " VARIANT_VALUE (RASPPI)

#endif
