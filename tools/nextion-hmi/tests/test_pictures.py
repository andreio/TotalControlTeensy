"""
Tests for the picture encoding (nextion_hmi/pictures.py).

  cd tools/nextion-hmi && python3 -m unittest discover tests -p test_pictures.py -v

The vectors below are entries written by Nextion Editor 1.68.2 for pictures
that the tests rebuild, so they run without any file. When sample projects
exist (HMI_SAMPLES, or ~/.local/share/nextion-hmi-dev/samples, or the default
project in ~/Documents) every picture in them is checked too; they are only
read.
"""
import glob
import hashlib
import os
import random
import struct
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from nextion_hmi import Project  # noqa: E402
from nextion_hmi import pictures  # noqa: E402
from nextion_hmi.container import HMIFormatError  # noqa: E402
from nextion_hmi.resources import picture_source  # noqa: E402

SAMPLES = [p for p in os.environ.get("HMI_SAMPLES", ":".join(
    [os.path.expanduser("~/Documents/TotalTotalController.HMI")]
    + sorted(glob.glob(os.path.expanduser("~/.local/share/nextion-hmi-dev/samples/*.HMI"))))).split(":")
    if p and os.path.exists(p)]

COLOURS = [(255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 0), (0, 255, 255), (255, 0, 255),
           (255, 255, 255), (8, 8, 8), (100, 0, 0), (0, 100, 0), (0, 0, 100), (100, 100, 0)]


def image(width, height, pixel):
    return b"".join(bytes(pixel(x, y)) for y in range(height) for x in range(width))


def runs(lengths, first=0):
    """One row: run k has COLOURS[first + k] and the given length."""
    return b"".join(bytes(COLOURS[(first + k) % len(COLOURS)] + (255,)) * n
                    for k, n in enumerate(lengths))


def alpha_runs_row():
    alphas = []
    for length in range(1, 13):
        alphas += [100 if length % 2 else 200] * length
    return bytes(b for a in alphas for b in (255, 255, 255, a))


# (name, width, height, RGBA, keyword arguments, the editor's N.i entry)
EDITOR_VECTORS = [
    ("four pixels are one literal", 2, 2,
     image(2, 2, lambda x, y: (x * 255, y * 255, 0, 255)), {},
     "0a640104000000001800000002000200200000000000000001000000020000000200000000000000"
     "000000004f000000000000f8e007e0ff"),
    ("nine different pixels", 9, 1, runs([1] * 9), {},
     "0a6401040000000018000000090001003c0000000000000001000000090000000100000000000000"
     "000000008f00000000f8e0071f00e0ffff071ff8ffff41080100000000600000000000000000000000000000"),
    ("eight equal pixels are a runs block", 8, 1, runs([8]), {},
     "0a640104000000001800000008000100280000000000000001000000080000000100000000000000"
     "000000000800000000f80000000000000000000000000000"),
    ("two runs of five are a literal of 8 and a rest", 10, 1, runs([5, 5]), {},
     "0a64010400000000180000000a0001003c00000000000000010000000a0000000100000000000000"
     "000000008f00000000f800f800f800f800f8e007e007e00702000000e0070000000000000000000000000000"),
    ("long run, literal, rest", 113, 1, runs([104, 9]), {},
     "0a640104000000001800000071000100500000000000000001000000710000000100000000000000"
     "000000008e06000000f800f800f800f800f800f800f800f88f000000e007e007e007e007e007e007e007e007"
     "01000000e0070000000000000000000000000000"),
    ("alpha runs of 1 to 12", 78, 1, alpha_runs_row(), {},
     "0a64010400000000180000004e0001003f00000028000000010000004e0000000100000000000000"
     "00000000dddddd00ffffffffffffffffffffffff00000000b163023103630431056306310763083109630a31"
     "0b630c"),
    ("one invisible pixel at the end", 10, 10,
     image(10, 10, lambda x, y: (255, 255, 255, 0 if (x, y) == (9, 9) else 255)), {},
     "0a64010400000000180000000a000a003f0000003c000000010000000a0000000a00000000000000"
     "00000000dddddd8dffffffffffffffffffffffffffffffff0100000000000000000000000000000000000000"
     "7f6380"),
    ("half transparent, colour shifted by the round trips", 40, 40,
     image(40, 40, lambda x, y: (200, 100, 50, 128)), {},
     "0a6401040000000018000000280028004a0000003c00000001000000280000002800000000000000"
     "000000008e61000006c306c306c306c306c306c306c306c3dd1d000006c306c306c306c30000000000000000"
     "3fff3fff3fff3fff3fff3fff3f46"),
    ("alpha 253 counts as opaque", 10, 10, image(10, 10, lambda x, y: (255, 255, 255, 253)), {},
     "0a64010400000000180000000a000a002800000000000000010000000a0000000a00000000000000"
     "00000000dddddd9dffffffffffffffffffffffffffffffff"),
    ("raw format", 4, 1, runs([1] * 4), {"raw": True},
     "0a640100000000001800000004000100080000000000000000f8e0071f00e0ff"),
]

# Larger editor entries, by SHA-256. h_alpha: an alpha ramp over orange and
# over black; table: every (grey level, alpha) pair.
H_ALPHA = (256, 2, image(256, 2, lambda x, y: (255, 128, 0, x) if y == 0 else (0, 0, 0, x)))
TABLE = (256, 256, image(256, 256, lambda x, y: (x, x, x, y)))
EDITOR_HASHES = [
    ("alpha ramp", H_ALPHA, {}, "707aa2fa7da42dceaca5ada03827b5a45b7bd328d4f6318c94bcbaa3617a54a3"),
    ("alpha ramp, transparency not allowed", H_ALPHA, {"transparent": False},
     "6ce2e5ea2456f29a38c213aace83886ad014c48838bde67cc5f67740605758fe"),
    ("alpha ramp, raw", H_ALPHA, {"raw": True},
     "2cf892e27ef8c2aaf62366521643f557bc5ecd17c602c82dcfafcef4c9cb18f9"),
    ("grey/alpha table", TABLE, {}, "80342392955d64732b64777649601c4ebfa2542c916bdd9be65d18b4384c9f86"),
    ("grey/alpha table, transparency not allowed", TABLE, {"transparent": False},
     "d915ab3ca687923cf29447e18eccf0ab4fe6218378b20181d61492554aba3f26"),
    ("grey/alpha table, raw", TABLE, {"raw": True},
     "f9c8f04aa97534a9013177a80762a652f4d5c54a2e7e897057efd0baf43f7de4"),
]


def random_picture(rng, width, height, style):
    pixels = bytearray()
    colour = alpha = None
    left = 0
    for _ in range(width * height):
        if left == 0:
            left = rng.choice([1, 1, 1, 2, 3, 5, 8, 9, 10, 11, 13, 14, 27, 104, 105, 230, 600])
            colour = bytes(rng.randrange(256) for _ in range(3))
            alpha = {"opaque": 255,
                     "alpha": rng.choice([0, 255, 255, 254, 253, 252, 1, rng.randrange(256)]),
                     }[style]
        if style == "alpha" and rng.random() < 0.05:
            alpha = rng.randrange(256)
        pixels += colour + bytes((alpha,))
        left -= 1
    return bytes(pixels)


class EditorVectors(unittest.TestCase):
    def test_small_pictures_match_the_editor(self):
        for name, width, height, rgba, options, expected in EDITOR_VECTORS:
            i_data, _ = pictures.encode_picture(width, height, rgba, "x.png", b"file", **options)
            self.assertEqual(i_data.hex(), expected, name)

    def test_larger_pictures_match_the_editor(self):
        for name, (width, height, rgba), options, expected in EDITOR_HASHES:
            i_data, _ = pictures.encode_picture(width, height, rgba, "x.png", b"file", **options)
            self.assertEqual(hashlib.sha256(i_data).hexdigest(), expected, name)

    def test_editor_entries_decode_to_the_quantised_picture(self):
        for name, width, height, rgba, options, expected in EDITOR_VECTORS:
            self.assertEqual(pictures.decode_picture(bytes.fromhex(expected)),
                             (width, height, pictures.quantise(width, height, rgba, **options)), name)


class RoundTrip(unittest.TestCase):
    def test_decode_of_encode_is_the_quantised_picture(self):
        rng = random.Random(1234)
        sizes = [(1, 1), (2, 1), (1, 3), (4, 1), (5, 1), (7, 1), (8, 1), (9, 1), (10, 1), (11, 1),
                 (3, 5), (16, 16), (37, 23), (104, 3), (113, 1), (255, 2), (256, 2), (61, 40)]
        for width, height in sizes:
            for style in ("opaque", "alpha"):
                rgba = random_picture(rng, width, height, style)
                for options in ({}, {"raw": True}, {"transparent": False}):
                    i_data, _ = pictures.encode_picture(width, height, rgba, "x.png", b"", **options)
                    expected = pictures.quantise(width, height, rgba, **options)
                    self.assertEqual(pictures.decode_picture(i_data), (width, height, expected),
                                     (width, height, style, options))
                    info = pictures.picture_info(i_data)
                    self.assertEqual((info["width"], info["height"]), (width, height))
                    self.assertEqual(info["format"], "raw" if options.get("raw") else "runs")
                    self.assertEqual(info["transparent"], options.get("transparent", True))
                    if info["format"] == "raw" or not info["transparent"]:
                        self.assertFalse(info["alpha"])
                        self.assertEqual(set(expected[3::4]), {255})

    def test_quantisation(self):
        # Opaque: the top 5-6-5 bits, repeated into the low bits.
        self.assertEqual(pictures.quantise(2, 1, bytes((7, 3, 255, 255, 8, 4, 0, 255))),
                         bytes((0, 0, 255, 255, 8, 4, 0, 255)))
        # Alpha keeps 7 bits; an invisible pixel loses its colour.
        out = pictures.quantise(3, 1, bytes((255, 255, 255, 128, 9, 9, 9, 0, 255, 255, 255, 255)))
        self.assertEqual(out, bytes((255, 255, 255, 127, 0, 0, 0, 0, 255, 255, 255, 255)))
        # Nothing below 253: the picture is opaque.
        self.assertEqual(pictures.quantise(1, 1, bytes((255, 255, 255, 253)))[3], 255)
        # Raw pictures are blended over white.
        self.assertEqual(pictures.quantise(1, 1, bytes((0, 0, 0, 0)), raw=True), b"\xff\xff\xff\xff")

    def test_quantised_pictures_of_opaque_and_invisible_pixels_are_stable(self):
        rng = random.Random(5)
        rgba = bytearray(random_picture(rng, 50, 20, "opaque"))
        for i in range(3, len(rgba), 4):
            if rng.random() < 0.3:
                rgba[i] = 0
        once = pictures.quantise(50, 20, bytes(rgba))
        self.assertEqual(pictures.quantise(50, 20, once), once)

    def test_source_entry(self):
        file_data = pictures.write_png(3, 2, bytes(range(24)))
        _, is_data = pictures.encode_picture(3, 2, bytes(range(24)), "Some.Name.PNG", file_data)
        self.assertEqual(picture_source(is_data), ("png", 3, 2, file_data))
        _, is_data = pictures.encode_picture(3, 2, bytes(24), "a.jpeg", b"\xff\xd8...")
        self.assertEqual(picture_source(is_data), ("jpeg", 3, 2, b"\xff\xd8..."))
        self.assertEqual(struct.unpack_from("<I", is_data, 8)[0], 0x18 + 4)

    def test_png_file_is_decoded_when_no_pixels_are_given(self):
        rgba = random_picture(random.Random(2), 9, 7, "alpha")
        file_data = pictures.write_png(9, 7, rgba)
        self.assertEqual(pictures.read_png(file_data), (9, 7, rgba))
        self.assertEqual(pictures.encode_picture(9, 7, None, "p.png", file_data),
                         pictures.encode_picture(9, 7, rgba, "p.png", file_data))
        with self.assertRaises(ValueError):
            pictures.encode_picture(8, 7, None, "p.png", file_data)

    def test_bad_input_is_refused(self):
        with self.assertRaises(ValueError):
            pictures.encode_picture(2, 2, bytes(15), "x.png", b"")
        with self.assertRaises(ValueError):
            pictures.encode_picture(0, 2, b"", "x.png", b"")
        with self.assertRaises(ValueError):
            pictures.encode_picture(1, 1, bytes(4), "no-extension", b"")
        i_data, _ = pictures.encode_picture(20, 20, random_picture(random.Random(3), 20, 20, "alpha"),
                                            "x.png", b"")
        for broken in (i_data[:10], i_data[:-1], i_data[:60], b"\x0b" + i_data[1:],
                       i_data[:3] + b"\x09" + i_data[4:]):
            with self.assertRaises(HMIFormatError):
                pictures.decode_picture(broken)

    def test_jpeg_coded_pictures_are_recognised_not_decoded(self):
        jpeg = b"\xff\xd8\xff\xe0fake\xff\xd9"
        body = struct.pack("<5I", 0, 32, 32, 0, 0) + jpeg
        i_data = struct.pack("<4B2I2H2I", 0x0a, 50, 1, 4, 0, 0x18, 32, 32, len(body), 0) + body
        info = pictures.picture_info(i_data)
        self.assertEqual((info["format"], info["quality"]), ("jpeg", 50))
        self.assertEqual(pictures.picture_jpeg(i_data), jpeg)
        with self.assertRaises(HMIFormatError):
            pictures.decode_picture(i_data)


class Png(unittest.TestCase):
    def chunk(self, kind, body):
        import zlib
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    def png(self, width, height, depth, colour_type, lines, extra=b""):
        import zlib
        return (b"\x89PNG\r\n\x1a\n"
                + self.chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, depth, colour_type, 0, 0, 0))
                + extra + self.chunk(b"IDAT", zlib.compress(b"".join(lines))) + self.chunk(b"IEND", b""))

    def test_filters(self):
        # One row per filter type, all describing the same grey ramp 10, 20, 30.
        rows = [b"\x00\x0a\x14\x1e", b"\x01\x0a\x0a\x0a", b"\x02\x00\x00\x00",
                b"\x03\x05\x05\x05", b"\x04\x00\x00\x00"]
        width, height, rgba = pictures.read_png(self.png(3, 5, 8, 0, rows))
        self.assertEqual((width, height), (3, 5))
        self.assertEqual(rgba, bytes((10, 10, 10, 255, 20, 20, 20, 255, 30, 30, 30, 255)) * 5)

    def test_palette_with_transparency_and_sixteen_bits(self):
        palette = self.chunk(b"PLTE", bytes((255, 0, 0, 0, 255, 0, 0, 0, 255))) + self.chunk(b"tRNS", b"\x80")
        _, _, rgba = pictures.read_png(self.png(3, 1, 2, 3, [b"\x00\x18"], palette))
        self.assertEqual(rgba, bytes((255, 0, 0, 128, 0, 255, 0, 255, 0, 0, 255, 255)))
        # 16-bit RGB keeps the high bytes.
        _, _, rgba = pictures.read_png(self.png(1, 1, 16, 2, [b"\x00\x12\xff\x34\xff\x56\xff"]))
        self.assertEqual(rgba, bytes((0x12, 0x34, 0x56, 255)))
        # Grey with alpha, and grey with a transparent key value.
        _, _, rgba = pictures.read_png(self.png(1, 1, 8, 4, [b"\x00\x40\x20"]))
        self.assertEqual(rgba, bytes((0x40, 0x40, 0x40, 0x20)))
        key = self.chunk(b"tRNS", b"\x00\x07")
        _, _, rgba = pictures.read_png(self.png(2, 1, 8, 0, [b"\x00\x07\x08"], key))
        self.assertEqual(rgba, bytes((7, 7, 7, 0, 8, 8, 8, 255)))


@unittest.skipUnless(SAMPLES, "no sample .HMI file found")
class SampleProjects(unittest.TestCase):
    def test_every_picture_decodes_to_its_source_and_encodes_identically(self):
        checked = 0
        for path in SAMPLES:
            project = Project.load(path)
            for picture in project.pictures():
                if picture["extension"] != "png":
                    continue
                where = "%s %s" % (os.path.basename(path), picture["entry"])
                i_data = project.container.find(picture["entry"]).data
                is_data = project.container.find(picture["entry"] + "s").data
                info = pictures.picture_info(i_data)
                if info["format"] not in ("raw", "runs"):
                    continue
                options = {"raw": info["format"] == "raw", "transparent": info["transparent"]}
                width, height, rgba = pictures.read_png(picture["data"])
                self.assertEqual(pictures.decode_picture(i_data),
                                 (width, height, pictures.quantise(width, height, rgba, **options)), where)
                again = pictures.encode_picture(width, height, rgba, "x.png", picture["data"], **options)
                self.assertEqual(again[0], i_data, where)
                self.assertEqual(again[1], is_data, where)
                checked += 1
        self.assertTrue(checked, "the samples hold no PNG pictures")


if __name__ == "__main__":
    unittest.main()
