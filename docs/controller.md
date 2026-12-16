# The Gantry controller

This document describes all options of `gantry`, the command-line tool for the PC. To set everything up for the first time, see [Getting started](../README.md#getting-started). If something does not work, see [troubleshooting.md](troubleshooting.md).

```
gantry PORT [SDOPERATION...] [KERNEL] [OPTION...]
```

`gantry` without arguments shows a short help and its version.

## Returning to the bootloader

After a kernel has started, the bootloader is no longer running. To send the next kernel (or a corrected version of the same one) or to work with the SD card, reset the Pi so that the bootloader starts again from the SD card.

- **With `--reset`:** gantry first turns on the adapter's DTR for 100 ms, which resets the Pi. Connect DTR to the RUN pin of the Pi through a diode (see [Wiring](wiring.md)). This works whatever the Pi is running. If the bootloader is already waiting, it just starts again, and this does no harm.
- **By hand:** without this wire, turn the power of the Pi off and on (or press the switch on the RUN pin, if you added one), and then start gantry.

gantry waits up to 15 seconds for the bootloader, including the time set with `loaderdelay` in `cmdline.txt`.

If you use [loaderapp](bootloader.md#loaderapp), the bootloader waits only 2 seconds before it starts the application. With `--reset` and a kernel or an SD card operation, gantry connects in time. Without the wire, start gantry first, and then turn on the Pi within about 10 seconds.

## Options

PORT and KERNEL can come before, between or after the options. Upper and lower case are the same in option names.

### PORT

On Windows, for example `COM7` or `COM12`. On Linux, for example `/dev/ttyUSB0`.

### KERNEL

- **A name that ends in `.img`** is a binary kernel. gantry sends it to the address where the firmware would load a kernel with that name. Only the seven names in the table below are allowed. You can send the `kernel*.img` made by the Circle build as it is, unless you build with `GZIP_KERNEL = 1`. gantry stops with an error if the image is compressed with gzip, because the bootloader cannot decompress it. In that case, send a hex file instead (`make kernel8.hex`, for example).

  | Name | Address |
  |---|---|
  | `kernel.img`, `kernel7.img`, `kernel8-32.img`, `kernel7l.img` | 0x8000 |
  | `kernel8.img`, `kernel8-rpi4.img`, `kernel_2712.img` | 0x80000 |

- **Any other name** is an Intel HEX file. Before sending it, gantry checks the whole file: the form of each line, the checksums, the types and lengths of the records, the EOF record, and that the start address is inside the data.

### --reset[:dtr|rts]

Resets the Pi first (see [Returning to the bootloader](#returning-to-the-bootloader)). The value is the line of the adapter that is connected to the RUN pin of the Pi. `--reset` is the same as `--reset:dtr`.

Without a kernel and without SD card operations, `gantry PORT --reset` only resets the Pi.

### --xferbaud:BAUD

The speed for transfers (kernels and SD card operations). The default is the same as `--bootbaud`. If it is different, gantry changes the speed before it sends anything. If the change fails, gantry shows a warning and goes on at the `--bootbaud` speed.

- **Upper limit:** 3000000 with the bootloader images `kernel8.img` and `kernel8-rpi4.img`. With the other bootloader images, 1500000 while the HDMI screen is shown.
- **Lower limit:** use more than 1.25 times the `--bootbaud` speed (more than 144000 for 115200). gantry accepts a lower speed, even one below `--bootbaud`, but shows a warning. After SD card operations, or if gantry is stopped in the middle, the next gantry cannot bring the bootloader back to the `--bootbaud` speed. It then needs `--reset` or a reset by hand. This does not matter after a kernel has started.

### --bootbaud:BAUD

The start speed of the bootloader, which is its speed after a reset. gantry opens the port at this speed. The default is 115200 (`BOOTBAUD_DEFAULT` in `config.mk` when gantry was built).

### --baudscan

Tests which speeds work with your PC, adapter and bootloader, instead of sending a kernel. You cannot use it together with a kernel, SD card operations, `--monitor` or `--xferbaud`.

gantry tries 11 speeds from 230400 to 3000000, and checks for each one that data comes back from the bootloader unchanged. It tries all of them even if one fails, because some adapters work at a high speed but not at some of the lower ones. This takes about 10 seconds.

At the end, gantry prints `Fastest that worked: <speed> baud (--xferbaud:<speed>)`.

### --monitor[:SECONDS]

After starting the kernel, gantry shows what the kernel sends to the UART, until you press Ctrl+C or for the given number of seconds. See [Seeing the output of the kernel](#seeing-the-output-of-the-kernel).

## Seeing the output of the kernel

To send a kernel and show its output until you press Ctrl+C:

```
gantry.exe COM7 kernel8.img --reset --xferbaud:921600 --monitor
```

To show the output for 30 seconds and write it to a file:

```
gantry.exe COM7 kernel8.img --reset --xferbaud:921600 --monitor:30 > serial.log
```

To show the output of the kernel that is already running:

```
gantry.exe COM7 --monitor
```

The kernel keeps running after gantry has ended. Each line starts with the time of the PC (`14:03:22.123`).

**Circle applications** normally write their log to the screen. To see it here, add `logdev=ttyS1` (`logdev=ttyS11` on a Pi 5) to the line in `cmdline.txt` on the SD card (create the file if there is none), and reset the Pi.

- **Speed:** gantry reads at the `--bootbaud` speed. If the kernel uses another speed, start it without `--monitor`, and then run `gantry.exe COM7 --bootbaud:<speed of the kernel> --monitor`.
- **The first moment:** what the kernel sends within about 10 ms after its start can be lost.
- **Whole lines:** a line is shown only when its line feed arrives. The last text before a crash can be missing if it has no line feed.
- **SD card operations:** without a kernel in the same command, `--monitor` does nothing after them.
- **Linux and macOS:** opening the port may reset the Pi if DTR or RTS is connected to RUN (untested).

### Using a terminal program

You need a terminal program if you want to type something to the kernel.

> [!IMPORTANT]
> If DTR or RTS is connected to RUN (for `--reset`), opening the port can hold the Pi in reset. PuTTY turns on both lines when it opens the port, and so does Tera Term with its default settings. The kernel stops and nothing is shown. When you close the port, the Pi starts again with the bootloader.

To avoid this, use a terminal program that can keep DTR and RTS off, or disconnect the wire from RUN before you open the port. Without this wire, any terminal program works.

Only one program can use a COM port at a time on Windows, so open the port after gantry has ended, and close it before you use gantry again.

## SD card operations

These operations read and write files on the first FAT partition (FAT12, FAT16 or FAT32, not exFAT) of the SD card in the Pi. You can replace `kernel*.img`, `config.txt`, `cmdline.txt` and other files without moving the card to your PC.

- gantry does the operations in the order in which you write them, up to 32 at a time.
- If you also give a kernel, gantry sends it after all operations. If one of them fails, the kernel is not sent.
- Afterward, the bootloader keeps waiting for commands. If you have written the bootloader, `config.txt` or `cmdline.txt`, reset the Pi to apply the change (`gantry PORT --reset`).
- Files can be up to 96 MB each. Empty files cannot be written.

> [!WARNING]
> On an untested model (see [Supported hardware](../README.md#supported-hardware)), [back up the card](#backups) before you use an operation that writes.

### Paths on the SD card

- Paths can have up to 255 ASCII characters, without `:`. Upper and lower case are the same.
- The `/` at the start can be left out, and `\` works like `/`.
- **In the MSYS2 shell or Git Bash, leave out the `/` at the start.** The shell changes a path that starts with `/` to a Windows path (`/kernel8.img` to `C:/msys64/kernel8.img`, for example). If you need the root folder (`--sdget:/=card-backup`), run `export MSYS_NO_PATHCONV=1` first. Then write paths on the PC as `C:/…` and not as `/c/…`. Always use `/` in paths on the PC too, because the shell removes `\`. The Command Prompt and PowerShell do not have this problem.
- A name that ends with `.` or a space cannot be written, deleted or renamed.
- The name `GANTRY.TMP` cannot be written, because the bootloader uses it when it replaces a file.

### --sdinfo

Shows the model of the Pi, the date of its firmware, and the size and free space of the card.

### --sdls[:REMOTE]

Lists a folder, or the root folder if you leave out REMOTE. Each entry is one line with the date and time, the attributes, the size and the name:

```
  2026-12-10 14:03:22  -a---       90000  a.bin
  ---------- --:--:--  d----       <DIR>  old/
```

- **Date and time:** as stored on the card, without a time zone and in steps of 2 seconds. Files from tools that do not store a time show `---------- --:--:--`.
- **Attributes:** in the same order as Mode in PowerShell: `d` folder, `a` archive, `r` read-only, `h` hidden, `s` system.
- **Size:** in bytes, or `<DIR>` for a folder.
- **Name:** a folder has `/` at the end.

The last line is `Listed    <folder>/ (<number> entries)`.

### --sdget:REMOTE[=LOCAL]

Copies REMOTE from the SD card to LOCAL on the PC. If you leave out LOCAL, gantry uses the file name of REMOTE in the current folder. The first `=` separates REMOTE and LOCAL.

- If LOCAL already exists, it is replaced without asking.
- **LOCAL is `-`:** gantry prints the contents after the result line instead of writing a file. `--sdget:config.txt=-` shows `config.txt`, for example. This is meant for text files, and folders are not allowed.
- **REMOTE is a folder:** gantry copies everything in it, with the same structure, into the folder LOCAL. It creates LOCAL if needed, but the folder above it must exist. For the root folder, write `--sdget:/=<folder>` (you cannot leave out LOCAL).

### --sdput:LOCAL=REMOTE

Copies LOCAL from the PC to REMOTE on the SD card. The last `=` separates LOCAL and REMOTE.

- **Spaces:** if a path contains spaces, put the whole option in quotes, for example `"--sdput:C:\my files\a.png=a.png"`.
- **The same file is already there:** if the size and the CRC-32 are the same, nothing is sent or written. gantry shows `Unchanged <REMOTE> (<size> bytes)`.
- **A new file:** the folder must exist. Create it with `--sdmkdir` if needed.
- **Replacing a file:** the bootloader writes the new data to `GANTRY.TMP` in the same folder and reads it back. It deletes the old file and gives `GANTRY.TMP` its name only if the data is correct. The card therefore needs free space for the whole new file. If the power fails before the last step, the old file is normally still there. If it fails during the last step, which is very short, only `GANTRY.TMP` may be left (see [The Pi no longer starts](troubleshooting.md#the-pi-no-longer-starts-after-you-changed-files-on-the-sd-card)).

**The bootloader.** If REMOTE is a `kernel*.img` in the root folder, LOCAL must be the Gantry bootloader image for that name (see [Boot files and --force](#boot-files-and---force)).

**Folders.** If LOCAL is a folder, gantry copies everything in it, with the same structure, into the folder REMOTE, in the order of the names. `--sdput:assets=assets` copies `assets\a.png` to `/assets/a.png`, for example.

- Folders that do not exist on the card are created, but the folder above REMOTE must exist.
- Files with the same name are replaced if the contents differ. Other files on the card are not deleted.
- Empty files are skipped with a warning.
- gantry checks all files before it uses the card. If one check fails, nothing is written. If it stops later, the files before that point have been written.

### --sdsync:LOCAL=REMOTE

Makes the folder REMOTE on the SD card the same as the folder LOCAL on the PC. It works only in this direction, and LOCAL must be a folder.

gantry first copies the files as `--sdput` does for a folder, writing only those that have changed. It then deletes the files and folders in REMOTE that are not in LOCAL, and shows a `Deleted …` line for each. **There is no backup of the deleted files.**

- These are not deleted, and neither are the folders that contain them. gantry shows `Warning: not deleting …`:
  - names with characters outside 0x20 to 0x7E
  - files and folders with the read-only or system attribute
- An empty file in LOCAL is not written, but a file with the same name on the card is not deleted.
- REMOTE cannot be the root folder (`/`), because this would delete everything on the card that is not in LOCAL. Use `--sdput` for the root folder.
- If it stops in the middle, everything before that point has been done.

### --sddel:REMOTE

Deletes a file or an empty folder.

### --sdmv:OLD=NEW

Renames or moves a file or folder on the card. The first `=` separates OLD and NEW. NEW must not exist yet.

### --sdmkdir:REMOTE

Creates a folder, with the current time of the PC. The folder must not exist yet.

### Boot files and --force

Without `--force`, gantry refuses:

- **to delete or rename** these files in the root folder: `bootcode.bin`, `start.elf`, `fixup.dat`, `start4.elf`, `fixup4.dat`, `config.txt`, `cmdline.txt`, `*.dtb` and `kernel*.img`. It also refuses to rename another file to one of these names. Files in other folders are not protected, such as `overlays/bcm2712d0.dtbo` of a Pi 5.
- **to write** a `kernel*.img` in the root folder that is not the Gantry bootloader for that name.

It does not check what you write to `config.txt`, `cmdline.txt` or the firmware files.

With `--force`, gantry does these things anyway. You need this, for example, if the firmware should start a Circle application directly from the SD card.

## Backups

gantry does not keep a copy of files that you replace or delete. If you need the old contents, copy them to the PC first with `--sdget` (see the [example in README.md](../README.md#examples)).

To copy the whole card to a folder on your PC (about 50 seconds for a card with 5.7 MB of files):

```
gantry.exe COM7 --reset --xferbaud:1500000 --sdget:/=card-backup
```

To restore it, use `--sdput:card-backup=/`. Only files that have changed are written, and files that were added after the backup stay on the card. If the card also had other `kernel*.img` files, such as old Circle bootloaders, add `--force`.

The backup stops with an error at a file that is larger than 96 MB or whose name is not ASCII. Back up such a card on your PC.

## Errors and exit codes

For what the messages mean and what to do, see [troubleshooting.md](troubleshooting.md).

After an error, gantry stops with exit code 1. After a warning, it goes on, and the exit code does not change. Errors and warnings of gantry itself go to standard error. Everything else, including what the bootloader reports, goes to standard output.

## Examples

These examples are for a Pi 3. For a Pi 4, write `kernel8-rpi4.img` instead of `kernel8.img`. Without the wire for `--reset`, leave out `--reset` and turn the Pi off and on by hand.

### Updating the bootloader

Use the gantry that you have now, not the new one, because the new one may not work with the old bootloader. Replace `C:\gantry-new` with the folder of the new version. The second command starts the new bootloader:

```
gantry.exe COM7 --reset --sdput:C:\gantry-new\kernel8.img=kernel8.img
gantry.exe COM7 --reset
```

This replaces only the image for a Pi 3. If you also use the card in other models, replace their images at the same time. For a Pi 4, for example, add `--sdput:C:\gantry-new\kernel8-rpi4.img=kernel8-rpi4.img` to the first command.

From now on, use the new gantry. If you no longer have the old one, put the SD card in your PC and copy the new image to it.

### Starting an application without a PC

First, copy `cmdline.txt` to the PC. If gantry says `no such file or folder`, the card has none. Create an empty `cmdline.txt` on the PC instead.

```
gantry.exe COM7 --reset --sdget:cmdline.txt
```

Add `loaderapp=/app.img` to the line in this file (see [loaderapp](bootloader.md#loaderapp)). Then copy the file to the folder of your application, and run this there to write both to the card. Do not run it in the folder with the bootloader images, because its `kernel8.img` is the bootloader:

```
gantry.exe COM7 --reset --xferbaud:921600 --sdput:cmdline.txt=cmdline.txt --sdput:kernel8.img=app.img
```

To try it, reset the Pi. The application starts after 2 seconds (plus the `loaderdelay` time, if you set one), because `--reset` alone does not connect to the bootloader:

```
gantry.exe COM7 --reset
```

For a 32-bit application on a 64-bit bootloader, create the folder with `--sdmkdir:app`, use `/app/kernel7.img` instead of `/app.img`, and write your 32-bit `kernel7.img` instead of `kernel8.img` (`--sdput:kernel7.img=app/kernel7.img`).

You can still send kernels from the PC (see [Returning to the bootloader](#returning-to-the-bootloader)).

### Copying the data files of an application

This copies the contents of the folder `assets` (pictures, sounds and so on) to `/assets` and then sends the kernel. After the first time, only files that have changed are written.

```
gantry.exe COM7 --reset --xferbaud:921600 --sdput:assets=assets kernel8.img
```

To also delete the files on the card that you have deleted on the PC, use `--sdsync:assets=assets` instead of `--sdput`.

### Using make flash of Circle

`make flash` does not work with the original `Rules.mk`, because its flash rule always passes options that gantry does not have (`--flashBaud`, `--userBaud` and `--reboot:<string>`). Two changes are needed:

1. In `Rules.mk`, change the command of the flash rule to `$(FLASHY) $(SERIALPORT) $(FLASHYFLAGS) $(TARGET).hex`.
2. Set `USEFLASHY = 0` in `Config2.mk` (`configure` overwrites `Config.mk`), or on the command line as below. If it is empty, Circle ignores `FLASHY` and uses its Python script `flasher.py`.

This then builds the hex file and sends it. If you put these variables in `Config2.mk` (without the quotes), `make flash` is enough:

```sh
make flash USEFLASHY=0 SERIALPORT=COM7 FLASHY=C:/gantry/gantry.exe FLASHYFLAGS="--reset --xferbaud:921600"
```

The path for `FLASHY` must be written with `/` and without spaces. `FLASHBAUD`, `USERBAUD` and `REBOOTMAGIC` no longer have an effect on `make flash`.
