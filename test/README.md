# The tests

This document describes the test application and how to run the tests. For an overview of Gantry, see [README.md](../README.md).

## Test application

`gantry-test-*.hex` is a small application written for testing the Gantry bootloader. Its source is in `app/`. When you send it with gantry, it writes to the UART: a start line, the result of checking 80 KB of test data, and a tick every second. The zip file of a release also contains it, in the `test` folder.

| File | For |
|---|---|
| `gantry-test-rpi3-64.hex` | Pi 3, 64-bit (runs at 0x80000) |
| `gantry-test-rpi3-32.hex` | Pi 3, 32-bit (runs at 0x8000, for testing the start of 32-bit kernels) |
| `gantry-test-rpi4-64.hex` | Pi 4, 64-bit (runs at 0x80000) |
| `gantry-test-rpi4-32.hex` | Pi 4, 32-bit (runs at 0x8000, for testing the start of 32-bit kernels) |

Example of the output (64-bit):

```console
gantry-test: started at 0x80000, EL2, SCTLR 0x30C50830, x0 0x0 (no DTB), [0xF8] 0x0
gantry-test: data ok (81920 bytes)
gantry-test: tick 1
```

To build it, run this in the top folder of the repository, in the UCRT64 shell of MSYS2:

```sh
make test-app
```

This needs the `aarch64-none-elf-` and `arm-none-eabi-` GCC toolchains, and makes the four hex files. The intermediate files are in `build/test-app/`.

The speed of the output is `BOOTBAUD_DEFAULT` in `config.mk` (115200 as supplied). If you change it, build the hex files, the bootloader and gantry again, and replace the bootloader on the SD card (see [Changing the start speed](../docs/building.md#changing-the-start-speed)).

## Before you run the tests

- Run all the scripts in the top folder of the repository. On Windows, run the `.sh` scripts in the UCRT64 shell of MSYS2.
- The tests that use a Pi need a Pi 3 B or a Pi 4 B with the same version of the Gantry bootloader on its SD card, and an adapter that can reset the Pi with DTR (they use `--reset`).
- For a Pi 4, set the environment variable `TEST_HEX` for `run-all.sh`, `run-test.sh` and `run-sd-test.sh`, for example `TEST_HEX=test/gantry-test-rpi4-64.hex ./test/run-all.sh COM7`.

## Test scripts

`PORT` is the serial port, for example `COM7`.

| Script | Needs a Pi | What it tests |
|---|---|---|
| [`run-all.sh`](#run-allsh) | Yes | Everything |
| [`run-host-test.sh`](#run-host-testsh) | No | gantry on the PC only |
| [`run-test.sh`](#run-testsh) | Yes | Sending and starting the test application |
| [`run-sd-test.sh`](#run-sd-testsh) | Yes | The SD card operations |
| [`proto-test.ps1`](#proto-testps1) | Yes | How the bootloader answers errors |
| [`monitor-test.ps1`](#monitor-testps1) | Yes | Ending `--monitor` with Ctrl+C, and that the application keeps running |
| [`make-bad-hex.sh`](#make-bad-hexsh) | No | Nothing by itself: it makes a hex file for a check by hand |

### run-all.sh

```sh
./test/run-all.sh PORT                        # everything
./test/run-all.sh PORT --quick GROUP,GROUP    # only these groups, and run-test.sh at 1500000
./test/run-all.sh --groups                    # list the names of the groups
```

Runs the tests, and shows the result and the time of each one. Running everything takes about 125 seconds on a Pi 3 B. The exit code is 0 if all tests pass.

### run-host-test.sh

```sh
./test/run-host-test.sh
```

Tests gantry without a Pi (for example, that it refuses wrong arguments and damaged hex files), and compares the output with `test/host-expected.txt`. It does nothing if the source of gantry and the test have not changed since everything passed. `FORCE=1 ./test/run-host-test.sh` runs it anyway.

### run-test.sh

```sh
./test/run-test.sh PORT SPEED    # example: ./test/run-test.sh COM7 1500000
```

Resets the Pi, sends the test application and checks its output.

### run-sd-test.sh

```sh
./test/run-sd-test.sh PORT [SPEED]
```

Tests the SD card operations, and compares the output with `test/sd-expected.txt`. It creates `/gst` in the root folder of the SD card and deletes it at the end. If the card already has a folder `/gst`, the test deletes files in it.

The test also tries to delete `cmdline.txt` and to move `config.txt`, to check that gantry refuses. If a change of yours has broken this check, the Pi may no longer start. Use a card for testing, or back up the card first.

### proto-test.ps1

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File test/proto-test.ps1 -Port PORT
```

Talks to the bootloader directly and checks how it answers errors. Run it while the bootloader is waiting at its start speed. It is for Windows PowerShell 5.1.

### monitor-test.ps1

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File test/monitor-test.ps1 -Port PORT
```

Shows the output of the running application with `--monitor`, ends gantry with Ctrl+C, and checks that the application keeps running. Run it after `run-test.sh`, which starts the test application. It does not reset the Pi. It is for Windows PowerShell 5.1.

### make-bad-hex.sh

```sh
./test/make-bad-hex.sh IN.hex OUT.hex
```

Copies a hex file and adds a record for an address that cannot be written. Use it to check by hand that gantry stops with an error during the transfer, and that the bootloader can then start again.

## When the output differs

If the output of a test differs from the expected output, the script shows the differences. The output is kept in `build/test/*-last.txt` (`build/test/last.log` for `run-test.sh`).

The expected output is for a `BOOTBAUD_DEFAULT` of 115200. With another value, the output is not compared ("NOT COMPARED").
