/*
 * path.h - File paths and names ('/' and '\\' are both separators)
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef PATH_H
#define PATH_H

/* The length of the folder part of pPath (up to the last separator; 0 if there is none). The file name follows it */
unsigned path_folder_length (const char *pPath);

/* 1 if the first nLength characters of two names (or fewer, if they end earlier) are the same. Letters are not
 * case-sensitive (the same as names in FAT) */
int path_same_start (const char *pName1, const char *pName2, unsigned nLength);

#endif
