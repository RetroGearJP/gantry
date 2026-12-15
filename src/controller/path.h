/*
 * path.h - File paths (on both the PC and the SD card, '/' and '\\' are both separators)
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef PATH_H
#define PATH_H

#include <stddef.h>

#define PATH_SEPARATORS		"/\\"

/* 1 if it is a separator character */
int path_is_separator (char c);

/* The file name part of a path (after the last separator). Empty if there is none */
const char *path_name_part (const char *pPath);

/* Join pFolder and pName with a separator in pBuffer (none is added if pFolder ends with one). Returns 0 on success,
 * or -1 if it does not fit */
int path_join (char *pBuffer, size_t ulSize, const char *pFolder, const char *pName);

#endif
