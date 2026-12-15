#
# Makefile - The test application of Gantry (Raspberry Pi 3 and 4, 64-bit and 32-bit)
#
#   make        build ../gantry-test-rpi3-64.hex (the one that test/run-test.sh sends),
#               ../gantry-test-rpi3-32.hex (32-bit; runs at 0x8000), and
#               the same two for the Pi 4 (../gantry-test-rpi4-64.hex and ../gantry-test-rpi4-32.hex)
#   make clean  delete what was built (build/test-app/), but keep the hex files
#
# See test/README.md.
#
# Copyright (c) 2026 the Gantry authors
# SPDX-License-Identifier: MIT
#

include ../../config.mk

PREFIX ?= arm-none-eabi-
PREFIX64 ?= aarch64-none-elf-

# The speed of the output. It must match the speed that the bootloader sets the UART back to before it starts a kernel
# (BOOT_BAUD), and --bootbaud of gantry
BOOTBAUD ?= $(BOOTBAUD_DEFAULT)

# The sequence of data (data.S and main.c). 20480 words are 80 KB, which takes about as long to transfer as
# sample/04-timer of Circle (about 84 KB)
TEST_SEED ?= 0x46424C30
TEST_WORDS ?= 20480

# Where the intermediate files are placed (build/ at the top)
DIR = ../../build/test-app

CFLAGS = -O2 -Wall -Wextra -std=gnu11 \
	 -ffreestanding -fno-builtin -fno-pic -fno-pie \
	 -fno-tree-loop-distribute-patterns \
	 -fno-unwind-tables -fno-asynchronous-unwind-tables \
	 -mgeneral-regs-only \
	 -DTEST_SEED=$(TEST_SEED) -DTEST_WORDS=$(TEST_WORDS) -DBAUD=$(BOOTBAUD)U
LDFLAGS = -nostdlib -nostartfiles -static -no-pie -T link.ld -Wl,--build-id=none -Wl,--no-warn-rwx-segments

# For 64-bit and 32-bit: the prefix and options of gcc, the source of the entry point, and the load address
PREFIX_64 = $(PREFIX64)
CFLAGS_64 = -mstrict-align -DAARCH=64
ENTRY_64 = boot64.S
BASE_64 = 0x80000

PREFIX_32 = $(PREFIX)
CFLAGS_32 = -marm -mno-unaligned-access -DAARCH=32
ENTRY_32 = boot32.S
BASE_32 = 0x8000

all: ../gantry-test-rpi3-64.hex ../gantry-test-rpi3-32.hex ../gantry-test-rpi4-64.hex ../gantry-test-rpi4-32.hex

# $(1): name, $(2): 64 or 32, $(3): RASPPI (selects the addresses of the peripherals)
define test_app
$(1)_DIR = $(DIR)/$(1)
$(1)_GCC = $(PREFIX_$(2))gcc $(CFLAGS) $(CFLAGS_$(2)) -DRASPPI=$(3)
$(1)_OBJS = $$(addprefix $$($(1)_DIR)/,boot.o main.o data.o)

$$($(1)_DIR):
	mkdir -p $$@

$$($(1)_DIR)/boot.o: $(ENTRY_$(2)) Makefile ../../config.mk | $$($(1)_DIR)
	$$($(1)_GCC) -c -o $$@ $$<

$$($(1)_DIR)/%.o: %.c Makefile ../../config.mk | $$($(1)_DIR)
	$$($(1)_GCC) -c -o $$@ $$<

$$($(1)_DIR)/%.o: %.S Makefile ../../config.mk | $$($(1)_DIR)
	$$($(1)_GCC) -c -o $$@ $$<

$$($(1)_DIR)/gantry-test.elf: $$($(1)_OBJS) link.ld
	$$($(1)_GCC) $(LDFLAGS) -Wl,--defsym=TEST_BASE=$(BASE_$(2)) -Wl,-Map=$$($(1)_DIR)/gantry-test.map \
		-o $$@ $$($(1)_OBJS) -lgcc
	$(PREFIX_$(2))objdump -d $$@ > $$($(1)_DIR)/gantry-test.lst

# objcopy writes the entry point of the ELF file to the start address record (type 03 if it is below 1 MB). The lines
# end with LF, also on Windows
../gantry-test-$(1).hex: $$($(1)_DIR)/gantry-test.elf
	$(PREFIX_$(2))objcopy -O ihex $$< $$($(1)_DIR)/gantry-test.hex
	tr -d '\r' < $$($(1)_DIR)/gantry-test.hex > $$@
endef

$(eval $(call test_app,rpi3-64,64,3))
$(eval $(call test_app,rpi3-32,32,3))
$(eval $(call test_app,rpi4-64,64,4))
$(eval $(call test_app,rpi4-32,32,4))

clean:
	rm -rf $(DIR)

.PHONY: all clean
