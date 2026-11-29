#!/usr/bin/env python3
"""
Upload a Nextion .tft file to the display from macOS, through the Teensy's
pass-through (src/nextion_passthrough.cpp) or a USB-serial adapter wired to the
display. No Wine involved; standard library only.

Protocol: Nextion Upload Protocol v1.2 (whmi-wris) by default. After the first
4 KB block the display may answer 0x08 + a 4-byte offset: everything before it
is already on the display, so the upload skips ahead (partial upload).
--full uses v1.1 (whmi-wri) and always sends the whole file.

Usage:
  python3 scripts/nextion_upload.py FILE.tft [--port DEV] [--baud 921600] [--full] [--force]
  python3 scripts/nextion_upload.py --info [--port DEV]      # connect and show the display

--port defaults to the Teensy's second serial port (SerialUSB1, COM2 under Wine): the
higher of two /dev/cu.usbmodem* that differ only in their last character. The first one
(Serial) stays free for a serial monitor on the firmware's debug output.
Close Nextion Editor's connection to the upload port first.
"""
import argparse
import fcntl
import glob
import os
import re
import select
import struct
import sys
import termios
import time

FF = b"\xff\xff\xff"
HANDSHAKE = b"DRAKJHSUYDGBNCJHGJKSHBDN" + FF + b"connect" + FF + b"\xff\xffconnect" + FF
BLOCK_SIZE = 4096
ACK = b"\x05"
SKIP = b"\x08"  # v1.2: followed by the 4-byte little-endian offset to continue from

# Baud rates to try when connecting. Through the Teensy any of them works on the
# first try (the USB side's baud doesn't matter, the Teensy talks to the display at
# 921600); a direct adapter must match.
CONNECT_BAUDS = [115200, 921600, 9600, 57600, 38400, 19200, 230400, 250000, 256000, 512000, 4800, 2400]

# macOS ioctls (sys/ioctl.h, IOKit/serial/ioss.h)
TIOCMBIC = getattr(termios, "TIOCMBIC", 0x8004746B)
TIOCM_DTR = getattr(termios, "TIOCM_DTR", 0x002)
IOSSIOSPEED = 0x80085402  # set any baud rate, _IOW('T', 2, speed_t)


class UploadError(Exception):
    pass


class Port:
    """Raw serial port with timeouts, DTR off (keeps the firmware's debug text off the port)."""

    def __init__(self, path):
        self.path = path
        self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        try:
            fcntl.ioctl(self.fd, TIOCMBIC, struct.pack("I", TIOCM_DTR))
        except OSError:
            pass
        self.set_baud(115200)

    def set_baud(self, baud):
        attrs = termios.tcgetattr(self.fd)
        attrs[0] = 0  # iflag: no translation, no flow control
        attrs[1] = 0  # oflag
        attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        attrs[3] = 0  # lflag: raw
        standard = getattr(termios, f"B{baud}", None)
        attrs[4] = attrs[5] = standard if standard is not None else termios.B9600
        termios.tcsetattr(self.fd, termios.TCSANOW, attrs)
        if standard is None:
            fcntl.ioctl(self.fd, IOSSIOSPEED, struct.pack("L", baud))

    def write(self, data):
        view = memoryview(data)
        while view:
            try:
                view = view[os.write(self.fd, view):]
            except BlockingIOError:
                select.select([], [self.fd], [], 1.0)
        termios.tcdrain(self.fd)

    def read(self, count, timeout):
        """Up to `count` bytes; returns early only on timeout."""
        data, deadline = b"", time.monotonic() + timeout
        while len(data) < count:
            left = deadline - time.monotonic()
            if left <= 0 or not select.select([self.fd], [], [], left)[0]:
                break
            try:
                data += os.read(self.fd, count - len(data))
            except BlockingIOError:
                pass
        return data

    def read_until(self, marker, timeout):
        data, deadline = b"", time.monotonic() + timeout
        while marker not in data:
            left = deadline - time.monotonic()
            if left <= 0 or not select.select([self.fd], [], [], left)[0]:
                break
            try:
                data += os.read(self.fd, 4096)
            except BlockingIOError:
                pass
        return data

    def drain(self, seconds):
        self.read(1 << 20, seconds)

    def close(self):
        os.close(self.fd)


def pick_port(ports):
    """The Teensy's pass-through port among `ports`, or None. The Teensy shows two usbmodem
    ports that differ only in their last character: the first is its debug output, the
    second the pass-through to the display."""
    modems = sorted(p for p in ports if "usbmodem" in p)
    for first, second in zip(modems, modems[1:]):
        if first[:-1] == second[:-1]:
            return second
    return modems[0] if modems else None


def default_port():
    port = pick_port(glob.glob("/dev/cu.usbmodem*"))
    if not port:
        raise UploadError("no /dev/cu.usbmodem* device found; is the Teensy connected? (or pass --port)")
    return port


def parse_comok(reply):
    """comok <touch>,<reserved>,<model>,<firmware>,<mcu>,<serial>,<flash size>"""
    line = reply[reply.index(b"comok") + 6:].split(FF)[0].decode("ascii", "replace")
    fields = line.split(",")
    names = ["touch", "reserved", "model", "firmware", "mcu", "serial", "flash"]
    return dict(zip(names, fields))


def connect(port, first=None):
    """Handshake; tries `first` (e.g. the upload baud) before the others. Through the Teensy
    the USB side's baud doesn't matter, so the first try answers; a direct adapter must match
    the display's current baud."""
    bauds = [first] + [b for b in CONNECT_BAUDS if b != first] if first else CONNECT_BAUDS
    for baud in bauds:
        port.set_baud(baud)
        port.drain(0.05)
        port.write(HANDSHAKE)
        # handshake + ~100 reply bytes on a wire at this baud, plus slack
        reply = port.read_until(b"comok", 0.3 + 10 * (len(HANDSHAKE) + 100) / baud)
        reply += port.read_until(FF, 0.3) if b"comok" in reply else b""
        if b"comok" in reply:
            return baud, parse_comok(reply)
    raise UploadError("the display didn't answer the connect handshake at any baud rate "
                      "(Teensy firmware with the pass-through? display powered? port free?)")


def list_ports():
    skip = ("Bluetooth", "debug-console")
    return sorted(p for p in glob.glob("/dev/cu.*") if not any(s in p for s in skip))


def check_model(tft, display_model):
    """Returns ("match" | "unknown" | "mismatch", message)."""
    found = sorted({m.decode() for m in re.findall(rb"NX\d{4}[A-Z]\d{3}(?:_\d{3}[A-Z]?)?", tft[:BLOCK_SIZE])})
    if not found:
        return "unknown", "no model name found in the file header, model not verified"
    if any(display_model.startswith(m[:10]) for m in found):
        return "match", f"file is for {', '.join(found)}, matches the display"
    return "mismatch", f"file is for {', '.join(found)} but the display is {display_model}"


def fmt_size(n):
    return f"{n / 1048576:.2f} MB" if n >= 1048576 else f"{n / 1024:.0f} KB"


def describe(info):
    """'NX4827P043_011C, firmware 268, 123 MB flash' from the comok fields."""
    flash = info.get("flash", "").split("-")[0]
    flash = f"{fmt_size(int(flash))} flash" if flash.isdigit() else f"flash {info.get('flash')}"
    return f"{info.get('model')}, firmware {info.get('firmware')}, {flash}"


def upload(port, tft, baud, partial, progress=None, log=print, cancelled=lambda: False):
    """progress(offset, size, skipped, bytes_per_s, eta_s) after each block; log(text) for events.
    Returns (skipped_bytes, seconds)."""
    size = len(tft)
    # As ESPHome's and UNUF/Nexus's v1.2 uploaders do: the first command after "connect" tends
    # to fail (send a throwaway), and a sleeping display ignores the upload command.
    port.write(b"bs=42" + FF)
    port.write(b"sleep=0" + FF)
    time.sleep(0.25)
    port.drain(0.05)
    command = f"whmi-wris {size},{baud},1" if partial else f"whmi-wri {size},{baud},0"
    port.write(command.encode() + FF)  # sent at the connect baud
    port.set_baud(baud)  # the display switches to the upload baud
    reply = port.read(1, 10)
    if reply != ACK:
        raise UploadError(f"display didn't accept the upload ({command!r}), replied {reply.hex() or 'nothing'}")

    offset = skipped = 0
    start = time.monotonic()
    while offset < size:
        if cancelled():
            raise UploadError("cancelled; the display shows its update screen until a complete upload")
        block = tft[offset:offset + BLOCK_SIZE]
        port.write(block)
        reply = port.read(1, 10)
        end = offset + len(block)
        if reply == ACK:
            offset = end
        elif reply == SKIP and partial:
            raw = port.read(4, 10)  # some firmware pauses seconds between 0x08 and the offset
            if len(raw) != 4:
                raise UploadError(f"incomplete skip offset after byte {end}: {raw.hex()}")
            target = struct.unpack("<I", raw)[0]
            if target > end:
                skipped += target - end
                log(f"display already has bytes {end}..{target}: skipping {fmt_size(target - end)}")
            offset = target if target else end
        else:
            raise UploadError(f"no acknowledgement after byte {end} (got {reply.hex() or 'nothing'})")

        elapsed = max(time.monotonic() - start, 1e-6)
        speed = (offset - skipped) / elapsed
        eta = (size - offset) / speed if speed else 0
        if progress:
            progress(min(offset, size), size, skipped, speed, eta)
    return skipped, time.monotonic() - start


def print_progress(offset, size, skipped, speed, eta):
    print(f"\r  {100 * offset / size:5.1f}%  {fmt_size(offset)} / {fmt_size(size)}"
          f"  {speed / 1024:6.1f} KB/s  ETA {eta:4.0f} s", end="", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("tft", nargs="?", help=".tft file built by Nextion Editor")
    parser.add_argument("--port", help="serial device (default: the Teensy's second /dev/cu.usbmodem*)")
    parser.add_argument("--baud", type=int, default=921600, help="upload baud rate (default 921600; through the Teensy it has to be 921600, "
                             "the only baud the Teensy talks to the display at)")
    parser.add_argument("--full", action="store_true", help="v1.1 protocol, always send the whole file")
    parser.add_argument("--force", action="store_true", help="upload even if the file is for another model")
    parser.add_argument("--info", action="store_true", help="only connect and show the display's info")
    args = parser.parse_args()
    if not args.info and not args.tft:
        parser.error("give a .tft file, or --info")

    try:
        tft = b""
        if not args.info:
            with open(args.tft, "rb") as f:
                tft = f.read()
            if not tft:
                raise UploadError(f"{args.tft} is empty")
        path = args.port or default_port()
        port = Port(path)
        try:
            baud, info = connect(port, args.baud)
            print(f"Display found on {path}: {describe(info)}, serial {info.get('serial')} "
                  f"(handshake at {baud} baud)")
            if args.info:
                return 0
            status, message = check_model(tft, info.get("model", ""))
            if status == "mismatch" and not args.force:
                raise UploadError(message + " (use --force to upload anyway)")
            print(f"  model check: {message}")
            mode = "full (v1.1)" if args.full else "partial (v1.2)"
            print(f"Uploading {os.path.basename(args.tft)} ({fmt_size(len(tft))}) at {args.baud} baud, {mode}")
            skipped, seconds = upload(port, tft, args.baud, not args.full, progress=print_progress,
                                      log=lambda text: print(f"\n  {text}"))
            print()
            note = f", {fmt_size(skipped)} skipped" if skipped else ""
            print(f"Done in {seconds:.0f} s{note}. The display restarts and the controller "
                  f"redraws it.")
        finally:
            port.close()
    except UploadError as err:
        print(f"error: {err}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("\ninterrupted: the display shows an update screen until a complete upload", file=sys.stderr)
        return 130
    return 0


if __name__ == "__main__":
    sys.exit(main())
