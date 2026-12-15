#!/bin/bash
#
# run-sd-test.sh - Tests the SD card operations of gantry (bash of MSYS2)
#
#   ./test/run-sd-test.sh PORT [XFERBAUD [--update]]
#   NORESET=1 ./test/run-sd-test.sh ...         without a reset (tests a bootloader that was started as a kernel)
#   ONLY=GROUP,GROUP ./test/run-sd-test.sh ...  only the selected groups (--groups prints their names)
#
# See test/README.md.
#
# Copyright (c) 2026 the Gantry authors
# SPDX-License-Identifier: MIT
#
set -u
cd "$(dirname "$0")/.." || exit 2
. test/common.sh

TEST_GROUPS="put ls get tree verbose mv mkdir del screenshot fast"
EXPECTED=test/sd-expected.txt
LAST=build/test/sd-last.txt
start_groups "$@"

if [ $# -lt 1 ]; then
	echo "Usage: $0 PORT [XFERBAUD [--update]]"
	exit 2
fi
PORT=$1
XFERBAUD=${2:-1500000}
UPDATE=${3:-}
check_update "$UPDATE"
RUN_ARGS=("$PORT" --xferbaud:"$XFERBAUD")
RESET=(--reset)
[ "${NORESET:-}" = 1 ] && RESET=()

# The test folder on the SD card (an 8.3 name; it is in the root folder, so the test does not depend on other folders)
DIR=/gst

prepare_gantry

# Keep MSYS2 from changing the paths on the SD card to Windows paths
export MSYS_NO_PATHCONV=1

make_work

# Files on the PC with fixed contents (so that the CRCs do not differ from run to run)
yes 'gantry sd test 0123456789' | head -c 70000 > "$WORK/a.bin"
yes 'second version abcdefghijklmnop' | head -c 90000 > "$WORK/a2.bin"
echo 'gantry sd test text' > "$WORK/t.txt"
cp "$WORK/t.txt" "$WORK/t0.txt"
echo 'gantry sd test TEXT' > "$WORK/t1.txt"		# the same size as t.txt, with different contents

# For --sdput of a folder (nested folders, an empty folder, and an empty file that is skipped)
mkdir -p "$WORK/tree/sub/deep" "$WORK/tree/none"
cp "$WORK/t.txt" "$WORK/tree/t.txt"
cp "$WORK/a.bin" "$WORK/tree/sub/a.bin"
echo 'deep file' > "$WORK/tree/sub/deep/d.txt"
: > "$WORK/tree/zero.txt"
mkdir -p "$WORK/void"		# to delete everything in a folder on the SD card with --sdsync
# The order in which to delete what an earlier test left when it stopped (contents first; for the state before --sdsync
# and the state after it)
LEFT_FILES="tree/sub/deep/d.txt tree/sub/deep tree/sub/a.bin tree/sub tree/t.txt tree/new.txt tree/zero.txt
	tree/none tree a.bin u.txt t.txt v.txt x.tmp GANTRY.TMP e d"

# Replace the values that differ from run to run (times, dates, free space, version, what is on the screen), and those
# that depend on the SD card, the screen and the Pi (FAT type, clusters, sizes, width and height of the screen, the
# board line of --sdinfo), with fixed text. The line about switching to the transfer speed is removed, because it
# depends on the speed of the test (if switching fails, "Warning: ...; transferring at ... instead" appears and the
# output does not match).
# "Loader started" from the log of the bootloader, and "Warning: the Pi reports ..." from the power state, are removed,
# because they reach only the first gantry that connects after the start (with a bootloader that was started as a
# kernel, that can be an earlier test)
normalize ()
{
	tr '\r' '\n' \
	| grep -av '^ *$' \
	| grep -av "^Switched to $XFERBAUD baud\$" \
	| grep -av '\.\.\. [0-9]*%$' \
	| grep -av '^Waiting for device' \
	| grep -av '^Resetting device' \
	| grep -av '^Loader started$' \
	| grep -av '^Warning: the Pi reports ' \
	| sed -E \
		-e 's/in [0-9]+\.[0-9]+ s/in N.NN s/g' \
		-e 's/about [0-9]+ (s|min)/about N \1/g' \
		-e 's/[0-9]{8}-[0-9]{6}/YYYYMMDD-HHMMSS/g' \
		-e 's/Bootloader v[^ ]+/Bootloader vX/' \
		-e 's/^Raspberry Pi .*/Raspberry Pi (board)/' \
		-e 's/^SD card: FAT[0-9]+, cluster [0-9]+ (KB|bytes), /SD card: FATn, cluster N, /' \
		-e 's/^(SD card: .*) [0-9]+ MB free of [0-9]+ MB$/\1 N MB free of N MB/' \
		-e 's/Saved the screen \([0-9]+x[0-9]+, /Saved the screen (WxH, /' \
		-e 's/[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9]{2}:[0-9]{2}(:[0-9]{2})?/YYYY-MM-DD hh:mm:ss/g' \
		-e 's/[0-9]+ bytes sent/N bytes sent/' \
		-e 's/(^Saved the screen .* CRC-32 )0x[0-9A-Fa-f]+/\10xX/' \
		-e 's/drawing step <= [0-9]+ us/drawing step <= N us/'
}

# Delete what an earlier test left when it stopped (the output is not compared). Does nothing if there is no test folder
cleanup ()
{
	gantry --sdls:"$DIR" >/dev/null 2>&1 || return 0

	local Name
	for Name in $LEFT_FILES; do
		gantry --sddel:"$DIR/$Name" >/dev/null 2>&1
	done
	gantry --sddel:"$DIR" >/dev/null 2>&1
}

# Write whether two files in WORK are the same
compare_files ()
{
	if cmp -s "$WORK/$1" "$WORK/$2"; then
		echo "$1 = $2"
	else
		echo "$1 differs"
	fi
}

# Each group starts from the state that base made ($DIR has t.txt and a.bin, as in WORK), and ends by going back to
# that state. So the output of a group is the same whichever groups are selected
{
	if group base; then
		# Reset only once, at the beginning. What an earlier test left is deleted after that
		run "info" "${RESET[@]}" --sdinfo
		cleanup
		run "mkdir" --sdmkdir:"$DIR"
		run "put: new files" --sdput:a.bin="$DIR/a.bin" --sdput:t.txt="$DIR/t.txt"
	fi

	if group put; then
		# How to keep a backup: read with --sdget and then write with --sdput in the same gantry command (if it cannot
		# be read, it is not written)
		run "put: overwrite after --sdget" --sdget:"$DIR/a.bin"=keep.bin --sdput:a2.bin="$DIR/a.bin"
		compare_files keep.bin a.bin
		run "put: no folder" --sdput:t.txt="$DIR/no/t.txt"
		run "put: onto a folder" --sdput:t.txt="$DIR"
		run "put: into a file" --sdput:t.txt="$DIR/a.bin/t.txt"
		# The cases that are refused before the Pi is used (the form of a path, the contents of a kernel*.img) are
		# tested in test/run-host-test.sh.
		# Overwriting with a smaller file. --sdput mounts the card again and reads back as many bytes as the file has on
		# the card, so this also shows whether it was cut to the new size (a.bin gets back the contents it had after
		# base)
		run "put: write back" --sdput:keep.bin="$DIR/a.bin"
		# A file with the same contents is not written (the size and the CRC-32 are compared)
		run "put: same data, not written" --sdput:t0.txt="$DIR/t.txt" --sdput:keep.bin="$DIR/a.bin"
		# A file that exists is replaced after the data has been written to a temporary file (GANTRY.TMP). A temporary
		# file that was left when gantry stopped is deleted by the next replacement, and the name keeps the upper and
		# lower case of the existing file. t1.txt has the size of t.txt but different contents, so it is written; t0.txt
		# puts the contents back
		run "put: replace, leaving no temporary file" --sdput:t.txt="$DIR/x.tmp" \
			--sdmv:"$DIR/x.tmp"="$DIR/GANTRY.TMP" --sdput:t1.txt="$DIR/T.TXT" --sdls:"$DIR" \
			--sdput:t0.txt="$DIR/t.txt"
	fi

	if group ls; then
		run "list" --sdls:"$DIR"
	fi

	if group get; then
		run "get" --sdget:"$DIR/a.bin"=got.bin --sdget:"$DIR/t.txt"
		compare_files got.bin a.bin
		compare_files t.txt t0.txt
		run "get: missing" --sdget:"$DIR/zz.bin"=zz.bin
		# If LOCAL is -, the contents are written to the output (a folder is refused)
		run "get: show" --sdget:"$DIR/t.txt"=-
		run "get: show a folder" --sdget:"$DIR"=-
		run "get: show the root" --sdget:/=-
	fi

	if group tree; then
		# A whole folder: folders that do not exist are made, and empty files are skipped with a warning. A folder that
		# exists is used as it is, and files with the same contents are not written
		run "tree: put" --sdput:tree="$DIR/tree"
		run "tree: put again" --sdput:tree/sub="$DIR/tree/sub/"
		run "tree: put onto a file" --sdput:tree/sub="$DIR/t.txt"
		run "tree: get" --sdget:"$DIR/tree"=back
		(cd "$WORK" && diff -r tree back) && echo "back = tree"
		# --sdsync: writes first, and then deletes what is not on the PC (t.txt, and sub/deep with its contents). The
		# empty zero.txt on the PC is not written, but zero.txt on the SD card is not deleted
		rm -r "$WORK/tree/t.txt" "$WORK/tree/sub/deep"
		echo 'new file' > "$WORK/tree/new.txt"
		run "tree: sync" --sdput:t.txt="$DIR/tree/zero.txt" --sdsync:tree="$DIR/tree"
		run "tree: sync again" --sdsync:tree="$DIR/tree/" --sdls:"$DIR/tree"
		# Delete everything in the folder with --sdsync of an empty folder, and then delete the folder
		run "tree: sync with an empty folder, delete" --sdsync:void="$DIR/tree" --sdls:"$DIR/tree" \
			--sddel:"$DIR/tree"
	fi

	if group verbose; then
		# The CRC-32 is shown only with --verbose
		run "put, get with --verbose" --verbose --sdput:t.txt="$DIR/v.txt" --sdput:t.txt="$DIR/v.txt" \
			--sdget:"$DIR/v.txt"=v.txt --sddel:"$DIR/v.txt"
	fi

	if group mv; then
		run "rename" --sdmv:"$DIR/t.txt"="$DIR/u.txt"
		run "rename: exists" --sdmv:"$DIR/u.txt"="$DIR/a.bin"
		run "rename: boot file" --sdmv:/config.txt="$DIR/config.txt"
		# (kernel9.img is not on the card, so nothing is lost if it is not refused)
		run "rename: boot file with a separator" --sdmv:/kernel9.img/="$DIR/k.img"
		run "rename: back" --sdmv:"$DIR/u.txt"="$DIR/t.txt"
	fi

	if group mkdir; then
		run "mkdir: exists" --sdmkdir:"$DIR"
		# For a folder, the path in the result line ends with / (from " folder" in the answer of the bootloader)
		run "folder: make, rename, delete" --sdmkdir:"$DIR/d" --sdmv:"$DIR/d"="$DIR/e" --sddel:"$DIR/e"
	fi

	if group del; then
		run "delete: boot file" --sddel:/cmdline.txt
		run "delete: boot file with a separator" --sddel:/kernel9.img/
		run "delete: short name of a boot file" --sddel:/KERNEL~9.IMG
		run "delete: folder not empty" --sddel:"$DIR"
	fi

	if group screenshot; then
		run "screenshot" --screenshot:s.png
		head -c 8 "$WORK/s.png" | od -An -tx1 | tr -s ' '
	fi

	if group base; then
		run "delete" --sddel:"$DIR/a.bin" --sddel:"$DIR/t.txt" --sddel:"$DIR"
	fi

	if group del; then
		run "delete: missing" --sddel:"$DIR"
	fi

	if group fast; then
		# The receive FIFO does not overflow at 1500000, also after a long status line. This is done last, because the
		# test application starts and the bootloader stops
		run "get: long path" --sdget:"$DIR/$(printf 'x%.0s' $(seq 1 83))/$(printf 'y%.0s' $(seq 1 60))/zz.bin"
		echo "=== send at 1500000 after a long status line"
		Out=$("$GANTRY" "$PORT" "${TEST_HEX:-test/gantry-test-rpi3-64.hex}" --xferbaud:1500000 --monitor:2 2>&1)
		echo "exit $?"
		printf '%s\n' "$Out" | tr '\r' '\n' | grep -a 'error' | normalize
		printf '%s\n' "$Out" | grep -aq 'gantry-test: data ok' && echo "data ok" || echo "no data ok"
	fi
} > "$LAST"

compare_output "$PORT, $XFERBAUD baud" "$UPDATE"
