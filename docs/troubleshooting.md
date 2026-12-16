# Troubleshooting

Look for the message or the problem below. Replace COM7 in the examples with the name of your serial port.

## "Cannot open COM7"

If the message says `no such port`, use one of the ports that gantry lists on the next line. If it says `Access is denied` or `Close the program that uses COM7`, another program is using the port, such as a terminal program, or gantry with `--monitor` in another window. Close it. If gantry says `No serial ports on this PC`, check that the adapter is plugged in and that its driver is installed.

## "No answer from the bootloader at 115200 baud"

**First,** turn the Pi off and on, wait a few seconds, and try again. The kernel that you sent last may still be running. If this helps, use `--reset` or turn the Pi off and on before each transfer. If you use `loaderapp`, start gantry first and then turn on the Pi, because the application starts after 2 seconds.

**If there is still no answer,** check that the port is the one of your adapter (see [Check the connection](../README.md#4-check-the-connection)). Then check the wires. TX and RX are easy to swap: the adapter's TX goes to pin 10 of the Pi, and RX goes to pin 8. GND must be connected too.

**If you have a monitor,** look at the status line (the line above the progress bar). If it does not say `Waiting for gantry`, the bootloader is not running (see [Nothing on the monitor](#nothing-on-the-monitor-or-only-the-rainbow-screen)). If it does, run gantry and watch the RX lamp at the top right:

| RX lamp | What to check |
|---|---|
| Does not light | The port, and the wire from the adapter's TX |
| Green | The wire to the adapter's RX |
| Red | The GND wire, and loose contacts. If `boot <speed> baud` at the top of the screen is not 115200, also set `--bootbaud` to that speed |

**Without a monitor,** also check the files on the SD card (see [Prepare the SD card](../README.md#3-prepare-the-sd-card)).

**If only `--reset` does not work,** check the wire to RUN (see [Wiring](wiring.md)). If it is connected to RTS and not to DTR, use `--reset:rts`.

## Nothing on the monitor, or only the rainbow screen

If `--sdinfo` works, the bootloader is running, and only the display has a problem. Otherwise, the bootloader has probably not started:

- Check the firmware files, the name of the image and `config.txt` on the SD card (see [Prepare the SD card](../README.md#3-prepare-the-sd-card)). A Pi 4 needs the `kernel=` line and its `.dtb` file.
- If the ACT LED keeps blinking in the same pattern, the firmware cannot find a file. The Raspberry Pi documentation explains the patterns.

After a reset, it is normal that the monitor shows nothing for a few seconds. [loaderdelay](bootloader.md#loaderdelay) can make the bootloader wait for it.

## "This gantry … does not work with bootloader …"

The bootloader on the SD card and gantry are from different versions of Gantry. Use both from the same zip file or the same build. The next line of the message says how to do this.

## "the bootloader refused the path: /C:/msys64/…"

The MSYS2 shell has changed the path on the SD card to a Windows path. Leave out the `/` at the start of the path. For the root folder, see [Paths on the SD card](controller.md#paths-on-the-sd-card).

## Nothing happens after "Starting the kernel"

- Check that the kernel was built for your Pi model and for the right number of bits (`RASPPI` and `AARCH` in Circle's `Config.mk`).
- On a Pi 4, an application that uses the FIQ needs `armstub8-rpi4.bin` on the SD card (see [Notes on the SD card](bootloader.md#notes-on-the-sd-card)). Without it, a 32-bit Circle application stops without a message.
- gantry shows the output of the kernel only with `--monitor`. If `--monitor` shows nothing from a Circle application, its log goes to the screen (see [Seeing the output of the kernel](controller.md#seeing-the-output-of-the-kernel)).
- If the output is garbled, the kernel uses a speed other than 115200 (see "Speed" in the same section).

## The kernel stops when you open a terminal program

The wire for `--reset` is connected, and the terminal program holds the Pi in reset. Use gantry's `--monitor` instead, or see [Using a terminal program](controller.md#using-a-terminal-program).

## "transferring at 115200 baud instead", or the data was damaged

`transferring at 115200 baud instead` means that gantry could not switch to the speed that you gave with `--xferbaud`, so it goes on at the slower speed. Damaged data gives messages such as `the data was damaged on the way`, `bad record checksum`, `characters lost` and `framing error`. Usually, the speed that you gave with `--xferbaud` does not work with your PC, adapter and wiring. Use `--baudscan` to find one that does.

## The loaderapp application does not start

- If the application cannot be started, the screen and the next gantry that connects show the reason (`loaderapp: <reason>: <path>`).
- If there is no such message, check `cmdline.txt`. Everything must be on one line and separated by spaces, as in `loaderdelay=2000 loaderapp=/app.img`. The change takes effect after a reset.
- If anything arrives on the UART during the first 2 seconds, for example from a terminal program, the bootloader takes it for gantry and does not start the application.

## "Warning: the Pi reports …"

`now` means that the problem is happening now, and `earlier` means that it happened at some time since the Pi was turned on.

- **`under-voltage`:** the Pi does not get enough power. Use a better power supply or USB cable. Low voltage can cause errors in transfers and on the SD card.
- **`ARM frequency capped`, `throttled` or `soft temperature limit`:** the Pi has slowed itself down, usually because it is too hot or does not get enough power. Check the power supply, and cool the Pi if it is hot (the screen shows the temperature).

## The Pi no longer starts after you changed files on the SD card

Put the SD card in your PC and repair the file that you changed.

- **`config.txt`:** copy your backup to the card and name it `config.txt` (in the example in README.md, the backup is `config-old.txt`). If you have none, see [Prepare the SD card](../README.md#3-prepare-the-sd-card).
- **The bootloader (`kernel*.img`):** copy the right image to the card, from the zip file or from `build/`.
- **The file is missing, and there is a `GANTRY.TMP`:** the power failed while gantry was replacing the file. Rename `GANTRY.TMP` to the name of the missing file.

## Other messages

| Message | Meaning |
|---|---|
| `Transfer error: address … not writable` | The kernel has data where the bootloader cannot write (see [Memory map](bootloader.md#memory-map)) |
| `this bootloader cannot start a 64-bit kernel` (or `32-bit`) | See [32-bit and 64-bit kernels](bootloader.md#32-bit-and-64-bit-kernels) |
| `SD card error …` or `file system error …` | See [SD card error numbers](bootloader.md#sd-card-error-numbers) |
| `Not writing …`, `Not deleting …`, `Not moving …` | gantry stopped before it changed this file. The message says why |
| `there is no folder … on the SD card` | Make the folder first. `--sdmkdir` makes one folder at a time, so start with the one at the top |
| `the card or the folder is full` | There is no free space, or no room for another name. On FAT12 and FAT16, the root folder has a fixed number of entries, and long names use more of them |
| `… is no longer on the SD card; the new data is in …/GANTRY.TMP` | Replacing the file stopped at the last step. Rename `GANTRY.TMP` with `--sdmv`. For a boot file, also add `--force`. Do not turn off the Pi before that |
| `Warning: after --xferbaud …, the next gantry may need --reset` | The transfer works. The next gantry may not reach the bootloader without a reset (see [--xferbaud](controller.md#--xferbaudbaud)) |

## Something else?

Please [open an issue](../../../issues) with the command, the complete output of gantry, and the output of `--sdinfo`.
