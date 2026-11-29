#!/usr/bin/env python3
"""
A page as Nextion Editor itself draws it, put together from the editor's own
rendering of each component.

  editor_page.py FILE.HMI PAGE_NAME OUT.png

A picture of the editor's whole design surface (`shotc ...|TFTEDIT0`) leaves
out the text components, so each component's own picture (`mybm`, the bitmap
the editor draws that component from) is saved and the pictures are laid over
each other in id order, which is the drawing order.

Works on a copy of FILE beside OUT. Uses the editor environment that
NEXTION_COMPILE_HOME names, and stops that editor again.
"""
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, TOOL)

from nextion_hmi import Project  # noqa: E402
from nextion_hmi.pictures import read_png, write_png  # noqa: E402

NXED = os.path.join(TOOL, "dev", "nxed")


def ask(command):
    done = subprocess.run([NXED, "ask", command], capture_output=True, text=True, timeout=60)
    return done.stdout.strip()


def windows(path):
    return "Z:" + path.replace("/", "\\")


def main():
    source, page_name, out = sys.argv[1:4]
    work = os.path.join(os.path.dirname(os.path.abspath(out)), "editor-page")
    os.makedirs(work, exist_ok=True)
    copy = os.path.join(work, "copy.HMI")
    shutil.copyfile(source, copy)
    os.chmod(copy, 0o644)
    project = Project.load(copy)
    order = project.page_order() if callable(project.page_order) else project.page_order
    names = [project.pages[entry].name for entry in order]
    index = names.index(page_name)
    page = project.pages[order[index]]
    width, height = page.components[0].get("w"), page.components[0].get("h")
    canvas = bytearray(width * height * 4)
    subprocess.run([os.path.join(TOOL, "nextion-compile"), "--stop"], capture_output=True, timeout=120)
    started = subprocess.run([NXED, "start", copy], capture_output=True, text=True, timeout=180)
    if started.returncode != 0:
        sys.exit("the editor did not start: " + started.stdout + started.stderr)
    drawn = 0
    try:
        ask(f"call pageadmin1 selectindex {index}")
        time.sleep(2)
        for number, component in enumerate(page.components):
            if number > 0 and "x" not in component.attributes:
                continue  # timers and variables have no picture
            x, y = (0, 0) if number == 0 else (component.get("x"), component.get("y"))
            file = os.path.join(work, f"c{number}.png")
            if os.path.exists(file):
                os.remove(file)
            answer = ask(f"saveimg {windows(file)}|TFTEDIT0@allobjedits[{number}]|mybm")
            if not answer.startswith("ok") or not os.path.exists(file):
                continue
            w, h, rgba = read_png(open(file, "rb").read())
            left, top = (0, 0) if number == 0 else (x, y)
            for row in range(h):
                ty = top + row
                if not 0 <= ty < height:
                    continue
                for col in range(w):
                    tx = left + col
                    if not 0 <= tx < width:
                        continue
                    s = (row * w + col) * 4
                    alpha = rgba[s + 3]
                    if alpha == 0:
                        continue
                    t = (ty * width + tx) * 4
                    if alpha == 255:
                        canvas[t : t + 4] = rgba[s : s + 4]
                    else:
                        for k in range(3):
                            canvas[t + k] = (rgba[s + k] * alpha + canvas[t + k] * (255 - alpha)) // 255
                        canvas[t + 3] = 255
            drawn += 1
    finally:
        subprocess.run([NXED, "stop"], capture_output=True, timeout=60)
    open(out, "wb").write(write_png(width, height, bytes(canvas)))
    print(f"{out}: {drawn} of {len(page.components)} components drawn by the editor, {width}x{height}")


if __name__ == "__main__":
    main()
