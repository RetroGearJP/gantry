#!/bin/bash
#
# cppcheck.sh - Checks the source with cppcheck (bash of UCRT64 in MSYS2)
#
#   ./tools/cppcheck.sh [CPPCHECK_OPTION...]
#
# Checks the 5 bootloader images, gantry (Windows and POSIX) and the test application, each with the same macros as in
# its Makefile and with the type sizes of its target (tools/cppcheck-arm32.xml and cppcheck-arm64.xml for ARM, win64 and
# unix64 of cppcheck for the PC).
# The arguments are passed to cppcheck as they are (for example, --enable=information).
# The findings listed in tools/cppcheck-suppressions.xml (with the reasons) are not shown.
# The exit code is 1 if there are findings, and 2 if it could not check (for example, if there is no cppcheck).
#
# Copyright (c) 2026 the Gantry authors
# SPDX-License-Identifier: MIT
#
set -u
cd "$(dirname "$0")/.." || exit 2

CPPCHECK=$(command -v cppcheck) || { echo "cppcheck is not found"; exit 2; }
SUPPRESSIONS=tools/cppcheck-suppressions.xml
. ./config.mk	# BOOTBAUD_DEFAULT, the default start speed (checks with the same value as the Makefiles)

COMMON=(--std=c11 --enable=warning,style,portability,performance --check-level=exhaustive
	--suppress=missingIncludeSystem --error-exitcode=3 --template=gcc --quiet "$@")
if [ -f "$SUPPRESSIONS" ]; then
	COMMON+=(--suppress-xml="$SUPPRESSIONS")
fi

RESULT=0	# the exit code

# run NAME PLATFORM CPPCHECK_ARG... - Check one of them
run ()
{
	local NAME=$1
	local PLATFORM=$2
	shift 2

	echo "--- $NAME"
	"$CPPCHECK" "${COMMON[@]}" --platform="$PLATFORM" "$@"
	local STATUS=$?	# 3 is for findings (--error-exitcode), other values are for errors such as wrong settings
	if [ $STATUS -eq 3 ]; then
		[ $RESULT -eq 2 ] || RESULT=1
	elif [ $STATUS -ne 0 ]; then
		RESULT=2
	fi
}

# The bootloader (the same images as in the table in src/bootloader/Makefile.
# FatFs (src/bootloader/fatfs/) is the source of ChaN as released, so it is not checked; only its headers are read)
BOOT_DEFINES=(-DBOOT_BAUD="$BOOTBAUD_DEFAULT" -DLOADER_VERSION=\"cppcheck\")
for IMAGE in kernel.img:32:1 kernel7.img:32:2 \
	kernel8.img:64:3 kernel8-rpi4.img:64:4 kernel_2712.img:64:5; do
	IFS=: read -r NAME AARCH RASPPI <<< "$IMAGE"
	run "bootloader $NAME (AARCH=$AARCH RASPPI=$RASPPI)" "tools/cppcheck-arm$AARCH.xml" \
		"${BOOT_DEFINES[@]}" -DAARCH="$AARCH" -DRASPPI="$RASPPI" \
		-Isrc/bootloader -Isrc/bootloader/fatfs -Isrc/common --suppress="*:src/bootloader/fatfs/*" src/bootloader/*.c
done

# gantry (only one of sys_win32.c and sys_posix.c has contents)
GANTRY_ARGS=(-DDEFAULT_BOOT_BAUD="$BOOTBAUD_DEFAULT" -DGANTRY_VERSION=\"cppcheck\" -Isrc/controller -Isrc/common)
run "gantry (Windows)" win64 --library=windows -D_WIN32 "${GANTRY_ARGS[@]}" src/controller/*.c
run "gantry (POSIX)" unix64 --library=posix -U_WIN32 "${GANTRY_ARGS[@]}" src/controller/*.c

# The test application (the same sequence of data as in test/app/Makefile)
APP_DEFINES=(-DTEST_SEED=0x46424C30 -DTEST_WORDS=20480 -DBAUD="${BOOTBAUD_DEFAULT}U")
for IMAGE in 64:3 32:3 64:4 32:4; do
	IFS=: read -r AARCH RASPPI <<< "$IMAGE"
	run "test/app (AARCH=$AARCH RASPPI=$RASPPI)" "tools/cppcheck-arm$AARCH.xml" \
		"${APP_DEFINES[@]}" -DAARCH="$AARCH" -DRASPPI="$RASPPI" test/app/main.c
done

echo "---"
case $RESULT in
0)	echo "cppcheck: no findings" ;;
1)	echo "cppcheck: findings above" ;;
*)	echo "cppcheck: could not check everything" ;;
esac
exit $RESULT
