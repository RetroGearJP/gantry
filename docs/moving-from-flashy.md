# Moving from flashy to Gantry

**Sending a kernel takes about the same time. What you save is the work around it.** You no longer have to take out the SD card to change a file on it, or rebuild the bootloader each time you want a different speed. With one extra wire, you do not have to reset the Pi by hand either. This wire is optional: without it, you use Gantry in the same way as flashy.

In this document, "flashy" means the bootloader in Circle's `tools/bootloader` together with the PC tools `tools/cflashy` and `tools/flashy`. Where only the Node.js tool in `tools/flashy` is meant, it is called `flashy.js`.

[Flashy version 2 and later](https://github.com/toptensoftware/flashy) is a separate project and is not compared here. It shares some features with Gantry, such as changing the speed without a rebuild, sending `.img` files and (version 3) working with the SD card.

## When to stay with flashy

Stay with flashy if you:

- use macOS or Linux (Gantry is tested only on Windows)
- use a model other than the Pi 3 and 4 (Gantry is untested there)
- want to use `make flash` without changing any of Circle's files

## What gets better

| Task | flashy | Gantry |
|---|---|---|
| Send a kernel | Send a hex file (`make flash` makes it for you) | Send `kernel8.img` and so on as `make` built it (hex files also work) |
| Stop the running kernel and send the next one | Reset the Pi by hand first (or use `--reboot`, if the application supports the reboot signal) | Use `--reset` (needs [one extra wire](wiring.md)). It works whatever is running |
| Change the transfer speed | Rebuild the bootloader and write it to the SD card | Add an option such as `--xferbaud:921600` when you send |
| Find out which speeds work | Rebuild the bootloader for each speed and try it | `--baudscan` tests them in about 10 seconds |
| Change between 32-bit and 64-bit kernels | Change the SD card too (put it in the PC, and edit `config.txt` and so on) | Just send the kernel (Pi 2 v1.2, 3, Zero 2 and 4) |
| Change files on the SD card | Take the card out and put it in the PC | Write them while the card stays in the Pi (see [SD card operations](controller.md#sd-card-operations)) |
| See the progress | On the PC only | On the PC and on a monitor connected to the Pi (see the [Sample run](../README.md#sample-run)) |
| Run an application without a PC | Replace the bootloader on the SD card with the application | Keep the bootloader. It starts the application when the Pi gets power (see [loaderapp](bootloader.md#loaderapp)) |

### Transfer time

Time to send an 84 KB kernel to a Pi 3 B and start it (CP2102 adapter, Windows, cflashy from Circle Step51.1.1):

| Speed | cflashy | gantry | gantry with `--reset` |
|---|---|---|---|
| 115200 | 10.4 s | 10.2 s | 11.7 s |
| 921600 | 1.7 s | 1.5 s | 2.9 s |

The last column includes about 1.4 seconds for the reset. If you set [loaderdelay](bootloader.md#loaderdelay), its time is added. For the other two columns, you first have to reset the Pi by hand.

### Errors

| What went wrong | cflashy | gantry |
|---|---|---|
| A whole line of the hex file was lost during the transfer | Says "successfully started" and starts the damaged kernel | Reports an error and does not start the kernel |
| A 32-bit kernel was sent to a 64-bit bootloader | Says "successfully started", but nothing runs | Starts it as a 32-bit kernel |
| The hex file is damaged | Stops in the middle of the transfer and does not say where the problem is | Stops before the transfer and shows the number of the bad line |
| The kernel could not be started | Says "Go failed", but the exit code is 0 (so `make` and scripts take it for a success) | The exit code is 1 |

## What changes or is missing

| With flashy | With Gantry |
|---|---|
| `--flashbaud` | Use `--xferbaud` |
| `--reboot` (sends a signal, and the application restarts itself) | Not needed with `--reset`, which works whatever is running. Without the wire for it, you can still send the signal with Circle's `tools/reboottool.py` before you run gantry |
| `--rebootdelay` | Not needed |
| `--monitor` | Shows the output of the kernel after the start, as in `flashy.js` (in cflashy, it ends when the kernel starts). It also shows the time of each line |
| `--userbaud` | Not needed for 115200. For another speed, see "Speed" in [Seeing the output of the kernel](controller.md#seeing-the-output-of-the-kernel) |
| `make monitor` (PuTTY) | Do not use it while DTR or RTS is connected for `--reset`, because PuTTY then holds the Pi in reset. Use gantry's `--monitor` |
| `--godelay`, `--nogo`, `--go` (start the kernel later or separately) | Not available. The kernel always starts right after the transfer |
| `--packetsize`, `--hc06` (for the Bluetooth adapters HC-05 and HC-06) | Not available. Bluetooth adapters are untested |
| `make flash` | Works after two small changes (see [Using make flash of Circle](controller.md#using-make-flash-of-circle)) |
| 32-bit bootloader for the Pi 4 (`kernel7l.img`) | Not available. The 64-bit image (`kernel8-rpi4.img`) also starts 32-bit kernels |

## How to switch

1. Download or build Gantry (see [Get Gantry](../README.md#2-get-gantry)).
2. Copy the files on your SD card to your PC, so that you can go back to flashy. Then replace the Circle bootloader on the card with the Gantry image for your model (see [Supported hardware](../README.md#supported-hardware)). On a Pi 2 v1.2, 3, 4, 5 or Zero 2, `config.txt` must select 64-bit mode. If yours already does, leave it as it is. Otherwise, the easiest way is to copy Circle's `boot/config64.txt` to the card as `config.txt`. If your application uses the FIQ on a Pi 4, also copy `armstub8-rpi4.bin`.

   To go back to flashy, put the old files back, and undo any changes you made for `make flash`. If you have added the wire for `--reset`, disconnect it then, because cflashy may hold the Pi in reset.
3. Keep the wiring as it is. To use `--reset`, add [one wire and a diode](wiring.md).
4. Send a kernel. Run this in the folder of your kernel, not in the folder with the bootloader images, which have the same names (for a Pi 4, write `kernel8-rpi4.img`):

   ```
   gantry.exe COM7 kernel8.img --reset --xferbaud:921600
   ```

   Except for the reset, this does the same as `cflashy COM7 kernel8.hex --flashbaud:921600`.

   Without the wire, leave out `--reset` and reset the Pi by hand before you send. Keep the name that the Circle build gave the image, because gantry takes the load address from it.
