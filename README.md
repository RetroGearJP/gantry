<p align="center">
  <img src="docs/logo/gantry-logo.svg" alt="Gantry" width="460">
</p>

# Gantry

**Send a bare-metal kernel to a Raspberry Pi over a serial cable and start it, without moving the SD card.**

Gantry has two parts:

- **The Gantry bootloader** runs on the Raspberry Pi. It starts from the SD card and waits for a kernel on the UART.
- **The Gantry controller** is the command-line tool for your PC. Its command is `gantry`. It sends a kernel to the bootloader and starts it. It can also read and write the files on the SD card while the card stays in the Pi.

In this documentation, "Gantry" means the whole system, and lowercase "gantry" always means the Gantry controller.

Gantry is made mainly for kernels built with [Circle](https://github.com/rsta2/circle) (a C++ environment for bare-metal programs), but it can send other bare-metal kernels too. It is an independent project and not part of Circle. If you currently use the bootloader and flashy that come with Circle, see [what gets better](docs/moving-from-flashy.md).

## Features

- **Resets the Pi, even after a crash.** With one extra wire and a diode, `--reset` brings the Pi back to the bootloader from the PC, whatever is running. Your kernel does not need any code for this.
- **Manages the SD card.** Copy, sync, list, rename and delete files, or back up the whole card, without taking it out of the Pi. When you copy or sync files to the card, files that have not changed are skipped.
- **Finds your fastest speed.** `--baudscan` tests up to 11 speeds in about 10 seconds and shows the fastest one that works with your adapter. To use that speed, just add it to your command, for example `--xferbaud:1500000`. You do not have to rebuild the bootloader.
- **Checks every transfer with a CRC-32.** This covers both kernels and files on the SD card. A kernel that was damaged on the way is not started, and every file written to the card is read back and checked.
- **Sends binary images directly.** Send the `kernel*.img` that your build made, without converting it to Intel HEX. HEX files work too.
- **Starts both 32-bit and 64-bit kernels.** Normally, a 64-bit bootloader starts only 64-bit kernels, and you need another bootloader for 32-bit ones. The 64-bit Gantry bootloader starts both (Pi 2 v1.2, 3, Zero 2 and 4).
- **Shows its progress on HDMI.** You can see at a glance what the bootloader is doing, with a progress bar and results in color. It also shows the temperature and warns you about power problems.
- **Starts your application from the SD card.** With one setting in `cmdline.txt`, the bootloader starts your application if gantry does not connect within 2 seconds. You do not have to replace the bootloader with your application (see [Starting an application without a PC](docs/controller.md#starting-an-application-without-a-pc)).

## Sample run

One command on the PC sends a kernel to the Pi and starts it:

```console
> gantry.exe COM7 kernel8.img --reset --xferbaud:1500000
Loader started
Bootloader v1.0.0 (protocol 1) at 115200 baud
Switched to 1500000 baud
Loaded    kernel8.img (86200 bytes) in 0.79 s
Starting the kernel
```

Meanwhile, a monitor connected to the Pi shows the progress:

![The HDMI screen of the Gantry bootloader on a Raspberry Pi 3 B: kernel8.img is being received at 1500000 baud, and the progress bar is at 54%](docs/images/hdmi-screen.png)

This command copies the folder `assets` to the SD card in the Pi:

```console
> gantry.exe COM7 --reset --xferbaud:1500000 --sdput:assets=assets
Loader started
Bootloader v1.0.0 (protocol 1) at 115200 baud
Switched to 1500000 baud
Created   /assets/
Created   /assets/logo.png (33147 bytes)
Created   /assets/music.wav (1572864 bytes)
```

The monitor shows which file is being written:

![The HDMI screen while files are copied to the SD card: the yellow line "Writing (do not power off) /assets/music.wav", the progress bar at 54%, and the files that have been created, in green](docs/images/hdmi-screen-sd.png)

## Supported hardware

| Raspberry Pi | Bootloader image | Kernels it can start | Tested |
|---|---|---|---|
| 1, Zero | `kernel.img` | 32-bit | No |
| 2 (up to v1.1) | `kernel7.img` | 32-bit | No |
| 2 (v1.2), Zero 2 | `kernel8.img` | 32-bit and 64-bit | No |
| 3 | `kernel8.img` | 32-bit and 64-bit | **Yes** (3 B only) |
| 4 | `kernel8-rpi4.img` | 32-bit and 64-bit | **Yes** (4 B rev 1.4 with 8 GB only) |
| 5 | `kernel_2712.img` | 64-bit | No |

Compute Modules are untested. On models with eMMC, the SD card operations do not work.

> [!WARNING]
> On an untested model, back up the SD card before you write to it with gantry. A bug in the card driver could damage the file system.

- **SD cards:** tested with a 2 GB SDSC card (FAT16) and an 8 GB SDHC card (FAT32). SDXC cards are untested. They usually come formatted as exFAT, which is not supported, so format them as FAT32 first (this erases the card; if Windows does not offer FAT32, use "Erase" in Raspberry Pi Imager).
- **Serial adapter:** tested with a CP2102 adapter. The fastest speed that worked was 1500000 baud, but some lower speeds did not work. Use `--baudscan` to test yours.
- **PC:** tested on Windows only. gantry also compiles on Linux, but it has not been tested there with a real adapter. macOS is untested.

## Getting started

**Already using Circle with flashy?** Your wiring stays as it is. You only need to replace the bootloader on your SD card and use `gantry` instead of flashy. See [How to switch](docs/moving-from-flashy.md#how-to-switch).

**New to this?** Follow these five steps.

### 1. Connect the serial adapter

You need a USB serial adapter with **3.3 V** signals. If your PC does not recognize it, install the driver for the adapter.

> [!WARNING]
> 5 V on a signal pin can damage the Pi. Unplug the Pi before you connect the wires, and count the pins carefully (see [pinout.xyz](https://pinout.xyz/)). Do not connect the serial adapter's power pin. Power the Pi from its own power supply, as usual.

| Serial adapter | Raspberry Pi |
|---|---|
| TX | GPIO15 / RXD (pin 10) |
| RX | GPIO14 / TXD (pin 8) |
| GND | GND (for example, pin 6) |
| DTR or RTS (optional, for `--reset`) | RUN, through a diode (cathode on the adapter side) |

On a Pi 5, the bootloader uses the debug UART connector instead of GPIO14 and GPIO15.

You can add the reset wire later (see [docs/wiring.md](docs/wiring.md)). Until then, leave out `--reset` in the examples, and turn the Pi off and on by hand instead. If `--reset` is the only option in a command, just turn the Pi off and on instead of running it.

### 2. Get Gantry

**On Windows,** download the zip file from the [latest release](../../releases/latest) and unpack it, for example to `C:\gantry`. It contains the five bootloader images (`kernel*.img`), `gantry.exe`, a script for the SD card and a small test application, so you do not need any build tools. `gantry.exe` and `make-sdcard.bat` are not signed, so Windows may show a warning the first time you run them. If it does, click "Run", or "More info" and then "Run anyway", depending on the warning.

**On Linux, or if you want to change Gantry,** build it yourself. Install the tools listed in [docs/building.md](docs/building.md#what-you-need). Then run this in the top folder of the repository (on Windows, in the UCRT64 shell of [MSYS2](https://www.msys2.org/)):

```sh
make
```

This puts the bootloader images and `gantry.exe` (on Linux, `gantry`) in `build/`. The test application is in `test/`.

### 3. Prepare the SD card

**If you have a card that already starts 64-bit Circle applications,** replace only its `kernel*.img` with the bootloader image of the same name (keep a copy of the old file).

**Otherwise,** use a card formatted as FAT32 or FAT16 (not exFAT). Do not use a card with Raspberry Pi OS, because the OS would no longer start.

On Windows, double-click `make-sdcard.bat` (if you built Gantry yourself, it is in `tools/`). It downloads the Raspberry Pi firmware and collects the files for all models in a folder named `sdcard`, next to the bootloader images. Copy everything in that folder to the root folder of the card.

The folder includes a `cmdline.txt` that makes the bootloader wait 2 seconds after a reset, so that the monitor has time to turn on. Delete the file if you do not want this.

To prepare the card by hand instead (for example, on Linux), copy only the files for your model to the root folder of the card:

- The [Raspberry Pi firmware](https://github.com/raspberrypi/firmware/tree/master/boot) (open each file and click "Download raw file"):
  - Pi 1 to 3, Zero and Zero 2: `bootcode.bin`, `start.elf` and `fixup.dat` (for a Zero 2, also `bcm2710-rpi-zero-2-w.dtb`)
  - Pi 4: `start4.elf`, `fixup4.dat` and the DTB for your model (`bcm2711-rpi-4-b.dtb` for a Pi 4 B)
  - Pi 5: `bcm2712-rpi-5-b.dtb`, `bcm2712d0-rpi-5-b.dtb` and `overlays/bcm2712d0.dtbo`
- The bootloader image for your model (see [Supported hardware](#supported-hardware)), from the zip file or `build/`
- A `config.txt` (not needed for a Pi 1, Zero or Pi 2 up to v1.1). The same file works for all the other models:

  ```ini
  arm_64bit=1

  [pi4]
  kernel=kernel8-rpi4.img
  ```

- Optionally, a `cmdline.txt` containing `loaderdelay=2000`. The bootloader then waits 2 seconds after a reset, so that the monitor has time to turn on and show the picture.

### 4. Check the connection

Find the name of your serial port: in Windows Device Manager, look under "Ports (COM & LPT)". It is the one that disappears when you unplug the adapter. The examples use `COM7`.

Put the SD card in the Pi and turn it on. If a monitor is connected, it shows `Waiting for gantry` when the bootloader is ready. Then open the Command Prompt or PowerShell and run this. If `gantry.exe` is not in a folder in your `PATH`, type the full path, for example `C:\gantry\gantry.exe`.

```
gantry.exe COM7 --sdinfo
```

If the connection works, you see the bootloader version, the Pi model and information about the SD card. If you see an error instead, look for it in [docs/troubleshooting.md](docs/troubleshooting.md).

### 5. Send a kernel

**No kernel yet?** Send the test application (for a Pi 4, use `gantry-test-rpi4-64.hex` instead). You see a new line every second until you press Ctrl+C:

```
C:\gantry\gantry.exe COM7 C:\gantry\test\gantry-test-rpi3-64.hex --reset --monitor
```

**To send your own kernel,** run this in the folder of your kernel, not in the folder with the bootloader images, which have the same names as your kernels. In 64-bit mode, Circle names the kernel `kernel8.img` for a Pi 3 and `kernel8-rpi4.img` for a Pi 4.

```
gantry.exe COM7 kernel8.img --reset --xferbaud:921600
```

`--xferbaud` sets the transfer speed. If 921600 does not work with your adapter, leave out this option, or run `gantry.exe COM7 --reset --baudscan` (without a kernel) to find a speed that works.

Keep the file name that the firmware uses (`kernel7.img`, `kernel8.img` and so on), because gantry takes the load address from it.

To see what the kernel sends to the UART, add `--monitor`:

```
gantry.exe COM7 kernel8.img --reset --xferbaud:921600 --monitor
```

gantry then stays open after starting the kernel and shows its output until you press Ctrl+C. The kernel keeps running after that.

Circle applications normally write their log to the screen. To see it with `--monitor`, you need [one setting in `cmdline.txt`](docs/controller.md#seeing-the-output-of-the-kernel).

## Usage

```
gantry PORT [SDOPERATION...] [KERNEL] [OPTION...]
```

`PORT` is your serial port, for example `COM7` (on Linux, for example `/dev/ttyUSB0`). `KERNEL` is a `kernel*.img` or an Intel HEX file. You can leave out `KERNEL`, for example to only reset the Pi (`--reset`) or to see the output of the kernel that is already running (`--monitor`).

gantry can send a kernel or use the SD card only while the bootloader is waiting. If a kernel is running, add `--reset`, or turn the Pi off and on first. Do not reset or turn off the Pi while the kernel is writing to the SD card.

| Option | Action |
|---|---|
| `--reset[:dtr\|rts]` | Reset the Pi first (needs the wire from DTR or RTS; default: `dtr`) |
| `--xferbaud:BAUD` | Set the transfer speed (default: the same as `--bootbaud`) |
| `--bootbaud:BAUD` | Set the speed at which the bootloader starts (default: 115200) |
| `--baudscan` | Only find the fastest speed for `--xferbaud` |
| `--monitor[:SECONDS]` | Show the output of the kernel after starting it (default: until you press Ctrl+C) |

| SD card operation | Action |
|---|---|
| `--sdinfo` | Show the Pi model, and the size and free space of the card |
| `--sdls[:REMOTE]` | List a folder (default: the root folder) |
| `--sdget:REMOTE[=LOCAL]` | Copy a file or folder to the PC (`=-` prints a file) |
| `--sdput:LOCAL=REMOTE` | Copy a file, or the contents of a folder, to the card |
| `--sdsync:LOCAL=REMOTE` | Copy a folder to the card, then delete files there that are not in `LOCAL` (without a backup) |
| `--sddel:REMOTE` | Delete a file or an empty folder |
| `--sdmv:OLD=NEW` | Rename or move a file or folder |
| `--sdmkdir:REMOTE` | Create a folder |
| `--force` | Allow operations that could stop the Pi from starting |

`REMOTE` is a path on the SD card and `LOCAL` is a path on the PC. Operations run in the order you write them, before the kernel is sent. If one of them fails, gantry does not send the kernel.

Without `--force`, gantry refuses to delete or rename the [main boot files](docs/controller.md#boot-files-and---force), or to replace the bootloader with another kernel. It does not check what you write to `config.txt`, `cmdline.txt` or the firmware files.

All commands here work in the Command Prompt and in PowerShell. If you use the MSYS2 shell or Git Bash, read [Paths on the SD card](docs/controller.md#paths-on-the-sd-card) first.

### Examples

> [!CAUTION]
> A mistake in `config.txt` can stop the Pi from starting the bootloader. If that happens, you have to put the card in your PC to repair the file, so always keep a copy of the old file.

To change `config.txt`, first copy it to the PC twice, once as a backup and once as a file to edit:

```
gantry.exe COM7 --reset --sdget:config.txt=config-old.txt --sdget:config.txt
```

After editing it, write it back, and reset the Pi to apply it:

```
gantry.exe COM7 --reset --sdput:config.txt=config.txt
gantry.exe COM7 --reset
```

For more examples, such as backing up the whole card, updating the bootloader or copying the data files of an application, see [docs/controller.md](docs/controller.md).

## Troubleshooting

Look for the message or the problem in [docs/troubleshooting.md](docs/troubleshooting.md). If it is not there, please [open an issue](../../issues).

## Limitations

- gantry works only with the Gantry bootloader. It cannot talk to the Circle bootloader, and Circle's sending tools (flashy and cflashy) cannot talk to the Gantry bootloader. Use the bootloader and gantry from the same version of Gantry.
- Writing to the SD card takes about 13 seconds per MB at 1500000 baud, and much longer at the default 115200 baud. If you need to copy a large amount of data for the first time, it is faster to put the card in your PC.
- File names on the SD card must be ASCII, each file can be up to 96 MB, and empty files cannot be written.
- `--monitor` only shows output. You cannot type anything to the kernel.
- A kernel that is loaded in one piece at the usual address can be up to about 7.5 MB (64-bit) or 8 MB (32-bit). A larger kernel must be linked at a higher address and sent as an Intel HEX file (see [Memory map](docs/bootloader.md#memory-map)). This does not work for a 32-bit kernel on a 64-bit bootloader.

## Documentation

| Document | Contents |
|---|---|
| [docs/wiring.md](docs/wiring.md) | Wiring diagram, and the wire for `--reset` |
| [docs/controller.md](docs/controller.md) | The `gantry` command: all options, SD card operations, backups, seeing the output of the kernel, more examples (including Circle's `make flash`) |
| [docs/bootloader.md](docs/bootloader.md) | `cmdline.txt` settings, starting an application from the SD card, kernel formats and memory map, the HDMI screen |
| [docs/troubleshooting.md](docs/troubleshooting.md) | What to do for each problem and message |
| [docs/moving-from-flashy.md](docs/moving-from-flashy.md) | For users of Circle and flashy: what gets better, what is different, how to switch |
| [docs/building.md](docs/building.md) | Building Gantry yourself, source folders |
| [test/README.md](test/README.md) | The test application and test scripts |
| [CHANGELOG.md](CHANGELOG.md) | What changed in each version |

## License

Gantry is released under the [MIT License](LICENSE). It includes or draws on the work of others:

- Gantry is inspired by two tools that come with Circle. One is its serial bootloader, a modified version of [bootloader07](https://github.com/dwelch67/raspberrypi) by David Welch (MIT). The other is cflashy by R. Stange, which adapts the main features of Flashy (version 1) by Brad Robinson. Gantry does not contain code from cflashy or Flashy.
- The SD card file system is [FatFs](http://elm-chan.org/fsw/ff/) R0.16 by ChaN, under its own BSD-style license.
- The screen font is made from [unscii-16](http://viznut.fi/unscii/) by viznut (public domain).
- The Windows version of gantry (`gantry.exe`) contains parts of the [MinGW-w64](https://www.mingw-w64.org/) runtime, under its own permissive license.

The notices for bootloader07, FatFs, unscii-16 and MinGW-w64 are in [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt). If you redistribute Gantry or its binaries, include this file and [LICENSE](LICENSE).
