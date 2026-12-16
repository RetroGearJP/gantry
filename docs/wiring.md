# Wiring

![Wiring diagram: TXD, RXD and GND of the adapter go to GPIO15 (pin 10), GPIO14 (pin 8) and GND (pin 6) of the Raspberry Pi. DTR goes to RUN through a diode, with the cathode on the DTR side. 3V3 and +5V of the adapter are not connected](images/usb_serial_raspi_wiring_diagram_gantry.svg)

To send kernels, you need only three wires (TX, RX and GND) and no other parts. See [Connect the serial adapter](../README.md#1-connect-the-serial-adapter) in README.md (a Pi 5 uses different pins from the ones in the diagram). This document is about the fourth wire, which lets gantry's `--reset` reset the Pi.

## The wire for --reset

You need one small signal diode, such as a 1N4148 (tested with a Pi 3 B and a Pi 4 B) or a BAT43 (untested).

- **RUN** is the reset pin of the Pi. It is not on the 40-pin GPIO header. Look for the label RUN on the board. Its place depends on the model, and you may have to solder a pin or a wire to it. Unplug the Pi before you solder or connect anything.
- **The diode** lets the adapter pull RUN low, but never drive it high. Connect its cathode (K in the diagram, the end with the stripe) to DTR or RTS of the adapter, and its anode (A, the other end) to RUN.
- **DTR or RTS:** use DTR if your adapter has it. With RTS, write `--reset:rts` instead of `--reset`.

To test the wire, send a kernel, and while it is running, run `gantry.exe COM7 --reset --sdinfo`. If you see the information about the SD card, the reset works. `--reset` alone shows no error if the wire is missing or wrong.

> [!IMPORTANT]
> With this wire, many terminal programs hold the Pi in reset while the port is open. See [Using a terminal program](controller.md#using-a-terminal-program).
