#!/bin/bash
#
# make-bad-hex.sh - Makes a hex file that the bootloader rejects during the transfer (bash of MSYS2)
#
#   ./test/make-bad-hex.sh IN.hex OUT.hex
#
# At about 20% of the lines of IN.hex, it adds a data record of 16 bytes for the address 0x1000, which is below the
# kernel (with records before it that set the upper part of the address to 0, and a record after it that sets the upper
# part back). Every record has the right form, so the file passes the checks of gantry, and the bootloader answers
# "#ERR:address 0x1000" when it receives that record. Use it to check that gantry stops when an error occurs during the
# transfer, and that the bootloader can then start again (test/README.md).
#
# Copyright (c) 2026 the Gantry authors
# SPDX-License-Identifier: MIT
#
set -u

if [ $# -ne 2 ]; then
	echo "Usage: $0 IN.hex OUT.hex"
	exit 2
fi

awk -v nLines="$(grep -c . "$1")" '
	BEGIN { nAt = int (nLines / 5); sBase = "" }
	{ sub (/\r$/, "") }
	/^:02000002/ || /^:02000004/ { sBase = $0 }
	{ print }
	NR == nAt {
		print ":020000040000FA"	# set the upper 16 bits of the address to 0
		print ":020000020000FC"	# set the segment address to 0
		print ":1010000000000000000000000000000000000000E0"	# 16 bytes for 0x1000
		if (sBase != "")
		{
			print sBase			# set the upper part of the address back
		}
	}
' "$1" > "$2" || exit 1

echo "$2: a record for 0x1000 after line $(( $(grep -c . "$1") / 5 ))"
