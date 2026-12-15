/*
 * records.h - The form to send: a sequence of binary records
 *
 * A record is '=' followed by the bytes of an Intel HEX record as they are (length, address (2), type, data, checksum;
 * ":LLAAAATTDD...CC"). The size told to the bootloader with 'Z' and the progress ("Uploading ... N%") count the bytes
 * in this form.
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#ifndef RECORDS_H
#define RECORDS_H

#include <stddef.h>

#define RECORDS_DATA_MAX	16		/* maximum data length in the data records that are made (the same as objcopy) */

/* The form to send. Start with an empty one (all 0), append to it, and end with records_finish () */
typedef struct
{
	unsigned char	*pData;
	size_t			ulSize;
	size_t			ulAllocated;
	int				bFailed;		/* there was no memory to append (records_finish () makes it an error) */
	unsigned		nCount;			/* number of records */
	unsigned long	ulDataBytes;	/* number of data bytes in the data records (type 00) */
	unsigned long	ulCRC32;		/* CRC-32 of the whole (stored by records_finish (); compared with the value of
									 * "#EOF:ok") */
}
TRecords;

/* One record (the data points into the original bytes) */
typedef struct
{
	unsigned			nType;		/* RECORD_* (protocol.h) */
	unsigned			nAddress;
	unsigned			nLength;	/* length of the data */
	const unsigned char	*pData;
}
TRecord;

/* Split the bytes of a record (from the length on, without '=' or ':') into its parts */
TRecord records_parse (const unsigned char *pBytes);

/* Store the record at *pulOffset (0 at first) in pRecord and move on to the next. Returns 1 if there is one, 0 at
 * the end */
int records_next (const TRecords *pRecords, size_t *pulOffset, TRecord *pRecord);

/* Append one record */
void records_add (TRecords *pRecords, const TRecord *pRecord);

/*
 * Append the long data record pRecord, split into records of RECORDS_DATA_MAX bytes. The bootloader does not read the
 * UART while it handles a record, so this keeps the receive FIFO from overflowing while it handles a long one.
 * nBaseType and nBase are the current extended address record (type and value; RECORD_LINEAR and 0 if there is none).
 * For a part beyond a 64 KB boundary, an extended address record for the next 64 KB is put before it and the current
 * one is put back after it, because the bootloader writes on past the boundary (at the end of 4 GB or 1 MB, where that
 * cannot be expressed, the record is appended without splitting)
 */
void records_add_split (TRecords *pRecords, const TRecord *pRecord, unsigned nBaseType, unsigned nBase);

/* Call it after everything has been appended. Returns 0 on success; if there was no memory to append, prints that
 * and returns -1 (and leaves pRecords empty) */
int records_finish (TRecords *pRecords);

/*
 * Turn binary data (ulSize bytes from pData, at least 1; the contents of a file to write on the SD card, or a
 * kernel*.img) into the form to send, placed without gaps from the address ulBase (the same form as 'P' of the SD
 * card). Data records have RECORDS_DATA_MAX bytes each, an extended linear address record (04) is put at every 64 KB,
 * and an end-of-file record at the end (there is no start address record). Returns 0 on success, or prints the error
 * and returns -1
 */
int records_from_binary (TRecords *pRecords, const unsigned char *pData, size_t ulSize, unsigned long ulBase);

/* Discard the records and leave it empty */
void records_free (TRecords *pRecords);

#endif
