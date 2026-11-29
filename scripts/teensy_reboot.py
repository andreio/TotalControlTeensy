"""
Ask a running Total Control board (Teensy 4.0) to reboot into its bootloader,
so teensy_loader_cli can flash it. Used by upload_command in platformio.ini.

Opening one of the Teensy's USB serial ports at 134 baud is the Teensy core's
built-in "reboot into bootloader" request (handled in the core's usb.c).
PlatformIO's normal Teensy upload can't send it to this board: the custom
USB_MIDI_DUAL_SERIAL type uses product ID 0x2308, which the Teensy tools
don't recognise.

Usage: teensy_reboot.py [PORT]   (finds the board by USB ID when PORT is omitted)

Never fails: if the board can't be reached, the loader that runs next waits,
and pressing the Teensy's program button lets the upload continue.
"""
import sys
import time

import serial
from serial.tools import list_ports

VID, PID = 0x16C0, 0x2308
HINT = "If the upload keeps waiting, press the Teensy's program button."


def find_port():
    """The board's second serial port (SerialUSB1): the first one (Serial) is left to
    whatever serial monitor is showing the debug output."""
    ports = sorted(p.device for p in list_ports.comports() if (p.vid, p.pid) == (VID, PID))
    return ports[-1] if ports else None


port = sys.argv[1] if len(sys.argv) > 1 else find_port()
if not port:
    print(f"teensy_reboot: board not found on USB. {HINT}")
    sys.exit(0)
try:
    with serial.Serial(port, 134):
        time.sleep(0.3)
    print(f"teensy_reboot: asked {port} to reboot into the bootloader")
except serial.SerialException as err:
    print(f"teensy_reboot: couldn't open {port} ({err}). {HINT}")
