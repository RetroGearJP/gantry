#
# config.mk - Build settings (the bootloader, gantry and the tests use the same values)
#
# The values here may be changed to fit your environment. After a change, build the bootloader, gantry and the test
# application again (the Makefiles depend on this file, so "make" is enough; for test/*.hex, use "make test-app").
#
# It is read by make (included by the Makefiles in src/bootloader/, src/controller/ and test/app/), by bash (the scripts
# in test/ and tools/ read it with "."), and by PowerShell (test/proto-test.ps1 looks for the line). So that all of them
# can read it, write one "name=value" on each line, without spaces around the "=".
#
# Copyright (c) 2026 the Gantry authors
# SPDX-License-Identifier: MIT
#

# The default start speed: the speed of the bootloader after a reset, the default of --bootbaud of gantry, and the speed
# at which the test application writes. "make BOOTBAUD=n" changes it for one build. The files that are released are
# built for 115200 (the expected output of the tests is also for 115200)
BOOTBAUD_DEFAULT=115200
