#!/bin/bash
#
# run-test.sh - The standard test of gantry and the bootloader (bash of MSYS2)
#
#   ./test/run-test.sh PORT XFERBAUD [MONITORSECS]
#   NORESET=1 ./test/run-test.sh ...  sends to the waiting bootloader without a reset (one that was started as a kernel)
#
# See test/README.md.
#
# Copyright (c) 2026 the Gantry authors
# SPDX-License-Identifier: MIT
#
set -u
cd "$(dirname "$0")/.." || exit 2
. test/common.sh

if [ $# -lt 2 ]; then
	echo "Usage: $0 PORT XFERBAUD [MONITORSECS]"
	exit 2
fi
PORT=$1
XFERBAUD=$2
MONITORSECS=${3:-3}
# The test application to send. For a Pi 4, TEST_HEX=test/gantry-test-rpi4-64.hex (test/README.md)
HEX=${TEST_HEX:-test/gantry-test-rpi3-64.hex}

prepare_gantry

# Check the start line of the test application in $1, the output of gantry. The 64-bit build must start at 0x80000, in
# EL2, with M, C and I (0x1005) of SCTLR 0 (the bootloader sets back the value it received from the firmware). For the
# 32-bit build (started at 0x8000), only check that the line is there
check_start ()
{
	local Line
	Line=$(printf '%s\n' "$1" | grep -a 'gantry-test: started at ' | head -n 1)
	case $Line in
	*'started at 0x80000, EL2, SCTLR 0x'*)
		local Sctlr=${Line#*SCTLR }
		Sctlr=${Sctlr%%,*}
		(( (Sctlr & 0x1005) == 0 ))
		;;
	*'started at 0x8000, '*)
		return 0
		;;
	*)
		return 1
		;;
	esac
}

# Reset the Pi with DTR and send. The output of gantry (standard output and standard error) decides whether the test
# passes. With NORESET=1, send to the waiting bootloader (a reset would start the one on the SD card, so a bootloader
# that was started as a kernel could not be tested). At the end, the test application is running
RESET=(--reset)
NOTE=
if [ "${NORESET:-}" = 1 ]; then
	RESET=()
	NOTE="; no reset"
fi

LOG=build/test/last.log
rm -f "$LOG"
START=$(date +%s.%N)
# The bootloader and the test application use the default start speed (config.mk; the default of --bootbaud)
OUT=$("$GANTRY" "$PORT" "$HEX" --xferbaud:"$XFERBAUD" --monitor:"$MONITORSECS" "${RESET[@]}" 2>&1)
CODE=$?
END=$(date +%s.%N)
printf '%s\n' "$OUT" > "$LOG"

# The lines of the output of gantry, also split where a line is written again (CR)
LINES_OUT=$(printf '%s\n' "$OUT" | tr '\r' '\n')
printf '%s\n' "$LINES_OUT" | grep -av '^ *$' | grep -av '^Uploading .*\.\.\. [1-9]'
echo "---"
printf '%s\n' "$LINES_OUT" | grep -a '^Loaded' || echo "Loaded: (no report)"
awk -v s="$START" -v e="$END" -v w="$MONITORSECS" \
	'BEGIN { printf "Total %.2f s (including %d s of monitoring)\n", e - s, w }'

RESULT=0

# Make the test fail. $1 is the reason
fail ()
{
	echo "$1"
	RESULT=1
}

# Make the test fail if no line of the output matches the regular expression $1. $2 is the reason
need_line ()
{
	printf '%s\n' "$LINES_OUT" | grep -aq "$1" || fail "$2"
}

[ $CODE -eq 0 ] || fail "gantry exit code $CODE"
# The transfer speed is in "Switched to" of gantry (not there if it stays at the default of --bootbaud), and the result
# is in "Loaded" of the log of the bootloader
[ "$XFERBAUD" = "$BOOTBAUD_DEFAULT" ] || need_line "^Switched to $XFERBAUD baud\$" "not switched to $XFERBAUD baud"
need_line '^Loaded .*[0-9] bytes' 'no "Loaded"'
need_line 'gantry-test: data ok' 'no "data ok"'
need_line 'gantry-test: tick 1$' 'no "tick 1"'
check_start "$OUT" || fail "start line not as expected"

echo "==="
if [ $RESULT -eq 0 ]; then
	echo "PASS ($PORT, $XFERBAUD baud$NOTE)"
	exit 0
fi

echo "FAIL ($PORT, $XFERBAUD baud$NOTE)"
exit 1
