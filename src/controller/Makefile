#
# Makefile - gantry (the Gantry controller, the command-line tool for the PC)
#
#   make             build gantry (in build/ at the top; gantry.exe on Windows)
#   make BOOTBAUD=n  the default of --bootbaud (if not given, BOOTBAUD_DEFAULT in config.mk: 115200)
#   make clean       delete what was built
#
# The Makefile at the top also calls this one (the options are passed on as they are).
# The version shown in the usage comes from "git describe --always --dirty --abbrev=7", the same as in the bootloader.
# On Windows, it is built with the gcc of UCRT64 in MSYS2; elsewhere, with the gcc of the system.
#
# Copyright (c) 2026 the Gantry authors
# SPDX-License-Identifier: MIT
#

include ../../config.mk

CC = gcc
CFLAGS ?= -O2 -Wall -Wextra
BOOTBAUD ?= $(BOOTBAUD_DEFAULT)
# The protocol shared with the bootloader (protocol.h, errtext.h, images.h)
INCLUDES = -I../common

# Where the results are placed
BUILD = ../../build

# Rewritten only when the version changes, so that gantry is rebuilt only then
VERSION := $(shell git describe --always --dirty --abbrev=7 2>/dev/null || echo unknown)
VERSION_FILE = $(BUILD)/gantry-version.txt
$(shell mkdir -p $(BUILD) && (echo '$(VERSION)' | cmp -s - $(VERSION_FILE) || echo '$(VERSION)' > $(VERSION_FILE)))

DEFINES = -DDEFAULT_BOOT_BAUD=$(BOOTBAUD) -DGANTRY_VERSION=\"$(VERSION)\"

SRCS = gantry.c options.c connect.c link.c loader.c error.c hexfile.c records.c kernels.c baudscan.c monitor.c \
       sdops.c sdlink.c sdpath.c sdput.c sdget.c sdtree.c screenshot.c png.c \
       crc32.c file.c path.c text.c msg.c sys_win32.c sys_posix.c
HDRS = $(wildcard *.h ../common/*.h)

ifeq ($(OS),Windows_NT)
TARGET = $(BUILD)/gantry.exe
else
TARGET = $(BUILD)/gantry
endif

all: $(TARGET)

$(TARGET): $(SRCS) $(HDRS) ../../config.mk $(VERSION_FILE)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(INCLUDES) $(DEFINES) -o $@ $(SRCS)

clean:
	rm -f $(BUILD)/gantry $(BUILD)/gantry.exe $(VERSION_FILE)
	rmdir $(BUILD) 2>/dev/null || true

.PHONY: all clean
