/*
 * hexfile.h - Reads a kernel file (Intel HEX or kernel*.img) and turns it into the form to send (records.h)
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef HEXFILE_H
#define HEXFILE_H

#include "records.h"

/*
 * Read pFileName and make the form to send in pRecords (call records_free () later). Returns 0 on success, or prints
 * the error and returns -1 (and leaves pRecords empty).
 *
 * It checks the form of each line (':', hex digits in upper or lower case, and a length field that matches the number
 * of bytes), the checksum, the record type (00 to 05) and the length for each type, that the end-of-file record is the
 * last one, that there are data records, and that the address in a start address record (03, 05), if any, is inside the
 * data. The bootloader checks all of this too, but this way an error is found before the reset. Long data records are
 * split into short ones (records_add_split ()).
 *
 * If the name ends with ".img" (not case-sensitive), the file is read as a binary kernel and placed from the address
 * where the firmware loads a kernel of that name (kernels.h, records_from_binary ()). It is an error if the name is not
 * in the table of kernels.h, if the file is empty, or if it is compressed with gzip
 */
int hex_load (TRecords *pRecords, const char *pFileName);

#endif
