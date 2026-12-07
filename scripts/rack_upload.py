#!/usr/bin/env python3
"""
Update the rack's firmware through the pedal, over the MIDI link: builds the rack
project and uploads it to the Teensy's pass-through port, which relays it to the
rack's Nano (src/rack_passthrough.cpp). Standard library only.

It runs, in the rack project:
  pio run -e via_pedal -t upload --upload-port PORT

Usage:
  python3 scripts/rack_upload.py [--port DEV] [--project DIR]

--port defaults to the Teensy's second serial port, as for display uploads
(scripts/nextion_upload.py). --project defaults to $RACK_PROJECT, or to
totalcontrol_rack/TotalControlRack next to this repository's folder.

The rack needs firmware that knows the update command, and its pin 7 wired to RST
through a resistor. Turn the amp down first: the loops switch off for the update.
If an upload stops half way, the rack can't hear the command any more: upload once
over the Nano's own USB port (pio run -t upload in the rack project).
"""
import argparse
import os
import shutil
import subprocess
import sys

from nextion_upload import UploadError, default_port

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_PROJECT = os.path.join(os.path.dirname(os.path.dirname(REPO)), "totalcontrol_rack", "TotalControlRack")
ENVIRONMENT = "via_pedal"
USB_HINT = ("If the rack no longer answers the pedal, upload once over the Nano's own USB port: "
            "pio run -t upload in the rack project.")


def find_pio():
    """PlatformIO's command: on the PATH, or where its installer puts it."""
    pio = shutil.which("pio") or os.path.expanduser("~/.platformio/penv/bin/pio")
    if not os.path.exists(pio):
        raise UploadError("PlatformIO's pio command not found")
    return pio


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--port", help="serial device (default: the Teensy's second /dev/cu.usbmodem*)")
    parser.add_argument("--project", default=os.environ.get("RACK_PROJECT", DEFAULT_PROJECT),
                        help="the rack's PlatformIO project (default: $RACK_PROJECT, or %(default)s)")
    args = parser.parse_args()

    try:
        if not os.path.exists(os.path.join(args.project, "platformio.ini")):
            raise UploadError(f"no PlatformIO project in {args.project} (pass --project)")
        pio = find_pio()
        port = args.port or default_port()
        print(f"Updating the rack through the pedal on {port}", flush=True)
        command = [pio, "run", "-e", ENVIRONMENT, "-t", "upload", "--upload-port", port]
        status = subprocess.run(command, cwd=args.project, check=False).returncode
        if status:
            raise UploadError(f"the upload failed. Is the rack on, and its pin 7 wired to RST? {USB_HINT}")
        print("Done. The rack restarts, and the pedal sends it the loops in a few seconds.")
    except UploadError as err:
        print(f"error: {err}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print(f"\ninterrupted. {USB_HINT}", file=sys.stderr)
        return 130
    return 0


if __name__ == "__main__":
    sys.exit(main())
