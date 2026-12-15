#!/bin/bash
#
# run-all.sh - Runs all the tests (bash of MSYS2)
#
#   ./test/run-all.sh PORT                       everything
#   ./test/run-all.sh PORT --quick GROUP,GROUP   the selected groups, and run-test.sh at 1500000
#   ./test/run-all.sh --groups                   the names of the groups of each test
#   NORESET=1 ./test/run-all.sh ...              without a reset (tests a bootloader that was started as a kernel)
#   BASE=0x8000 ./test/run-all.sh ...            -Base of proto-test.ps1 (for the 32-bit images)
#   TEST_HEX=<hex or img> ./test/run-all.sh ...  the test application to send (run-test.sh and run-sd-test.sh)
#
# See test/README.md.
#
# Copyright (c) 2026 the Gantry authors
# SPDX-License-Identifier: MIT
#
set -u
cd "$(dirname "$0")/.." || exit 2
. test/common.sh

prepare_gantry
PROTO=(powershell.exe -NoProfile -ExecutionPolicy Bypass -File test/proto-test.ps1)
MONITOR=(powershell.exe -NoProfile -ExecutionPolicy Bypass -File test/monitor-test.ps1)

HOST_GROUPS=$(./test/run-host-test.sh --groups)
SD_GROUPS=$(./test/run-sd-test.sh --groups)
PROTO_GROUPS=$("${PROTO[@]}" -ListGroups | tr -d '\r')
MONITOR_GROUPS=monitor	# monitor-test.ps1 has no groups of its own: the name selects all of it

if [ "${1:-}" = --groups ]; then
	echo "run-host-test.sh: $HOST_GROUPS"
	echo "run-sd-test.sh:   $SD_GROUPS"
	echo "proto-test.ps1:   $PROTO_GROUPS"
	echo "monitor-test.ps1: $MONITOR_GROUPS"
	exit 0
fi

if [ $# -ne 1 ] && { [ $# -ne 3 ] || [ "$2" != --quick ]; }; then
	echo "Usage: $0 PORT [--quick GROUP,GROUP...]"
	echo "       $0 --groups"
	exit 2
fi
PORT=$1
QUICK=${3:-}
RESET=1
[ "${NORESET:-}" = 1 ] && RESET=

IFS=, read -r -a NAMES <<< "$QUICK"
for NAME in "${NAMES[@]}"; do
	if ! has_name "$HOST_GROUPS $SD_GROUPS $PROTO_GROUPS $MONITOR_GROUPS" "$NAME"; then
		echo "Unknown group: $NAME (see $0 --groups)"
		exit 2
	fi
done

# Write those of the names in $1 (separated by spaces) that were selected with --quick, separated by commas
pick ()
{
	local Name Out=
	for Name in "${NAMES[@]}"; do
		has_name "$1" "$Name" && Out=${Out:+$Out,}$Name
	done
	echo "$Out"
}

SUMMARY=()
RESULT=0

# One test: its name, and the command. Adds the exit code and the time to SUMMARY
step ()
{
	local Name=$1
	shift
	echo
	echo "##### $Name"
	local Start End Code
	Start=$(date +%s.%N)
	"$@"
	Code=$?
	End=$(date +%s.%N)
	local Mark=PASS
	[ $Code -eq 0 ] || { Mark=FAIL; RESULT=1; }
	SUMMARY+=("$(awk -v n="$Name" -v m="$Mark" -v s="$Start" -v e="$End" \
		'BEGIN { printf "%-4s %6.1f s  %s", m, e - s, n }')")
}

# A test that has groups: the script, the selected groups (with --quick; if there are none, it is not run), and the
# arguments of the script
group_step ()
{
	local Script=$1 Only=$2
	shift 2
	if [ -z "$QUICK" ]; then
		step "$Script" "./test/$Script" "$@"
	elif [ -n "$Only" ]; then
		step "$Script ($Only)" env ONLY="$Only" "./test/$Script" "$@"
	fi
}

# Start the bootloader on the SD card before the items are run (it waits at the start speed)
reset_loader ()
{
	"$GANTRY" "$PORT" --reset --sdinfo
}

# Run proto-test.ps1. $1 is the selected groups (all if it is empty)
proto ()
{
	local Args=(-Port "$PORT")
	[ -n "${BASE:-}" ] && Args+=(-Base "$BASE")
	[ -n "$1" ] && Args+=(-Only "$1")
	"${PROTO[@]}" "${Args[@]}"
}

# Run monitor-test.ps1 (with --quick, only if it was selected). The test application must be running
monitor_step ()
{
	if [ -z "$QUICK" ] || [ -n "$MONITOR_ONLY" ]; then
		step "monitor-test.ps1" "${MONITOR[@]}" -Port "$PORT"
	fi
}

# With --quick, run only the selected groups (and run-test.sh only at 1500000)
HOST_ONLY=$(pick "$HOST_GROUPS")
SD_ONLY=$(pick "$SD_GROUPS")
PROTO_ONLY=$(pick "$PROTO_GROUPS")
MONITOR_ONLY=$(pick "$MONITOR_GROUPS")

START=$(date +%s.%N)

group_step run-host-test.sh "$HOST_ONLY"

if [ -z "$QUICK" ] || [ -n "$PROTO_ONLY" ]; then
	[ -n "$RESET" ] && step "reset" reset_loader
	step "proto-test.ps1${PROTO_ONLY:+ ($PROTO_ONLY)}" proto "$PROTO_ONLY"
fi

# run-test.sh, and the group fast at the end of run-sd-test.sh, send and start the test application, so the bootloader
# stops. Without a reset, run-sd-test.sh is run first, and run-test.sh only if the group fast is not run
if [ -n "$RESET" ]; then
	step "run-test.sh 1500000" ./test/run-test.sh "$PORT" 1500000
	monitor_step
	# Also check sending at the start speed (without switching)
	[ -z "$QUICK" ] && step "run-test.sh $BOOTBAUD_DEFAULT" ./test/run-test.sh "$PORT" "$BOOTBAUD_DEFAULT"
fi
group_step run-sd-test.sh "$SD_ONLY" "$PORT"
if [ -z "$RESET" ] && [ -n "$QUICK" ] && ! has_name "${SD_ONLY//,/ }" fast; then
	step "run-test.sh 1500000 (no reset)" ./test/run-test.sh "$PORT" 1500000
fi
[ -z "$RESET" ] && monitor_step

END=$(date +%s.%N)

echo
echo "##### summary"
printf '%s\n' "${SUMMARY[@]}"
awk -v s="$START" -v e="$END" 'BEGIN { printf "total %.1f s\n", e - s }'
NOTE=${QUICK:+; quick $QUICK}
[ -n "$RESET" ] || NOTE="$NOTE; no reset"
if [ $RESULT -eq 0 ]; then
	echo "PASS ($PORT$NOTE)"
	exit 0
fi
echo "FAIL ($PORT$NOTE)"
exit 1
