# The Gantry bootloader

This document describes the part of Gantry that runs on the Raspberry Pi: its settings, which kernels it can start, and what the screen shows. For the models, see [Supported hardware](../README.md#supported-hardware). To set up the SD card, see [Prepare the SD card](../README.md#3-prepare-the-sd-card). If something does not work, see [troubleshooting.md](troubleshooting.md).

## Notes on the SD card

[Prepare the SD card](../README.md#3-prepare-the-sd-card) in README.md lists all the files that you need. Some details:

- **Pi 4:** use `kernel8-rpi4.img` for 32-bit kernels too. There is no 32-bit bootloader image (`kernel7l.img`). If your Circle application uses the FIQ, also copy `armstub8-rpi4.bin` and add `armstub=armstub8-rpi4.bin` under `[pi4]` in `config.txt` (see Circle's `boot/README`). 32-bit applications need this file too, not `armstub7-rpi4.bin`.
- **Pi 2 v1.2, 3 and Zero 2:** the 32-bit image `kernel7.img` also works, without `arm_64bit=1`, but it cannot start 64-bit kernels.

## Settings in cmdline.txt

The bootloader reads its settings from the command line that the firmware passes to it, as Circle does. Write them in `cmdline.txt` on the SD card, all on one line and separated by spaces. Circle applications ignore options that they do not know, so an application can share the same `cmdline.txt`.

### loaderdelay

`loaderdelay=<ms>` sets how long the bootloader waits after a reset, between showing the screen and starting to wait for gantry. Without it, there is no delay. The maximum is 5000, and larger values count as 5000.

A reset makes the monitor lose its picture for a while (about 3 seconds on the monitor used for testing). The delay gives it time to come back, so that you can see the screen before a transfer starts. About 2000 is a good value.

### loaderapp

`loaderapp=<path>` starts an application from the SD card, for example `loaderapp=/app.img`. After a reset (and after `loaderdelay`, if set), the bootloader waits 2 seconds for gantry. If gantry does not connect, it loads the file and starts it. Your application then starts by itself when the Pi gets power, without a PC, while the bootloader stays on the card.

If gantry connects in time, the application does not start, and the bootloader waits for commands as usual. For how to connect in time, see [Returning to the bootloader](controller.md#returning-to-the-bootloader). The application starts only once after a reset, and never after gantry has connected or after an error.

- **Path:** it must start with `/`, and it must not contain spaces or characters outside 0x21 to 0x7E.
- **File format:** a `kernel*.img` that is not compressed.
- **32-bit or 64-bit:** the file name decides, without its folder and extension. Upper and lower case are the same.

  | Name | The application is |
  |---|---|
  | `kernel`, `kernel7`, `kernel8-32`, `kernel7l` (`kernel7.img`, `kernel7.bin` and so on) | 32-bit |
  | `kernel8`, `kernel8-rpi4`, `kernel_2712` | 64-bit |
  | Any other name (`/app.img`, for example) | The same as the bootloader image |

  You can keep the name that the Circle build gives the file, if you put it in a folder (`loaderapp=/app/kernel7.img`, for example). Do not use such a name in the root folder, because the firmware may start the file instead of the bootloader.
- **Which images can start it:** the same rules as for a kernel sent by gantry (see [32-bit and 64-bit kernels](#32-bit-and-64-bit-kernels)).
- **Maximum size:** the same as for a kernel that is loaded in one piece (see [Memory map](#memory-map)).

If the bootloader cannot start the application (no such file, file too large and so on), it shows the reason in the log and waits for gantry. It also sends the reason to the next gantry that connects, so you can find it without a monitor.

## Kernels it can start

- **Format:** Intel HEX, or a `kernel*.img` that is not compressed (see [KERNEL](controller.md#kernel)). Normally, link the kernel at the address where the firmware would load it: 0x80000 for 64-bit, 0x8000 for 32-bit. For a larger kernel, see [Memory map](#memory-map).
- **Start address:** the one in the start address record (type 03 or 05), if there is one. Otherwise 0x80000, or 0x8000 if the data starts below 0x80000 or the bootloader image is 32-bit.
- **State at the start:** x0 to x3 (or r0 to r3) are passed on as they came from the firmware. A 64-bit kernel starts at the exception level that the firmware set (normally EL2). The MMU and the data cache are off, and the instruction cache is as the firmware left it. The UART is set back to the start speed.
- **DTB:** the bootloader does not handle the DTB. If the SD card has the `.dtb` file for the model, the kernel receives the address where the firmware put the DTB in x0 (r2 for 32-bit, and also at address 0xF8 for 64-bit). The bootloader does not protect the DTB, but a normal kernel does not reach that far.

### Memory map

These addresses can be written (physical addresses as seen from the ARM):

| Address | Use |
|---|---|
| Lower limit to 0x007FFFFF | Kernel. The lower limit is 0x80000 in the Pi 5 image and 0x8000 in the others |
| 0x00820000 to 0x07FEFFFF | Kernel (about 120 MB) |
| 0x08000000 to the end of the RAM | Kernel (the end depends on the model, the amount of RAM and `gpu_mem`) |

These cannot be written: the area below the lower limit (used by the firmware), the bootloader (0x00800000 to 0x0081FFFF) and the stack (0x07FF0000 to 0x07FFFFFF). A record for one of these is rejected with `address 0x<address> not writable`. Addresses above 4 GB cannot be written either, because Intel HEX addresses have 32 bits. The bootloader does not check whether an address is beyond the end of the RAM.

A kernel that is loaded in one piece can be up to 7.5 MB from 0x80000 (64-bit), or 8160 KB from 0x8000 (32-bit). For a larger kernel, link it at 0x820000 or higher (up to about 120 MB), or at 0x8000000 or higher (up to the end of the RAM). Send it as an Intel HEX file with a start address record, because gantry always sends an `.img` to 0x80000 or 0x8000. This does not work for a 32-bit kernel on a 64-bit image, because the bootloader takes a kernel with a start address of 0x80000 or higher as 64-bit.

On a model with 256 MB of RAM, the bootloader does not work if `gpu_mem` is larger than 128 MB, because its stack is then outside the RAM.

### 32-bit and 64-bit kernels

**The 64-bit images for the Pi 2 v1.2, 3, Zero 2 and 4** (`kernel8.img` and `kernel8-rpi4.img`) also start 32-bit kernels. A kernel with a start address below 0x80000 counts as 32-bit.

- The bootloader goes down to AArch32 at EL1 and starts the kernel in SVC mode. The firmware starts a 32-bit kernel in HYP mode. 32-bit Circle applications leave HYP mode for SVC mode anyway, so they work either way. Features that need HYP mode, such as KVM in Linux, do not work.
- As with the firmware, the kernel receives r0 = 0, r1 = 0xC42 and r2 = the address of the DTB. The DTB is the one that the firmware prepared for a 64-bit start.
- As with the firmware, each of the other cores waits until an address is written to its mailbox 3.

**The Pi 5 image** starts only 64-bit kernels.

**The 32-bit images** (`kernel.img` and `kernel7.img`) cannot start 64-bit kernels.

The bootloader first looks at the file name, with the same rules as for [loaderapp](#loaderapp) (`kernel8.hex` means 64-bit, for example). If it cannot start such a kernel, it rejects it before the transfer with `this bootloader cannot start a 64-bit kernel` (or `32-bit`). For other names, it looks at the addresses.

## The HDMI screen

The screen appears about 2 seconds after a reset. It replaces the rainbow screen of the firmware, so you do not see that. After a kernel is started, the screen stays until the kernel sets up its own.

The resolution is that of the monitor, up to 1920x1080. Nothing is shown if the screen is too small, or if there is no monitor and no screen can be set up.

### Parts of the screen

| Row | Name | Contents |
|---|---|---|
| 0 | Title line | A blue bar with the name, the version, the image name, and 32-bit or 64-bit. The current speed is at the right end, with the RX and TX lamps to its left |
| 1 | Board line | Model, revision number, SoC, RAM, GPU memory, date of the firmware |
| 2 | Health line | ARM clock, maximum ARM clock, SoC temperature, power state. The temperature and the power state are updated every second |
| 3 | Settings line | UART clock, start speed (`boot <speed> baud`; gantry's `--bootbaud` must match it), screen size, `loaderdelay` |
| 5 | Status line | What the bootloader is doing now |
| 6 | Progress bar | Progress of a transfer or an SD card operation, with the percentage at the left end (` 54%`, for example) |
| 8 and below | Log | One entry for each event. A long entry continues on the next row. After the last row, the log starts again at row 8 |

On a small screen, long lines at the top continue on the next row, and everything below moves down.

**RX and TX lamps:** they show the traffic on the serial line. Without traffic, they stay dark blue.

| Lamp | Meaning |
|---|---|
| RX is green | Receiving characters from gantry |
| RX is white on red | A character was damaged or lost. This stays for 2 seconds. The speeds may differ, or there may be a bad contact or noise |
| TX is yellow | Sending to gantry |

The lamps do not light during `loaderdelay`. To find out why there is no connection, see ["No answer from the bootloader"](troubleshooting.md#no-answer-from-the-bootloader-at-115200-baud).

**Power state in the health line:** `power OK` if there is nothing to report. Otherwise `under-voltage`, `ARM frequency capped`, `throttled` or `soft temperature limit`. Each is followed by `now` in red if it is happening now, or by `earlier` in yellow if it happened since the Pi was turned on. If there is a power problem at the start, gantry shows it too.

### Status line

Most status lines just say what is being done, such as `Loading <name>` or `Reading <path>`. These are the ones to know:

| Status line | Color | Meaning |
|---|---|---|
| `Ready for gantry in <seconds> s` | White | Waiting for the time set with `loaderdelay` |
| `Waiting for gantry` | Cyan | Ready for the next command |
| `Waiting <seconds> s for gantry, then starting <path>` | Cyan | Waiting before starting the `loaderapp` application |
| `Writing (do not power off) <path>` | Yellow | Writing to the SD card. Do not turn off the power. This also applies to all other yellow lines (`Deleting …`, `Renaming …`, `Creating …`) |
| `Started` | Green | The kernel was started |
| `Speed check failed, waiting for gantry` | White | This speed did not work for `--baudscan`. This is normal, and gantry goes on with the next speed |
| `Error, waiting for gantry` | Red | The log says what the error was. The progress bar shows how far it got |

### Log

The log shows results, errors and warnings. Each line starts with the time in seconds since the Pi was turned on. Green is success, yellow is a warning, and red is an error. gantry prints the same results on the PC.

## SD card error numbers

**`SD card error <number>`** is an error of the card or the SD card controller. The number is the type of error × 100 + the number of the SD command that failed (0 if no command was involved).

| Type | Meaning |
|---|---|
| 1 | No card |
| 2 | The controller did not finish its reset |
| 3 | The clock did not become stable |
| 4 | Command timeout (the card did not answer) |
| 5 | Command error |
| 6 | Data error or data timeout |
| 7 | The card did not become ready |
| 8 | The controller is too old (before SDHCI 3.0) |
| 9 | The data buffer of the controller stayed out of step |

**`file system error <number>`** is an error of the file system. The number is the `FRESULT` value of FatFs. 13 means that there is no FAT file system on the card.
