#!/bin/bash
#
# release.sh - Makes the zip file of a release (bash of UCRT64 in MSYS2)
#
#   ./tools/release.sh
#
# Commit everything and put an annotated tag such as v1.0.0 on the commit first. The zip file is
# build/gantry-<tag>.zip. It contains:
#   kernel*.img, gantry.exe            the 5 bootloader images and gantry
#   make-sdcard.bat                    collects the files for the SD card (from tools/)
#   test/gantry-test-*.hex             the test application
#   LICENSE, THIRD-PARTY-NOTICES.txt   must go with the files above
#   SHA256SUMS                         the SHA-256 of each file (check with "sha256sum -c SHA256SUMS")
#
# Everything is built and checked ("make check") in a new copy of the tag, so nothing that is left in this folder gets
# into the zip file. The tests with a Pi are not run: run them before you make the tag (see test/README.md).
# The exit code is 0 only if the zip file was made.
#
# Copyright (c) 2026 the Gantry authors
# SPDX-License-Identifier: MIT
#
set -euo pipefail
cd "$(dirname "$0")/.."

RELEASE_BOOTBAUD=115200		# the start speed of released files (see config.mk)
IMAGES=(kernel.img kernel7.img kernel8.img kernel8-rpi4.img kernel_2712.img)
TEST_APPS=(gantry-test-rpi3-64.hex gantry-test-rpi3-32.hex gantry-test-rpi4-64.hex gantry-test-rpi4-32.hex)

fail ()
{
	echo "release.sh: $*" >&2
	exit 1
}

# These would change what is built
unset BOOTBAUD MAKEFLAGS

command -v bsdtar > /dev/null || fail "bsdtar is not found (in MSYS2: pacman -S bsdtar)"
command -v objdump > /dev/null || fail "objdump is not found (it comes with the gcc of UCRT64)"
[ -z "$(git status --porcelain)" ] || fail "there are changes that are not committed (see git status)"
TAG=$(git describe --exact-match --match 'v[0-9]*' 2> /dev/null) ||
	fail "there is no annotated tag such as v1.0.0 on this commit"

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
SOURCE=$WORK/source
PACKAGE=$WORK/package
LOG=$WORK/make.log

echo "--- Building $TAG"
git -c advice.detachedHead=false clone -q --branch "$TAG" . "$SOURCE"
BOOTBAUD_DEFAULT=
. "$SOURCE/config.mk"
[ "$BOOTBAUD_DEFAULT" = "$RELEASE_BOOTBAUD" ] ||
	fail "BOOTBAUD_DEFAULT in config.mk is $BOOTBAUD_DEFAULT, not $RELEASE_BOOTBAUD"
if ! make -C "$SOURCE" > "$LOG" 2>&1; then
	tail -n 20 "$LOG"
	fail "make failed"
fi
if grep -i "warning:" "$LOG"; then
	fail "make gave warnings"
fi

echo "--- Checking"
make -s -C "$SOURCE" check || fail "make check failed"

echo "--- Making the zip file"
BUILT=("${IMAGES[@]}" gantry.exe)
for NAME in "${BUILT[@]}"; do
	# The Makefiles use "unknown" as the version if they cannot run git
	grep -qF "$TAG" "$SOURCE/build/$NAME" || fail "$NAME does not contain the version $TAG"
done

# gantry.exe must run on any PC with Windows 10 or later, so it may use only DLLs that are part of Windows
DLLS=$(objdump -p "$SOURCE/build/gantry.exe" | tr -d '\r' | sed -n 's/^.*DLL Name: //p')
[ -n "$DLLS" ] || fail "cannot read which DLLs gantry.exe uses"
OTHER_DLLS=$(grep -viE '^(kernel32|api-ms-win-crt-[a-z0-9-]+)\.dll$' <<< "$DLLS" || true)
[ -z "$OTHER_DLLS" ] || fail "gantry.exe uses DLLs that are not expected:" $OTHER_DLLS

mkdir -p "$PACKAGE/test"
cp "${BUILT[@]/#/$SOURCE/build/}" "$SOURCE/LICENSE" "$SOURCE/THIRD-PARTY-NOTICES.txt" "$PACKAGE"
cp "$SOURCE/tools/make-sdcard.bat" "$PACKAGE"
cp "${TEST_APPS[@]/#/$SOURCE/test/}" "$PACKAGE/test"

FILES=("${BUILT[@]}" make-sdcard.bat "${TEST_APPS[@]/#/test/}" LICENSE THIRD-PARTY-NOTICES.txt)
ZIP=gantry-$TAG.zip
(
	cd "$PACKAGE"
	sha256sum "${FILES[@]}" > SHA256SUMS
	bsdtar -a -cf "$WORK/$ZIP" "${FILES[@]}" SHA256SUMS
)
mkdir -p build
mv "$WORK/$ZIP" build/

bsdtar -tvf "build/$ZIP"
echo "---"
echo "Made build/$ZIP"
(cd build && sha256sum "$ZIP")
