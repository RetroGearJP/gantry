#
# Makefile - Gantry (builds the bootloader and gantry)
#
#   make                 build the 5 bootloader images (build/kernel*.img) and gantry (build/gantry.exe)
#   make bootloader      only the 5 bootloader images
#   make kernel8.img     only one bootloader image (build/kernel8.img)
#   make gantry          only gantry
#   make test-app        build the test application (test/gantry-test-*.hex) again
#   make check           run cppcheck (tools/cppcheck.sh) and the gantry tests without a Pi (test/run-host-test.sh)
#   make clean           delete what was built (build/)
#   make BOOTBAUD=n      the speed after a reset (if not given, BOOTBAUD_DEFAULT in config.mk)
#
# The Makefiles in src/bootloader/, src/controller/ and test/app/ do the work. What is built is placed in build/.
#
# Copyright (c) 2026 the Gantry authors
# SPDX-License-Identifier: MIT
#

all: bootloader gantry

bootloader:
	$(MAKE) -C src/bootloader

%.img:
	$(MAKE) -C src/bootloader $@

gantry:
	$(MAKE) -C src/controller

test-app:
	$(MAKE) -C test/app

check: gantry
	./tools/cppcheck.sh
	./test/run-host-test.sh

clean:
	$(MAKE) -C src/bootloader clean
	$(MAKE) -C src/controller clean
	$(MAKE) -C test/app clean
	rm -rf build

.PHONY: all bootloader gantry test-app check clean
