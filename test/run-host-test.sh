#!/bin/bash
#
# run-host-test.sh - Tests gantry on the PC only (without a Pi; bash of MSYS2)
#
#   ./test/run-host-test.sh [--update]
#   ONLY=GROUP,GROUP ./test/run-host-test.sh   only the selected groups (--groups prints their names)
#   FORCE=1 ./test/run-host-test.sh            run it even if nothing has changed since it last passed
#
# See test/README.md.
#
# Copyright (c) 2026 the Gantry authors
# SPDX-License-Identifier: MIT
#
set -u
cd "$(dirname "$0")/.." || exit 2
. test/common.sh

TEST_GROUPS="usage args baudscan removed hex img sd pass"
EXPECTED=test/host-expected.txt
LAST=build/test/host-last.txt
RUN_ARGS=()
start_groups "$@"

UPDATE=${1:-}
check_update "$UPDATE"

# A port that does not exist (a file that is not in the temporary folder). gantry stops with "Cannot open no-port" when
# it tries to open it, so a case that gets that far has passed all the checks of the arguments and the files
PORT=no-port

prepare_gantry

# If everything that decides the result (the source of gantry, this test and its expected output, the PC) is the same as
# when all cases last passed, the test is not run. The source is used, because the executable file of gantry has a new
# date and time in it each time it is built
PASSED=build/test/host-passed.txt
STAMP=$( { hostname; cat src/controller/Makefile src/controller/*.c src/controller/*.h src/common/* config.mk \
	test/run-host-test.sh test/common.sh "$EXPECTED"; } | md5sum | cut -d' ' -f1)
if [ -z "$UPDATE" ] && [ "${FORCE:-}" != 1 ] && [ -f "$PASSED" ] && [ "$(cat "$PASSED")" = "$STAMP" ]; then
	echo "PASS (gantry without the Pi$(only_note); not run: unchanged since the last pass, FORCE=1 runs it)"
	exit 0
fi

# Keep MSYS2 from changing the paths on the SD card to Windows paths
export MSYS_NO_PATHCONV=1

make_work

# One line of Intel HEX. The argument is the length, address, type and data in hex (the checksum is added here)
rec ()
{
	local Body=$1
	local Sum=0 i
	for ((i = 0; i < ${#Body}; i += 2)); do
		Sum=$(( Sum + 16#${Body:i:2} ))
	done
	printf ':%s%02X\n' "$Body" $(( (256 - Sum % 256) % 256 ))
}

DATA=10000000000102030405060708090A0B0C0D0E0F	# 16 bytes from 0x80000 (with the extended address below)
{
	rec 020000040008
	rec $DATA
	rec 00000001
} > "$WORK/good.hex"
{
	rec 020000040008
	echo ':10000000000102030405060708090A0B0C0D0E0F00'	# the right checksum is 0x78
	rec 00000001
} > "$WORK/checksum.hex"
{
	rec 020000040008
	echo ':10000000000102030405060708090G0B0C0D0E0F78'
	rec 00000001
} > "$WORK/digit.hex"
{
	rec 020000040008
	echo ':00000001'
} > "$WORK/short.hex"
{
	rec 020000040008
	rec 0F000000000102030405060708090A0B0C0D0E0F		# the length field is 15, but there are 16 bytes of data
	rec 00000001
} > "$WORK/length.hex"
{
	rec 020000040008
	rec $DATA
	rec 00000006
	rec 00000001
} > "$WORK/type.hex"
{
	rec 03000004000800									# type 04 has the length 2 (this is 3)
	rec $DATA
	rec 00000001
} > "$WORK/typelength.hex"
{
	rec 020000040008
	rec $DATA
	rec 00000001
	rec $DATA
} > "$WORK/aftereof.hex"
{
	rec 020000040008
	rec $DATA
} > "$WORK/noeof.hex"
{
	rec 020000040008
	rec 00000001
} > "$WORK/nodata.hex"
{
	rec 020000040008
	rec $DATA
	rec 0400000500090000								# start address 0x90000 (the data is at 0x80000 to 0x8000F)
	rec 00000001
} > "$WORK/entry.hex"
: > "$WORK/empty.hex"

# LOCAL for --sdput. The ready mark and the image mark decide whether it can be written to a kernel*.img
# (src/controller/sdput.c)
echo 'gantry host test text' > "$WORK/t.txt"
printf 'fake loader #READY:3 test\0#VARIANT:64 3\0' > "$WORK/fake8.img"
printf 'old loader #READY:2 test\0' > "$WORK/old.img"
printf 'new loader #READY:9 test\0#VARIANT:64 9\0' > "$WORK/other.img"

# LOCAL for --sdput of a folder (empty files are skipped with a warning; each kernel*.img for the root folder is
# checked)
mkdir -p "$WORK/tree/sub" "$WORK/ktree" "$WORK/tmptree"
echo 'a' > "$WORK/tree/a.txt"
echo 'b' > "$WORK/tree/sub/b.txt"
: > "$WORK/tree/zero.txt"
cp "$WORK/t.txt" "$WORK/ktree/kernel7.img"
cp "$WORK/t.txt" "$WORK/tmptree/GANTRY.TMP"

# kernel*.img files to send directly (the name decides the load address; only the gzip mark, 1F 8B, is
# checked in the contents)
mkdir -p "$WORK/img" "$WORK/empty" "$WORK/gzip" "$WORK/notgzip"
printf 'kernel image' > "$WORK/img/kernel8.img"
printf 'kernel image' > "$WORK/img/KERNEL7L.IMG"
printf 'kernel image' > "$WORK/img/kernel8-32.img"
printf 'kernel image' > "$WORK/img/app.img"
: > "$WORK/empty/kernel7.img"
printf 'kernel image' | gzip -9 -n > "$WORK/gzip/kernel8.img"
printf '\037\213' > "$WORK/gzip/kernel7.img"				# only the two fixed bytes
printf '\037kernel image' > "$WORK/notgzip/kernel8.img"	# only the first of them

# Replace the values that differ from run to run or from PC to PC with fixed text (the reason why the port cannot be
# opened depends on the OS, and the list of ports on the PC)
normalize ()
{
	tr '\r' '\n' \
	| grep -av '^ *$' \
	| sed -E \
		-e 's/^(gantry: Cannot open no-port): .*/\1/' \
		-e 's/^gantry: (Serial ports on this PC: .*|No (USB )?serial ports on this PC .*)$/gantry: (ports on this PC)/'
}

# Keep only the first line
first_line ()
{
	tr -d '\r' | head -n 1
}

LONG=$(printf 'x%.0s' $(seq 1 256))

{
	if group usage; then
		# Compare only the first line, so that the expected output need not change with every change to the usage text
		FILTER=first_line run "no arguments"
	fi

	if group args; then
		# The form of the arguments
		run "no port" --reset
		run "nothing to do" "$PORT"
		run "too many parameters" "$PORT" good.hex good.hex
		run "invalid parameter" "$PORT" -x
		run "flag with a value" "$PORT" good.hex --force:1
		run "number missing" "$PORT" good.hex --bootbaud
		run "number not a number" "$PORT" good.hex --xferbaud:abc
		run "number empty" "$PORT" good.hex --xferbaud:
		run "number 0" "$PORT" good.hex --xferbaud:0
		# Unlike --bootbaud, an --xferbaud that is not more than 1.25 times as fast is accepted with a warning (a break
		# cannot bring the bootloader back from a slow speed, so --reset is needed after SD card operations and after
		# stopping in the middle)
		run "xferbaud: slower than --bootbaud, warning" "$PORT" good.hex --xferbaud:57600
		run "xferbaud: 1.25 times --bootbaud, warning" "$PORT" good.hex --xferbaud:144000
		run "xferbaud: other --bootbaud, warning" "$PORT" --sdinfo --bootbaud:9600 --xferbaud:12000
		run "monitor 0" "$PORT" --reset --monitor:0
		run "monitor over the limit" "$PORT" --reset --monitor:4294967296
		# The value of --reset is dtr or rts (not case-sensitive), or left out
		run "reset: invalid value" "$PORT" good.hex --reset:200
		run "reset: empty value" "$PORT" good.hex --reset:
		run "reset: dtr" "$PORT" good.hex --reset:dtr
		run "reset: rts" "$PORT" good.hex --reset:rts
		run "reset: upper case, without a kernel" "$PORT" --RESET:RTS
	fi

	if group baudscan; then
		# --baudscan cannot be used together with a kernel, SD card operations, --monitor or --xferbaud
		run "baudscan: with a kernel" "$PORT" good.hex --baudscan
		run "baudscan: with an SD card operation" "$PORT" --baudscan --sdinfo
		run "baudscan: with --monitor" "$PORT" --baudscan --monitor:2
		run "baudscan: with --xferbaud" "$PORT" --baudscan --xferbaud:921600
		run "baudscan: with a value" "$PORT" --baudscan:1
		run "baudscan: --bootbaud too fast" "$PORT" --baudscan --bootbaud:2400000
		run "baudscan: port" "$PORT" --baudscan
	fi

	if group removed; then
		# Options that were removed (--reboot:REBOOT is what the original Rules.mk of Circle passes)
		for Option in --baud:115200 --xfer:921600 --flashbaud:921600 --userbaud:115200 --appbaud:115200 \
		              --godelay:100 --rebootdelay:100 --packetsize:64 --watch --nocheck --log:x.log \
		              --reboot --reboot:REBOOT --sdreboot --before:reset --before:reboot --after:reset \
		              --after:reboot; do
			run "removed: $Option" "$PORT" good.hex "$Option"
		done
		run "removed: --help" --help
		run "removed: -h" -h
	fi

	if group hex; then
		# Hex files (everything is checked before anything is sent to the Pi)
		run "hex: missing" "$PORT" none.hex
		run "hex: empty" "$PORT" empty.hex
		run "hex: checksum" "$PORT" checksum.hex
		run "hex: digit" "$PORT" digit.hex
		run "hex: too short" "$PORT" short.hex
		run "hex: length field" "$PORT" length.hex
		run "hex: unknown type" "$PORT" type.hex
		run "hex: length of the type" "$PORT" typelength.hex
		run "hex: record after EOF" "$PORT" aftereof.hex
		run "hex: no EOF" "$PORT" noeof.hex
		run "hex: no data" "$PORT" nodata.hex
		run "hex: start outside the data" "$PORT" entry.hex
	fi

	if group img; then
		# Sending a kernel*.img directly (the load address is known only for the names in the table in
		# src/common/images.h)
		run "img: missing" "$PORT" img/kernel.img
		run "img: empty" "$PORT" empty/kernel7.img
		run "img: gzip" "$PORT" gzip/kernel8.img
		run "img: gzip, two bytes" "$PORT" gzip/kernel7.img
		run "img: not a kernel name" "$PORT" img/app.img
		run "img: with SD card operations" "$PORT" img/kernel8.img --sdinfo
	fi

	if group sd; then
		# The arguments of the SD card operations
		run "sd: with a hex file" "$PORT" good.hex --sdinfo
		run "sd: --sdget without a value" "$PORT" --sdget
		run "sd: --sdget of a folder without LOCAL" "$PORT" --sdget:/gst/
		run "sd: --sdput without =" "$PORT" --sdput:t.txt
		run "sd: --sdmv without =" "$PORT" --sdmv:/a.txt
		run "sd: path too long" "$PORT" --sdget:"/$LONG"
		run "sd: put ends with a separator" "$PORT" --sdput:t.txt=/gst/
		run "sd: put with dot in the path" "$PORT" --sdput:t.txt=/gst/../t.txt
		run "sd: put to the name of the temporary file" "$PORT" --sdput:t.txt=/gst/gantry.tmp
		# FatFs ignores "." and spaces at the end of a name, so they could get around the protection of the boot files
		run "sd: put, name ends with a dot" "$PORT" --sdput:t.txt=/kernel8.img.
		run "sd: put, name ends with a space" "$PORT" "--sdput:t.txt=/kernel8.img "
		run "sd: put, folder name ends with a dot" "$PORT" --sdput:t.txt=/gst./t.txt
		run "sd: put, short name of a kernel" "$PORT" --sdput:t.txt=/KERNEL~1.IMG
		run "sd: put, short name with a hash" "$PORT" --sdput:t.txt=/ke1a2b~1.img
		run "sd: delete, name ends with a dot" "$PORT" --sddel:/kernel8.img.
		run "sd: delete, name ends with a space and a separator" "$PORT" "--sddel:/kernel8.img /"
		run "sd: delete with dots in the path" "$PORT" --sddel:/gst/../kernel8.img
		run "sd: rename, old name ends with a dot" "$PORT" --sdmv:/config.txt.=/a.txt
		run "sd: rename, new name ends with a dot" "$PORT" --sdmv:/a.txt=/config.txt.
		run "sd: make folder, name ends with a dot" "$PORT" --sdmkdir:/gst.
		run "sd: put a missing file" "$PORT" --sdput:none.bin=/gst/none.bin
		# kernel*.img in the root folder (only a Gantry bootloader that matches the name is written, unless --force is
		# given)
		run "sd: kernel, not a bootloader" "$PORT" --sdput:t.txt=/kernel7.img
		run "sd: kernel, other variant" "$PORT" --sdput:fake8.img=/kernel7.img
		run "sd: kernel, unknown variant" "$PORT" --sdput:other.img=/kernel8.img
		run "sd: kernel, no variant mark" "$PORT" --sdput:old.img=/kernel8.img
		run "sd: kernel, unknown name" "$PORT" --sdput:fake8.img=/kernel9.img
		run "sd: kernel, name without a bootloader" "$PORT" --sdput:fake8.img=/kernel7l.img
		run "sd: kernel, kernel8-32.img" "$PORT" --sdput:fake8.img=/kernel8-32.img
		run "sd: folder with dot in the path" "$PORT" --sdput:tree=/gst/../tree
		run "sd: folder with a root kernel, not a bootloader" "$PORT" --sdput:ktree=/
		# --sdsync (LOCAL must be a folder on the PC; the root folder is refused even with --force)
		run "sd: --sdsync without =" "$PORT" --sdsync:tree
		run "sd: sync a file" "$PORT" --sdsync:t.txt=/gst/t.txt
		run "sd: sync the root" "$PORT" --sdsync:tree=/
		run "sd: sync the root with --force" "$PORT" --sdsync:tree=// --force
		run "sd: sync with dot in the path" "$PORT" --sdsync:tree=/gst/../tree
		run "sd: sync a folder with the name of the temporary file" "$PORT" --sdsync:tmptree=/gst
	fi

	if group pass; then
		# Cases that pass all the checks (they get as far as opening the port)
		run "pass: hex" "$PORT" good.hex
		run "pass: img in a folder" "$PORT" img/kernel8.img --reset
		run "pass: img, upper case name" "$PORT" img/KERNEL7L.IMG
		run "pass: img, kernel8-32.img" "$PORT" img/kernel8-32.img
		run "pass: img, first byte of gzip only" "$PORT" notgzip/kernel8.img
		run "pass: hex and options in other case" "$PORT" good.hex --Reset --XferBaud:921600 --monitor:1
		run "pass: xferbaud just above 1.25 times" "$PORT" good.hex --xferbaud:144001
		run "pass: xferbaud same as --bootbaud" "$PORT" good.hex --bootbaud:57600 --xferbaud:57600
		run "pass: --reset" "$PORT" good.hex --RESET --xferbaud:921600
		run "pass: --reset only" "$PORT" --reset
		run "pass: --reset and --monitor" "$PORT" --reset --monitor
		run "pass: sd operations" "$PORT" --sdinfo --sdls --sdput:t.txt=/gst/t.txt
		run "pass: sd operations and --monitor" "$PORT" --sdinfo --monitor
		run "pass: baudscan and --reset" "$PORT" --baudscan --reset
		run "pass: folder names that end with a separator" "$PORT" --sdmkdir:/gst/ --sdmv:/gst/=/gst2/ --sddel:gst2/
		run "pass: kernel, right variant" "$PORT" --sdput:fake8.img=/KERNEL8.IMG
		run "pass: kernel with --force" "$PORT" --sdput:t.txt=/kernel7.img --force
		run "pass: folder" "$PORT" --sdput:tree=/gst/tree
		run "pass: sync" "$PORT" --sdsync:tree=/gst/tree
	fi
} > "$LAST"

if compare_output "gantry without the Pi" "$UPDATE"; then
	[ -n "${ONLY:-}" ] || echo "$STAMP" > "$PASSED"
	exit 0
fi

rm -f "$PASSED"
exit 1
