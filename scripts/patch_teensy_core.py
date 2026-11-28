"""
PlatformIO pre-build script: make sure the Teensy core has the custom
USB_MIDI_DUAL_SERIAL USB type (MIDI + two serial ports).

Stock Teensyduino has no such type. Its definition is kept in this project
(scripts/usb_desc_midi_dual_serial.inc) and copied into the installed core's
cores/teensy4/usb_desc.h, between marker comments, before every build:

- core already has the current block  -> nothing is written
- the .inc file changed               -> the block in the core is replaced
- fresh/updated core without it       -> the block is inserted
- core layout not as expected         -> the build stops with an error
"""
import sys
from pathlib import Path

BEGIN = "// >>> Total Control: USB_MIDI_DUAL_SERIAL (inserted by scripts/patch_teensy_core.py)"
END = "// <<< Total Control: USB_MIDI_DUAL_SERIAL"
TYPE_LINE = "#elif defined(USB_MIDI_DUAL_SERIAL)"
ANCHOR = "#elif defined(USB_MIDI4_SERIAL)"  # the block goes right before this type


def ensure_usb_type(usb_desc: Path, block: str) -> str:
    """Insert or refresh the block in usb_desc.h. Returns what was done."""
    with usb_desc.open(newline="") as f:
        text = f.read()
    wanted = f"{BEGIN}\n{block.strip()}\n{END}\n"

    try:
        if BEGIN in text:  # inserted by this script before
            start = text.index(BEGIN)
            end = text.index(END, start) + len(END) + 1  # + its newline
            if text[start:end] == wanted:
                return "up to date"
            text = text[:start] + wanted + text[end:]
            action = "updated"
        elif TYPE_LINE in text:  # edited by hand, no markers
            start = text.index(TYPE_LINE)
            end = text.index(ANCHOR, start)
            text = text[:start] + wanted + "\n" + text[end:]
            action = "replaced the hand-edited"
        elif text.count(ANCHOR) == 1:  # stock core
            text = text.replace(ANCHOR, wanted + "\n" + ANCHOR)
            action = "inserted"
        else:
            raise ValueError
    except ValueError:
        raise RuntimeError(
            f"{usb_desc} doesn't look like the expected Teensy core "
            f"(couldn't find exactly one '{ANCHOR}' / a closed marker block)"
        ) from None

    with usb_desc.open("w", newline="") as f:
        f.write(text)
    return action


def run(env):
    project_dir = Path(env.subst("$PROJECT_DIR"))
    block = (project_dir / "scripts" / "usb_desc_midi_dual_serial.inc").read_text()
    framework = Path(env.PioPlatform().get_package_dir("framework-arduinoteensy"))
    usb_desc = framework / "cores" / "teensy4" / "usb_desc.h"
    try:
        action = ensure_usb_type(usb_desc, block)
    except (OSError, RuntimeError) as err:
        sys.stderr.write(f"Error: can't add USB_MIDI_DUAL_SERIAL to the Teensy core: {err}\n")
        env.Exit(1)
    if action != "up to date":
        print(f"Teensy core: {action} USB_MIDI_DUAL_SERIAL block in {usb_desc}")


try:
    Import("env")  # noqa: F821 -- provided by PlatformIO (SCons)
except NameError:  # imported outside PlatformIO, e.g. for testing
    env = None
if env is not None:
    run(env)
