#!/usr/bin/env python3
"""
Two pictures of the same size, compared pixel by pixel.

  compare_png.py A.png B.png [DIFF.png]

Prints how many pixels are the same, how many differ by more than one colour
step of the display (8 of 256 in a channel) and where; DIFF.png shows the
pixels that differ in red over a dimmed A. Exit status 0 always: this
reports, it does not judge.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.normpath(os.path.join(HERE, "..", "..", "..")))

from nextion_hmi.pictures import read_png, write_png  # noqa: E402


def main():
    wa, ha, a = read_png(open(sys.argv[1], "rb").read())
    wb, hb, b = read_png(open(sys.argv[2], "rb").read())
    if (wa, ha) != (wb, hb):
        print(f"sizes differ: {wa}x{ha} and {wb}x{hb}")
        return
    same = near = far = 0
    worst = 0
    box = None
    rows = {}
    out = bytearray(len(a))
    for i in range(0, len(a), 4):
        d = max(abs(a[i] - b[i]), abs(a[i + 1] - b[i + 1]), abs(a[i + 2] - b[i + 2]))
        worst = max(worst, d)
        grey = (a[i] + a[i + 1] + a[i + 2]) // 6
        out[i : i + 4] = bytes((grey, grey, grey, 255))
        if d == 0:
            same += 1
        elif d <= 8:
            near += 1
        else:
            far += 1
            x, y = (i // 4) % wa, (i // 4) // wa
            box = (x, y, x, y) if box is None else (min(box[0], x), min(box[1], y), max(box[2], x), max(box[3], y))
            rows[y // 16] = rows.get(y // 16, 0) + 1
            out[i : i + 4] = bytes((255, 40, 40, 255))
    total = wa * ha
    print(f"{wa}x{ha}: {same} of {total} pixels identical ({100 * same / total:.2f}%), "
          f"{near} within one display colour step, {far} further apart ({100 * far / total:.2f}%); largest difference {worst} of 255")
    if box:
        print(f"the pixels further apart lie within x {box[0]}..{box[2]}, y {box[1]}..{box[3]}; by band of 16 rows: "
              + ", ".join(f"y {band * 16}-{band * 16 + 15}: {count}" for band, count in sorted(rows.items())))
    if len(sys.argv) > 3:
        open(sys.argv[3], "wb").write(write_png(wa, ha, bytes(out)))


if __name__ == "__main__":
    main()
