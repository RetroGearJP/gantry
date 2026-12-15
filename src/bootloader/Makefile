#
# Makefile - the Gantry bootloader
#
#   make                 build all the images (build/kernel*.img)
#   make kernel8.img     build one image (see the table below)
#   make BOOTBAUD=n      the speed after a reset (if not given, BOOTBAUD_DEFAULT in config.mk: 115200);
#                        gantry can switch to another speed after that
#
# The Makefile at the top also calls this one (the options are passed on as they are). The images are placed in build/
# at the top, and the intermediate files in build/bootloader/<image>/.
# The version shown on the screen comes from "git describe --always --dirty --abbrev=7" (without the build time).
#
# Copyright (c) 2026 the Gantry authors
# SPDX-License-Identifier: MIT
#

include ../../config.mk

PREFIX ?= arm-none-eabi-
PREFIX64 ?= aarch64-none-elf-
BOOTBAUD ?= $(BOOTBAUD_DEFAULT)

# Where the results are placed
BUILD = ../../build
OBJ = $(BUILD)/bootloader

# Rewritten only when the version changes, so that main.o and header.o are rebuilt only then
VERSION := $(shell git describe --always --dirty --abbrev=7 2>/dev/null || echo unknown)
VERSION_FILE = $(OBJ)/version.txt
$(shell mkdir -p $(OBJ) && (echo '$(VERSION)' | cmp -s - $(VERSION_FILE) || echo '$(VERSION)' > $(VERSION_FILE)))

# image             AARCH RASPPI  for
# kernel.img          32    1      RPi 1, Zero
# kernel7.img         32    2      RPi 2, 3, Zero 2 (32-bit)
# kernel8.img         64    3      RPi 2 (v1.2), 3, Zero 2 (64-bit)
# kernel8-rpi4.img    64    4      RPi 4 (64-bit)
# kernel_2712.img     64    5      RPi 5
# Every image can read and write the SD card
IMAGES = kernel.img kernel7.img kernel8.img kernel8-rpi4.img kernel_2712.img

# In this order: start and protocol, screen, SD card, low-level parts
SOURCES = main.c session.c baud.c app.c kernel.c kernel32.c ihex.c error.c \
	  screen.c header.c status.c log.c lamp.c health.c line.c wrap.c capture.c fb.c font.c \
	  sdcmd.c sdput.c card.c sd.c diskio.c ff.c ffunicode.c \
	  cmdline.c uart.c mbox.c timer.c format.c path.c crc32.c lib.c

# FatFs (fatfs/; included as released)
vpath %.c fatfs

# FatFs is built for size (added after -O2, which it overrides). It is used only by SD card commands, where most of the
# time goes to the card and the UART, so it is as fast as with -O2 (measured with --sdinfo, --sdls, --sdget and --sdput
# on a Pi 3 B). The images become about 4 KB smaller
CFLAGS_FATFS = -Os

# Only functions that are called from one place, and functions marked inline (such as read32 in io.h), are inlined. -O2
# also expands functions with many callers at each call, which makes the images about 5 KB larger
CFLAGS_INLINE = -fno-inline-small-functions -fno-inline-functions

CFLAGS_COMMON = -O2 $(CFLAGS_INLINE) -Wall -Wextra -std=gnu11 \
		-ffreestanding -fno-builtin -fno-pic -fno-pie \
		-fno-tree-loop-distribute-patterns \
		-fno-unwind-tables -fno-asynchronous-unwind-tables \
		-mgeneral-regs-only -DBOOT_BAUD=$(BOOTBAUD) \
		-DLOADER_VERSION=\"$(VERSION)\" -Ifatfs -I../common
CFLAGS_32 = -marm -mno-unaligned-access
CFLAGS_64 = -mstrict-align
LDFLAGS = -nostdlib -nostartfiles -static -no-pie -T link.ld -Wl,--build-id=none -Wl,--no-warn-rwx-segments

all: $(IMAGES)

# $(1): image, $(2): AARCH, $(3): RASPPI
define image_rules
$(1)_DIR = $(OBJ)/$(basename $(1))
$(1)_PREFIX = $$(if $$(filter 64,$(2)),$(PREFIX64),$(PREFIX))
$(1)_CFLAGS = $(CFLAGS_COMMON) $$(CFLAGS_$(2)) -DAARCH=$(2) -DRASPPI=$(3) -DLOADER_IMAGE=\"$(1)\"
$(1)_OBJS = $$($(1)_DIR)/boot$(2).o $$(addprefix $$($(1)_DIR)/,$(SOURCES:.c=.o))

$$($(1)_DIR)/%.o: %.c $$(wildcard *.h fatfs/*.h ../common/*.h) ../../config.mk Makefile | $$($(1)_DIR)
	$$($(1)_PREFIX)gcc $$($(1)_CFLAGS) $$(if $$(filter fatfs/%,$$<),$(CFLAGS_FATFS)) -c -o $$@ $$<

$$($(1)_DIR)/main.o $$($(1)_DIR)/header.o: $(VERSION_FILE)

$$($(1)_DIR)/boot$(2).o: boot$(2).S board.h kernel32.h Makefile | $$($(1)_DIR)
	$$($(1)_PREFIX)gcc $$($(1)_CFLAGS) -c -o $$@ $$<

$$($(1)_DIR):
	mkdir -p $$@

$(1): $(BUILD)/$(1)

$(BUILD)/$(1): $$($(1)_OBJS) link.ld
	$$($(1)_PREFIX)gcc $$($(1)_CFLAGS) $(LDFLAGS) -Wl,-Map=$$($(1)_DIR)/loader.map \
		-o $$($(1)_DIR)/loader.elf $$($(1)_OBJS) -lgcc
	$$($(1)_PREFIX)objdump -d $$($(1)_DIR)/loader.elf > $$($(1)_DIR)/loader.lst
	$$($(1)_PREFIX)objcopy -O binary $$($(1)_DIR)/loader.elf $$@
endef

$(eval $(call image_rules,kernel.img,32,1))
$(eval $(call image_rules,kernel7.img,32,2))
$(eval $(call image_rules,kernel8.img,64,3))
$(eval $(call image_rules,kernel8-rpi4.img,64,4))
$(eval $(call image_rules,kernel_2712.img,64,5))

# Delete only the files that this Makefile made
clean:
	for d in $(basename $(IMAGES)); do \
		rm -f $(OBJ)/$$d/*.o $(OBJ)/$$d/loader.elf $(OBJ)/$$d/loader.lst $(OBJ)/$$d/loader.map; \
		rmdir $(OBJ)/$$d 2>/dev/null || true; \
	done
	rm -f $(VERSION_FILE)
	rmdir $(OBJ) 2>/dev/null || true
	rm -f $(addprefix $(BUILD)/,$(IMAGES))
	rmdir $(BUILD) 2>/dev/null || true

.PHONY: all clean $(IMAGES)
