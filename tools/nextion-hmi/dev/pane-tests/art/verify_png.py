#!/usr/bin/env python3
"""Check the PNGs run.mjs exported (DIR/export/*.png) with the library:
they decode (zlib, an independent decoder), and what the display's picture
encoder makes of each: its size in the .HMI/.tft, and whether the pixels
survive it unchanged (they do exactly when they were display colours already).

    python3 verify_png.py [DIR]      DIR defaults to the scratch gallery folder
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.normpath(os.path.join(HERE, "..", "..", "..")))
from nextion_hmi import pictures  # noqa: E402

folder = sys.argv[1] if len(sys.argv) > 1 else os.path.expanduser("~/.local/share/nextion-hmi-dev/scratch/r2/gallery")
export = os.path.join(folder, "export")
failed = False
for name in sorted(os.listdir(export)):
    if not name.endswith(".png"):
        continue
    data = open(os.path.join(export, name), "rb").read()
    width, height, rgba = pictures.read_png(data)
    i_data, _ = pictures.encode_picture(width, height, rgba, name, data)
    back_w, back_h, back = pictures.decode_picture(i_data)
    opaque = [k for k in range(0, len(rgba), 4) if rgba[k + 3] == 255]
    same = (back_w, back_h) == (width, height) and all(rgba[k:k + 3] == back[k:k + 3] for k in opaque)
    wanted = "display" in name or any(part in name for part in ("plain", "dither", "diffusion", "alpha"))
    verdict = "unchanged by the encoder" if same else "changed by the encoder"
    if wanted and not same:
        failed = True
        verdict += "  <-- FAIL"
    print(f"{name:22} {width}x{height}  png {len(data):6}  picture {len(i_data):6}  {verdict}")
sys.exit(1 if failed else 0)
