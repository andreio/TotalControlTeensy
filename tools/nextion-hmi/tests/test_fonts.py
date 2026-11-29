"""
Tests for the font decoder.

  cd tools/nextion-hmi && python3 -m unittest discover tests -v

The first half builds small fonts in memory and needs no file. The second
half reads the development samples (total.HMI and synth_*.HMI in
~/.local/share/nextion-hmi-dev/samples, or the folder named by
HMI_SAMPLE_DIR) and is skipped without them. It compares text drawn by
`Font.render` with what Nextion Editor 1.68.2 drew for the same component:
the hashes below are of bitmaps saved from the editor.
"""
import glob
import hashlib
import os
import struct
import sys
import unittest
import zlib

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from nextion_hmi import HMIFormatError, Project  # noqa: E402
from nextion_hmi.fonts import DEFAULT_ATLAS_RANGE, LEVELS, load_font  # noqa: E402

SAMPLE_DIR = os.environ.get("HMI_SAMPLE_DIR",
                            os.path.expanduser("~/.local/share/nextion-hmi-dev/samples"))
TOTAL = os.path.join(SAMPLE_DIR, "total.HMI")
SYNTH = sorted(glob.glob(os.path.join(SAMPLE_DIR, "synth_*.HMI")))


def make_font(glyphs, height, name="Test", encoding="utf-8", version=6):
    """A .zi file from [(code, advance, left, right, glyph data)]."""
    names = name.encode("latin-1") + encoding.encode("latin-1")
    table = b""
    blob = b""
    for code, advance, left, right, data in glyphs:
        offset = 10 * len(glyphs) + len(blob)
        table += (struct.pack("<HBBB", code, advance, left, right)
                  + offset.to_bytes(3, "little") + struct.pack("<H", len(data)))
        blob += data
    body = names + table + blob
    header = bytearray(0x2C)
    header[0:4] = b"\x04\xff\x00\x0a"
    header[0x07] = height
    struct.pack_into("<I", header, 0x0C, len(glyphs))
    header[0x10] = version
    header[0x11] = len(names)
    struct.pack_into("<II", header, 0x14, len(body), 0x2C)
    struct.pack_into("<II", header, 0x20, len(name), len(glyphs))
    return bytes(header) + body


def pixels(levels):
    """Glyph data (mode 3) for a list of levels 0..7, one code per pixel."""
    return b"\x03" + bytes(0x01 if level == 0 else 0x21 if level == 7 else 0x80 | level
                           for level in levels)


def block(width, height, level=7):
    return pixels([level] * (width * height))


def coverage(levels):
    return bytes(LEVELS[level] for level in levels)


def small_font(encoding="utf-8"):
    """Height 2. Space 3 wide and first in the table; a, b, c solid blocks 4
    wide; j 2 wide with 2 columns of left overhang; f 2 wide with 1 column
    of right overhang."""
    return load_font(make_font([
        (0x20, 3, 0, 0, block(3, 2, 0)),
        (0x61, 4, 0, 0, block(4, 2)),
        (0x62, 4, 0, 0, block(4, 2)),
        (0x63, 4, 0, 0, block(4, 2)),
        (0x66, 2, 0, 1, block(3, 2, 4)),
        (0x6A, 2, 2, 0, block(4, 2, 4)),
    ], 2, encoding=encoding))


def read_png(png):
    """(width, height, colour type, rows) of a PNG whose rows aren't filtered."""
    assert png[:8] == b"\x89PNG\r\n\x1a\n"
    position = 8
    data = b""
    while position < len(png):
        length, kind = struct.unpack_from(">I4s", png, position)
        body = png[position + 8:position + 8 + length]
        assert struct.unpack_from(">I", png, position + 8 + length)[0] == zlib.crc32(kind + body)
        if kind == b"IHDR":
            width, height, depth, colour, _, _, interlace = struct.unpack(">IIBBBBB", body)
            assert depth == 8 and interlace == 0
        elif kind == b"IDAT":
            data += body
        position += 12 + length
    raw = zlib.decompress(data)
    stride = 1 + width * 2
    assert len(raw) == stride * height and all(raw[y * stride] == 0 for y in range(height))
    return width, height, colour, [raw[y * stride + 1:(y + 1) * stride] for y in range(height)]


class Decoding(unittest.TestCase):
    def test_header(self):
        font = load_font(make_font([(0x41, 2, 0, 0, block(2, 3))], 3, name="My font", encoding="ascii"))
        self.assertEqual((font.name, font.encoding, font.height, font.version), ("My font", "ascii", 3, 6))
        self.assertEqual((len(font), font.code_points(), 0x41 in font, 0x42 in font), (1, [0x41], True, False))
        self.assertEqual(tuple(font.metrics(0x41)), (0x41, 2, 0, 0, 2))

    def test_anti_aliased_codes(self):
        # 5 clear | 3 solid | 2 clear, 1 solid | 1 clear, 2 solid | 1 clear, level 3 | levels 5 and 6
        data = bytes([0x03, 0x05, 0x23, 0x42, 0x61, 0x8B, 0xEE])
        font = load_font(make_font([(0x41, 6, 0, 0, data)], 3))
        expected = [0] * 5 + [7] * 3 + [0, 0, 7] + [0, 7, 7] + [0, 3] + [5, 6]
        self.assertEqual(font.glyph(0x41), (6, 3, coverage(expected)))

    def test_black_and_white_codes(self):
        # 4 clear | 2 solid | 1+1 | 2+2 | 1 clear, 3 solid | 0 clear, 4 solid | 2 clear, 3 solid
        data = bytes([0x01, 0x04, 0x22, 0x41, 0x62, 0x81, 0xA0, 0xD3])
        font = load_font(make_font([(0x41, 5, 0, 0, data)], 5))
        expected = ([0] * 4 + [7] * 2 + [0, 7] + [0, 0, 7, 7] + [0, 7, 7, 7] + [7] * 4
                    + [0, 0, 7, 7, 7])
        self.assertEqual(font.glyph(0x41), (5, 5, coverage(expected)))

    def test_levels_are_sevenths(self):
        self.assertEqual(list(LEVELS), [0, 36, 73, 109, 146, 182, 219, 255])

    def test_overhangs_widen_the_bitmap(self):
        font = small_font()
        self.assertEqual(tuple(font.metrics(0x6A)), (0x6A, 2, 2, 0, 4))
        self.assertEqual(font.glyph(0x6A)[:2], (4, 2))
        self.assertEqual(font.glyph(0x66)[:2], (3, 2))

    def test_unsupported_files_are_refused(self):
        good = make_font([(0x41, 2, 0, 0, block(2, 3))], 3)
        for bad in (good[:0x20],                                   # too short
                    b"\x03" + good[1:],                            # older format
                    good[:0x10] + b"\x07" + good[0x11:],           # unknown version
                    good[:-3],                                     # glyph data cut off
                    good[:0x0C] + struct.pack("<I", 500) + good[0x10:],   # table larger than the file
                    make_font([(0x41, 2, 0, 0, block(2, 3))], 3, encoding="klingon")):
            with self.assertRaises(HMIFormatError):
                load_font(bad)
        with self.assertRaises(HMIFormatError):                    # two-byte codes that aren't Unicode
            load_font(make_font([(0xB0A1, 2, 0, 0, block(2, 3))], 3, encoding="gb2312"))

    def test_damaged_glyphs_are_refused_not_drawn(self):
        font = load_font(make_font([
            (0x41, 2, 0, 0, block(2, 3)),
            (0x42, 2, 0, 0, block(2, 3) + b"\x01"),                # one pixel too many
            (0x43, 2, 0, 0, block(2, 3)[:-1]),                     # one too few
            (0x44, 2, 0, 0, b"\x02" + block(2, 3)[1:]),            # unknown mode
        ], 3))
        font.glyph(0x41)
        for code in (0x42, 0x43, 0x44):
            with self.assertRaises(HMIFormatError):
                font.glyph(code)
        with self.assertRaises(KeyError):
            font.glyph(0x45)
        _, glyphs = font.atlas()
        self.assertEqual(sorted(glyphs), [0x41])

    def test_single_byte_encodings_map_to_unicode(self):
        font = load_font(make_font([(0xC6, 2, 0, 0, block(2, 3))], 3, encoding="windows-1251"))
        self.assertEqual(font.code_points(), [0x0416])             # byte 0xC6 is the Cyrillic letter Zhe
        font = load_font(make_font([(0xE9, 2, 0, 0, block(2, 3))], 3, encoding="iso-8859-1"))
        self.assertEqual(font.code_points(), [0xE9])


class Atlas(unittest.TestCase):
    def test_picture_holds_each_glyph(self):
        font = small_font()
        png, glyphs = font.atlas()
        width, height, colour, rows = read_png(png)
        self.assertEqual(colour, 4)                                # grey + alpha
        self.assertEqual(sorted(glyphs), font.code_points())
        for code, cell in glyphs.items():
            glyph_width, glyph_height, expected = font.glyph(code)
            self.assertEqual((cell["w"], cell["h"]), (glyph_width, glyph_height))
            self.assertEqual((cell["advance"], cell["left"]),
                             (font.metrics(code).advance, font.metrics(code).left))
            self.assertTrue(cell["x"] + cell["w"] <= width and cell["y"] + cell["h"] <= height)
            alpha = b"".join(rows[cell["y"] + y][2 * cell["x"] + 1:2 * (cell["x"] + cell["w"]):2]
                             for y in range(cell["h"]))
            self.assertEqual(alpha, expected, hex(code))
        self.assertTrue(all(set(row[0::2]) == {255} for row in rows))   # white everywhere

    def test_cells_do_not_touch(self):
        _, glyphs = small_font().atlas()
        cells = list(glyphs.values())
        for a in cells:
            for b in cells:
                if a is not b:
                    apart = (a["x"] + a["w"] < b["x"] or b["x"] + b["w"] < a["x"]
                             or a["y"] + a["h"] < b["y"] or b["y"] + b["h"] < a["y"])
                    self.assertTrue(apart)

    def test_subset_and_default_range(self):
        font = load_font(make_font([(code, 1, 0, 0, block(1, 1)) for code in (0x41, 0x24F, 0x250, 0x4E2D)], 1))
        self.assertEqual(sorted(font.atlas()[1]), [0x41, 0x24F])
        self.assertEqual((DEFAULT_ATLAS_RANGE[0], DEFAULT_ATLAS_RANGE[-1]), (0x20, 0x24F))
        self.assertEqual(sorted(font.atlas({0x4E2D, 0x41, 0x999})[1]), [0x41, 0x4E2D])
        png, glyphs = font.atlas([])
        self.assertEqual(glyphs, {})
        self.assertEqual(read_png(png)[:2], (1, 1))


class Layout(unittest.TestCase):
    def test_pen_and_overhangs(self):
        font = small_font()
        self.assertEqual(font.layout("ab", 20, 2), [(0x61, 0, 0), (0x62, 4, 0)])
        self.assertEqual(font.layout("ab", 20, 2, spax=3), [(0x61, 0, 0), (0x62, 7, 0)])
        # j's bitmap starts 2 columns left of the pen; f's extra column doesn't move the next glyph
        self.assertEqual(font.layout("ajfa", 20, 2), [(0x61, 0, 0), (0x6A, 2, 0), (0x66, 6, 0), (0x61, 8, 0)])

    def test_alignment(self):
        font = small_font()
        self.assertEqual(font.layout("ab", 21, 9, xcen=1, ycen=1), [(0x61, 6, 3), (0x62, 10, 3)])
        self.assertEqual(font.layout("ab", 21, 9, xcen=2, ycen=2), [(0x61, 13, 7), (0x62, 17, 7)])
        # the last spax is not part of the width: 4 + 3 + 4 = 11, (21 - 11) // 2 = 5
        self.assertEqual(font.layout("ab", 21, 2, xcen=1, spax=3)[0], (0x61, 5, 0))
        # overhangs are not part of it either
        self.assertEqual(font.layout("j", 10, 2, xcen=2), [(0x6A, 6, 0)])

    def test_text_too_big_starts_at_the_start(self):
        font = small_font()
        self.assertEqual(font.layout("abc", 10, 1, xcen=1, ycen=1)[0], (0x61, 0, 0))
        self.assertEqual(font.layout("abc", 10, 1, xcen=2, ycen=2)[0], (0x61, 0, 0))

    def test_lines(self):
        font = small_font()
        self.assertEqual(font.lines("ab\r\nc"), [("ab", 8), ("c", 4)])
        self.assertEqual(font.lines("ab\r\n\r\nc"), [("ab", 8), ("", 0), ("c", 4)])
        self.assertEqual(font.lines("abc abc", 12), [("abc", 12), (" ab", 11), ("c", 4)])
        self.assertEqual(font.lines("abc", 12, spax=1), [("ab", 9), ("c", 4)])
        self.assertEqual(font.lines("abc", 14, spax=1), [("abc", 14)])
        self.assertEqual(font.lines("abc", 1), [("a", 4), ("b", 4), ("c", 4)])
        self.assertEqual(font.lines(""), [("", 0)])

    def test_block_is_aligned_as_a_whole(self):
        font = small_font()
        # CR LF breaks even without isbr; both lines start where the wider one does
        self.assertEqual(font.layout("a\r\nabc", 20, 10, xcen=2, ycen=2, spay=1),
                         [(0x61, 8, 5), (0x61, 8, 8), (0x62, 12, 8), (0x63, 16, 8)])
        self.assertEqual(font.layout("abc", 9, 10, isbr=1), [(0x61, 0, 0), (0x62, 4, 0), (0x63, 0, 2)])
        self.assertEqual(font.layout("abc", 9, 10, isbr=0), [(0x61, 0, 0), (0x62, 4, 0), (0x63, 8, 0)])

    def test_characters_without_a_glyph(self):
        font = small_font()
        self.assertEqual(font.missing_advance, 3)                  # the first glyph's advance
        self.assertEqual(font.layout("a\u00e9b\nc", 30, 2), [(0x61, 0, 0), (0x62, 7, 0), (0x63, 14, 0)])
        self.assertEqual(font.lines("\u00e9\u00e9", spax=2), [("\u00e9\u00e9", 8)])

    def test_small_utf8_fonts_use_the_low_byte(self):
        font = small_font()
        self.assertEqual(font.code_mask, 0xFF)
        self.assertEqual((font.find("a"), font.find("\u0161"), font.find("\u4e61"), font.find("\u00e9")),
                         (0x61, 0x61, 0x61, None))
        self.assertEqual(font.layout("\u0161", 9, 2), [(0x61, 0, 0)])
        wide = load_font(make_font([(0x20, 3, 0, 0, block(3, 1, 0)), (0x161, 2, 0, 0, block(2, 1))], 1))
        self.assertEqual(wide.code_mask, 0xFFFF)
        self.assertEqual((wide.find("\u0161"), wide.find("a"), wide.find("\U00010161")), (0x161, None, 0x161))
        single = small_font("iso-8859-1")
        self.assertEqual((single.find("\u0161"), single.find("\U00020061")), (None, None))

    def test_render(self):
        font = small_font()
        full, half = LEVELS[7], LEVELS[4]
        self.assertEqual(font.render("a", 6, 3, xcen=2, ycen=2),
                         bytes([0] * 6 + [0, 0, full, full, full, full] * 2))
        # f is 3 columns from the pen (1 of them overhang); j, whose pen is at 2, starts 2 to the
        # left of it: three columns hold both, blended one over the other
        over = (half * (255 - half) + 255 * half + 127) // 255
        self.assertEqual(font.render("fj", 6, 1), bytes([over, over, over, half, 0, 0]))
        self.assertEqual(font.render("ja", 4, 1), bytes([half, half, full, full]))     # cut at both edges


@unittest.skipUnless(os.path.exists(TOTAL), "no total.HMI sample")
class TotalSample(unittest.TestCase):
    # (font, text, width, height, xcen, ycen, spax, spay, isbr, sha256 of the editor's bitmap)
    EDITOR = [
        ("br34", "123", 120, 40, 1, 1, 0, 0, 0, "2bdb80058d5caad0"),
        ("NormalaPreset72", "fjr/\\j", 200, 80, 0, 0, 0, 0, 0, "c3c0814ed859b56f"),
        ("NormalaPreset72", "jfj", 140, 80, 2, 2, 0, 0, 0, "1341d229df28bfd2"),
        ("font16", "Hello, World!", 300, 24, 1, 0, 3, 0, 0, "50dc1a7b438861c7"),
        ("font16", "The quick brown fox jumps over the lazy dog", 150, 90, 1, 1, 0, 4, 1, "f93a37ed0fd406fc"),
        ("HMI NotoSans-Regular", "A\u011f\xe9\u4e2d\u6587j", 180, 40, 0, 0, 0, 0, 0, "4197bc593fa04d33"),
        ("br34", "WWWWWWW", 100, 40, 1, 0, 0, 0, 0, "d7d8c4fa7c7b3bb0"),
        ("NormalaPreset72", "jf", 60, 80, 2, 2, 0, 0, 0, "a6858b599f061062"),
        ("font16", "ab\r\ncd ef gh ij kl mn", 100, 90, 2, 2, 0, 5, 1, "ace54fbd098d3a09"),
        ("br34", "Hello World Foo Bar", 150, 90, 1, 1, 0, 0, 1, "1c8f24a1fab5e158"),
        ("Live page", "rj", 180, 44, 1, 1, 0, 0, 0, "7955a33383004c65"),
        ("font16", "ab\r\ncdef\r\ngh", 150, 70, 2, 0, 0, 0, 0, "53e558ca9231c01e"),
        ("font16", "ab\rcd", 100, 44, 0, 0, 0, 0, 0, "ae75e73f8b769f4d"),
        ("NormalaPreset72", "A\u20acB", 150, 72, 0, 0, 0, 0, 0, "1048356a26ab4092"),
        ("LCD MED", "A\xc3\xa9B", 200, 40, 0, 0, 0, 0, 0, "825b3e37ce36549b"),
        ("br34", "A\u4e2dB\xe9C", 200, 40, 1, 0, 2, 0, 0, "11552268c24be400"),
        ("HMI NotoSans-Regular", "A\ue041B\uf8ffC", 150, 40, 0, 0, 0, 0, 0, "38367347adf5cb08"),
        ("HMI NotoSans-Regular", "A\U0001f600B\U00020041C", 150, 40, 0, 0, 0, 0, 0, "29ff8c1d7f5adf3a"),
    ]

    @classmethod
    def setUpClass(cls):
        project = Project.load(TOTAL)
        cls.fonts = {}
        for info in project.fonts():
            font = load_font(project.container.find(info["entry"]).data)
            cls.fonts[font.name] = font

    def test_headers(self):
        self.assertEqual({name: (font.encoding, font.height, len(font)) for name, font in self.fonts.items()}, {
            "Live page": ("ascii", 96, 95), "LCD MED": ("ascii", 32, 95), "LED MED UTF": ("utf-8", 32, 95),
            "NormalaPreset72": ("utf-8", 72, 95), "HMI NotoSans-Regular": ("utf-8", 32, 54880),
            "Bahns 32": ("utf-8", 32, 95), "br33": ("utf-8", 33, 95), "br34": ("utf-8", 34, 95),
            "font16": ("utf-8", 20, 95)})

    def test_every_glyph_decodes(self):
        for name, font in self.fonts.items():
            damaged = []
            for code in font.code_points():
                try:
                    width, height, coverage = font.glyph(code)
                except HMIFormatError:
                    damaged.append(code)
                    continue
                self.assertEqual(len(coverage), width * height)
                self.assertEqual(height, font.height)
            # U+0000 of the big font has 3 bytes of data that overlap the next glyph's
            self.assertEqual(damaged, [0] if name == "HMI NotoSans-Regular" else [], name)

    def test_text_is_drawn_as_the_editor_draws_it(self):
        for name, text, width, height, xcen, ycen, spax, spay, isbr, expected in self.EDITOR:
            drawn = self.fonts[name].render(text, width, height, xcen, ycen, spax, spay, isbr)
            self.assertEqual(hashlib.sha256(drawn).hexdigest()[:16], expected, (name, text))

    def test_default_atlas_of_the_big_font_is_small(self):
        font = self.fonts["HMI NotoSans-Regular"]
        png, glyphs = font.atlas()
        self.assertEqual(sorted(glyphs), list(DEFAULT_ATLAS_RANGE))
        self.assertLess(len(png), 100000)
        width, height, _, _ = read_png(png)
        self.assertLess(max(width, height), 1024)
        self.assertEqual((font.code_mask, font.missing_advance), (0xFFFF, 1))
        self.assertEqual((self.fonts["br34"].code_mask, self.fonts["br34"].missing_advance), (0xFF, 7))


@unittest.skipUnless(SYNTH, "no synth_*.HMI samples")
class SynthSamples(unittest.TestCase):
    def test_every_glyph_decodes(self):
        for path in SYNTH:
            project = Project.load(path)
            seen = {}
            for info in project.fonts():
                font = load_font(project.container.find(info["entry"]).data)
                seen[font.name] = (font.encoding, font.height, len(font))
                for code in font.code_points():
                    width, height, coverage = font.glyph(code)
                    self.assertEqual(len(coverage), width * height)
            self.assertEqual(seen, {"SF_Pro_40": ("iso-8859-1", 40, 224), "SF_Pro_64": ("iso-8859-1", 64, 224),
                                    "SF_Pro_20iso-8859-1": ("iso-8859-1", 20, 224)}, path)


if __name__ == "__main__":
    unittest.main()
