# Building Gantry

On Windows, you can also download Gantry already built (see [Get Gantry](../README.md#2-get-gantry)).

## What you need

- The `arm-none-eabi-` and `aarch64-none-elf-` GCC toolchains, for the bootloader. Both are part of the [Arm GNU Toolchain](https://gitlab.arm.com/tooling/gnu-toolchains-for-arm), as separate downloads. Add the `bin` folder of each to your `PATH`
- GCC for your PC, for gantry
- `make`, `bash` and `git`

On Windows, use the UCRT64 shell of [MSYS2](https://www.msys2.org/). Install the tools there, and add the toolchains to this shell's `PATH`, because it does not use the Windows `PATH` by default:

```sh
pacman -S --needed make git mingw-w64-ucrt-x86_64-gcc

# Use the folders of your toolchains (put this line in ~/.bashrc to keep it)
export PATH="/c/arm/aarch64-none-elf/bin:/c/arm/arm-none-eabi/bin:$PATH"
```

## Commands

Get the source with `git clone`, because the version number comes from git (in a source zip file from GitHub, it becomes `unknown`). Then run `make` in the top folder of the repository:

```sh
make                 # the bootloader and gantry
make bootloader      # only the bootloader (five images)
make kernel8.img     # only one bootloader image
make gantry          # only gantry
make clean           # delete everything that was built
```

This puts the five bootloader images (`kernel*.img`) and `gantry.exe` (`gantry` on Linux) in `build/`. `gantry.exe` also runs on a PC without MSYS2 (Windows 10 or later).

## Changing the start speed

The bootloader starts at 115200 baud after a reset. You do not have to change this for fast transfers, because `--xferbaud` works without rebuilding.

To change it anyway, edit `BOOTBAUD_DEFAULT` in `config.mk` and build everything again. gantry's default for `--bootbaud` changes with it. The test application in `test/` also uses this speed. Build it again with `make test-app`.

The bootloader on your SD card still starts at 115200 until you replace it, so give the new gantry the old speed to write the new bootloader. The second command resets the Pi, which starts the new bootloader. If you use the card in other models too, replace their images in the first command as well. For a Pi 3:

```sh
build/gantry.exe COM7 --reset --bootbaud:115200 --sdput:build/kernel8.img=kernel8.img
build/gantry.exe COM7 --reset
```

To change the speed for one build only, run `make clean` and then `make BOOTBAUD=n`. Run `make clean` again before you go back to the default. If you build only the bootloader in this way, give gantry the same speed with `--bootbaud`.

## Source folders

| Path | Contents |
|---|---|
| `src/bootloader/` | The Gantry bootloader (C and assembly) |
| `src/controller/` | The Gantry controller (C) |
| `src/common/` | Headers shared by both |
| `test/` | Test application and test scripts |
| `tools/` | Scripts that run cppcheck, make the zip file of a release, generate the font, and collect the files for an SD card (`make-sdcard.bat`) |
| `docs/` | Documentation and images |
| `Makefile` | Builds everything (calls the Makefiles in the folders above) |
| `config.mk` | Build settings |

## Checks and tests

`make check` runs [cppcheck](https://cppcheck.sourceforge.io/) and the gantry tests that need no Pi. For the tests with a Pi, see [test/README.md](../test/README.md).

On Windows, install the tools for the checks in the UCRT64 shell:

```sh
pacman -S --needed diffutils mingw-w64-ucrt-x86_64-cppcheck
```
