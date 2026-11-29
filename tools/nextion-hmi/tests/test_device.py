"""
Device settings of an open project (device.py): model, direction, encoding.

  cd tools/nextion-hmi && python3 -m unittest discover tests -p test_device.py -v

No editor is needed. What the editor's Device dialog writes is in the test
data: `device_font_hashes.json` (fonts as the editor stored them after turning
a project) and `device_encodings.json` (a line of probe characters as the
editor rewrote it into each encoding). The tests on the development sample
are skipped without it.
"""
import hashlib
import json
import os
import random
import struct
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

from nextion_hmi import Project, catalog, device, newproject  # noqa: E402
from nextion_hmi.checksum import main_checksum  # noqa: E402
from nextion_hmi.container import Container, HMIFormatError  # noqa: E402

SAMPLE = os.path.expanduser("~/.local/share/nextion-hmi-dev/samples/total.HMI")
FONT_HASHES = json.loads((HERE / "device_font_hashes.json").read_text())
ENCODED = json.loads((HERE / "device_encodings.json").read_text())


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def utf8(text):
    """Text as the library holds a utf-8 project's: one character per byte."""
    return text.encode("utf-8").decode("latin-1")


def project_with_things(encoding="utf-8", direction=0):
    """A new project with a font, a text and a button, and code beyond ASCII."""
    project = newproject.new_project("NX4827P043_011", direction=direction, encoding=encoding,
                                     starter_font=True)
    page = project.page(0)
    text = catalog.new_component(116, "t0")
    text.move(x=300, y=200, w=150, h=40)
    button = catalog.new_component(98, "b0")
    button.move(x=10, y=10, w=100, h=30)
    page.add_component(text)
    page.add_component(button)
    return project


class Fonts(unittest.TestCase):
    def test_catalog_fonts_turn_as_the_editor_turns_them(self):
        for name, expected in FONT_HASHES["catalog"].items():
            upright = (catalog.DATA / "fonts" / name).read_bytes()
            self.assertEqual(device.font_direction(upright), 0)
            for direction in (90, 180, 270):
                turned = device.rotate_font(upright, direction)
                self.assertEqual(sha256(turned), expected[str(direction)], "%s at %d" % (name, direction))
                self.assertEqual(device.font_direction(turned), direction)
                # From any direction to any other, and back.
                self.assertEqual(device.rotate_font(turned, 0), upright)
                self.assertEqual(device.upright_font(turned), upright)
                other = (direction + 90) % 360
                self.assertEqual(device.rotate_font(turned, other), device.rotate_font(upright, other))

    @unittest.skipUnless(os.path.exists(SAMPLE), "no development sample")
    def test_sample_fonts_turn_as_the_editor_turns_them(self):
        project = Project.load(SAMPLE)
        for entry, expected in FONT_HASHES["sample"].items():
            upright = project.container.find(entry).data
            if len(upright) > 1000000 and not os.environ.get("HMI_SLOW_TESTS"):
                continue      # the 54880-glyph font: 15 s; HMI_SLOW_TESTS=1 includes it
            for direction in (90, 180, 270):
                self.assertEqual(sha256(device.rotate_font(upright, direction)), expected[str(direction)],
                                 "%s at %d" % (entry, direction))

    def test_random_bitmaps_survive_every_turn(self):
        # Both codings, every run length: what is decoded after a turn is the turned bitmap.
        rng = random.Random(7)
        height = 13
        glyphs = []
        for index in range(60):
            width = rng.randint(1, 40)
            mode = 1 if index % 2 else 3
            levels = (0, 7) if mode == 1 else (0, 0, 7, 7, 1, 2, 3, 4, 5, 6)
            pixels = bytearray()
            while len(pixels) < width * height:
                pixels += bytes((rng.choice(levels),)) * rng.choice((1, 1, 2, 3, 5, 8, 31, 32, 40, 70))
            glyphs.append((0x20 + index, width, mode, bytes(pixels[:width * height])))
        names = b"testutf-8"
        table, body = bytearray(), bytearray()
        for code, width, mode, pixels in glyphs:
            data = bytes((mode,)) + device._ENCODERS[mode](pixels)
            table += struct.pack("<HBBB", code, width, 0, 0) + (len(glyphs) * 10 + len(body)).to_bytes(3, "little") \
                + struct.pack("<H", len(data))
            body += data
        header = bytearray(0x2C)
        header[0:4] = b"\x04\xff\x00\x0a"
        header[7] = height
        struct.pack_into("<I", header, 0x0C, len(glyphs))
        header[0x10], header[0x11] = 6, len(names)
        struct.pack_into("<II", header, 0x14, len(names) + len(table) + len(body), 0x2C)
        struct.pack_into("<I", header, 0x20, 4)
        font = bytes(header) + names + bytes(table) + bytes(body)

        def bitmaps(data):
            at = 0x2C + data[0x11]
            out = {}
            for code, advance, left, right, low, high, length in struct.iter_unpack(
                    "<HBBBHBH", data[at:at + len(glyphs) * 10]):
                start = at + (low | high << 16)
                levels = device._LEVELS[data[start]]
                out[code] = b"".join(levels[b] for b in data[start + 1:start + length])
            return out

        upright = bitmaps(font)
        for code, width, mode, pixels in glyphs:
            self.assertEqual(upright[code], pixels)
        for direction, turns in ((90, 1), (180, 2), (270, 3)):
            turned = device.rotate_font(font, direction)
            got = bitmaps(turned)
            for code, width, mode, pixels in glyphs:
                self.assertEqual(got[code], device._turn(pixels, width, height, turns), (code, direction))
            # The data starts on a multiple of 8 after the table, as the editor writes it.
            at = 0x2C + turned[0x11]
            first = min(int.from_bytes(turned[at + i * 10 + 5:at + i * 10 + 8], "little") for i in range(len(glyphs)))
            self.assertEqual(first, -(-len(glyphs) * 10 // 8) * 8)
            self.assertEqual(struct.unpack_from("<I", turned, 0x14)[0], len(turned) - 0x2C)
            self.assertEqual(bitmaps(device.rotate_font(turned, 0)), upright)

    def test_turning_a_bitmap(self):
        # 3 wide, 2 high:  a b c / d e f
        pixels = bytes(b"abcdef")
        self.assertEqual(device._turn(pixels, 3, 2, 1), b"daebfc")    # clockwise: d a / e b / f c
        self.assertEqual(device._turn(pixels, 3, 2, 2), b"fedcba")
        self.assertEqual(device._turn(pixels, 3, 2, 3), b"cfbead")    # c f / b e / a d
        self.assertEqual(device._turn(pixels, 3, 2, 0), pixels)

    def test_what_is_not_a_font(self):
        with self.assertRaises(HMIFormatError):
            device.font_direction(b"nothing")
        self.assertEqual(device.upright_font(b"nothing"), b"nothing")


class Change(unittest.TestCase):
    def test_reading(self):
        project = project_with_things(direction=180)
        settings = project.device()
        self.assertEqual((settings["model"]["name"], settings["series"], settings["direction"],
                          settings["encoding"], settings["width"], settings["height"]),
                         ("NX4827P043_011", "Intelligent", 180, "utf-8", 480, 272))

    def test_nothing_asked_changes_nothing(self):
        project = project_with_things()
        before = project.to_bytes()
        for arguments in ({}, {"model": "NX4827P043_011", "direction": 0, "encoding": "utf-8"}):
            answer = project.set_device(**arguments)
            self.assertEqual((answer["changes"], answer["warnings"]), ([], []))
            self.assertEqual(project.to_bytes(), before)

    def test_direction(self):
        project = project_with_things()
        upright = project.container.find("0.zi").data
        answer = project.set_device(direction=90)
        self.assertTrue(project.settings_checksum_ok())
        self.assertEqual(project.device()["direction"], 90)
        self.assertEqual((answer["device"]["width"], answer["device"]["height"]), (272, 480))
        own = project.page(0).components[0]
        self.assertEqual([own.get(n) for n in ("x", "y", "w", "h", "endx", "endy")], [0, 0, 272, 480, 271, 479])
        # No component moves; the one outside the new screen is named.
        self.assertEqual([(c.get("x"), c.get("y")) for c in project.page(0).components[1:]], [(300, 200), (10, 10)])
        self.assertTrue(any("page0.t0" in w and "off the screen" in w for w in answer["warnings"]), answer)
        self.assertFalse(any("b0" in w for w in answer["warnings"]))
        # The font is stored for the new direction, as the editor stores it.
        self.assertEqual(sha256(project.container.find("0.zi").data),
                         FONT_HASHES["catalog"]["16ascii-ascii-68f148b6.zi"]["90"])
        self.assertTrue(any("1 font stored again for 90" in c for c in answer["changes"]))
        # Only the direction byte and the checksum of main.HMI differ from a 0 project.
        fresh = project_with_things().container.find("main.HMI").data
        now = project.container.find("main.HMI").data
        self.assertEqual([i for i in range(4, len(now)) if now[i] != fresh[i]], [device.DIRECTION_AT])
        # 180 keeps the size; back to 0 is the original font.
        answer = project.set_device(direction=270)
        self.assertFalse(any("Screen:" in c for c in answer["changes"]))
        project.set_device(direction=0)
        self.assertEqual(project.container.find("0.zi").data, upright)
        Project(Container.from_bytes(project.to_bytes()))

    def test_model(self):
        project = project_with_things()
        answer = project.set_device(model="NX8048P050_011")
        self.assertEqual(project.model_id, 0x55953D88)
        self.assertEqual((project.page(0).components[0].get("w"), project.page(0).components[0].get("h")), (800, 480))
        self.assertEqual(answer["warnings"], [])
        self.assertEqual(len(answer["changes"]), 2)
        # Another series: the series byte follows, and nothing is converted.
        before = [c.to_bytes() for c in project.page(0).components[1:]]
        answer = project.set_device(model="NX3224T024", direction=90)
        data = project.container.find("main.HMI").data
        self.assertEqual((data[device.SERIES_AT], data[device.DIRECTION_AT]), (0, 1))
        self.assertEqual(struct.unpack_from("<I", data, 0)[0], main_checksum(data))
        self.assertEqual((project.device()["width"], project.device()["height"]), (320, 240))
        self.assertEqual([c.to_bytes() for c in project.page(0).components[1:]], before)
        self.assertTrue(any("from the Intelligent series to the Basic series" in w for w in answer["warnings"]))
        self.assertTrue(any("page0.t0" in w and "over the edge" in w for w in answer["warnings"]), answer["warnings"])

    def test_keyboard_pages_are_named_when_the_screen_changes(self):
        project = project_with_things()
        keyboard = catalog.new_page_for(project, "keybdA", "keybdA")
        project.set_pages([project.page(0), keyboard])
        answer = project.set_device(direction=180)
        self.assertFalse(any("keybdA" in w for w in answer["warnings"]))
        answer = project.set_device(direction=90)
        self.assertTrue(any("keybdA" in w and "Please reset system page" in w for w in answer["warnings"]))

    def test_preview_changes_nothing(self):
        project = project_with_things()
        before = project.to_bytes()
        answer = project.set_device(model="NX1060P101_011", direction=270, encoding="ascii", apply=False)
        self.assertEqual(project.to_bytes(), before)
        self.assertEqual((answer["device"]["width"], answer["device"]["height"], answer["device"]["encoding"]),
                         (600, 1024, "ascii"))
        self.assertEqual(len(answer["changes"]), 5)
        applied = project.set_device(model="NX1060P101_011", direction=270, encoding="ascii")
        self.assertEqual(applied, answer)

    def test_encoding_rewrites_code_and_leaves_attributes(self):
        project = project_with_things(encoding="utf-8")
        page = project.page(0)
        page.component("t0").set("txt", utf8("né"))
        page.component("b0").set_event_code("codesup", utf8('t0.txt="é€"\n//plain'))
        project.startup_script = project.startup_script + utf8("//çé") + "\r\n"
        answer = project.set_device(encoding="iso-8859-1")
        self.assertEqual(project.device()["encoding"], "iso-8859-1")
        # As the editor does: é is one byte now, the euro sign is lost, the attribute keeps its bytes.
        self.assertEqual(page.component("b0").events["codesup"], ['t0.txt="\xe9?"', "//plain"])
        self.assertTrue(project.startup_script.endswith("//\xe7\xe9\r\n"))
        self.assertEqual(page.component("t0").attributes["txt"], "né".encode("utf-8"))
        self.assertEqual(page.reserved[3], 3)
        self.assertTrue(any("2 lines of code" in c for c in answer["changes"]), answer["changes"])
        self.assertTrue(any('became "?"' in w and "page0.b0 codesup line 1" in w for w in answer["warnings"]))
        self.assertTrue(any("page0.t0.txt" in w and "not converted" in w for w in answer["warnings"]))
        # And on into another one.
        project.set_device(encoding="gb2312")
        self.assertEqual(page.component("b0").events["codesup"][0].encode("latin-1"), b't0.txt="\xa8\xa6?"')
        self.assertTrue(project.startup_script.endswith("//?\xa8\xa6\r\n"))
        Project(Container.from_bytes(project.to_bytes()))

    def test_a_page_is_read_in_the_encoding_its_header_names(self):
        project = project_with_things(encoding="utf-8")
        page = project.page(0)
        page.component("b0").set_event_code("codesup", utf8("//é"))
        # A page last saved by an editor before 1.68.2 names no encoding: the project's counts.
        page.reserved = page.reserved[:3] + b"\0" + page.reserved[4:]
        project.set_device(encoding="iso-8859-1")
        self.assertEqual(page.component("b0").events["codesup"], ["//\xe9"])
        self.assertEqual(page.reserved[3], 0)

    def test_transcode_as_the_editor_does(self):
        # One line of probe characters, as the editor rewrote it from utf-8 into each encoding.
        probe = ENCODED["probe"]
        self.assertEqual(len(ENCODED["encoded"]), 23)
        for name, expected in ENCODED["encoded"].items():
            got, lost = device.transcode(utf8(probe), "utf-8", name)
            self.assertEqual(got.encode("latin-1").hex(), expected, name)
        self.assertEqual(device.transcode("plain", "utf-8", "big5"), ("plain", 0))
        self.assertEqual(device.transcode("\xe9", "iso-8859-1", "utf-8"), (utf8("é"), 0))
        self.assertEqual(device.transcode("\xff\xfe", "utf-8", "iso-8859-1"), ("??", 2))      # no utf-8 at all

    def test_what_is_refused(self):
        project = project_with_things()
        before = project.to_bytes()
        for arguments, error in (({"model": "NX0000"}, KeyError), ({"direction": 45}, ValueError),
                                 ({"encoding": "latin1"}, ValueError)):
            with self.assertRaises(error):
                project.set_device(**arguments)
        self.assertEqual(project.to_bytes(), before)
        # A model the table lacks: its screen in another direction can't be told.
        entry = project.container.find("main.HMI")
        data = bytearray(entry.data)
        struct.pack_into("<I", data, device.MODEL_AT, 0x12345678)
        struct.pack_into("<I", data, 0, main_checksum(data))
        entry.data = bytes(data)
        self.assertIsNone(project.device()["model"])
        self.assertIn("unknown model 0x12345678", project.model_name)
        with self.assertRaises(ValueError):
            project.set_device(direction=90)
        project.set_device(encoding="ascii")                 # this needs no model
        project.set_device(model="NX4827P043_011", direction=90)
        self.assertEqual(project.device()["width"], 272)

    @unittest.skipUnless(os.path.exists(SAMPLE), "no development sample")
    def test_the_sample_turned(self):
        project = Project.load(SAMPLE)
        small = [entry for entry in FONT_HASHES["sample"] if len(project.container.find(entry).data) < 1000000]
        if not os.environ.get("HMI_SLOW_TESTS"):
            # Leave the 54880-glyph font out of this run: 5 s more.
            big = [n for k, n in project.resources() if k == "zi" and n not in small]
            for name in big:
                project.remove_font([f["entry"] for f in project.fonts()].index(name))
        answer = project.set_device(direction=90)
        for entry in small:
            self.assertEqual(sha256(project.container.find(entry).data), FONT_HASHES["sample"][entry]["90"], entry)
        self.assertTrue(all(page.components[0].get("w") == 272 and page.components[0].get("h") == 480
                            for page in project.pages.values()))
        self.assertTrue(any("keybdA" in w for w in answer["warnings"]))
        self.assertTrue(any("off the screen" in w for w in answer["warnings"]))
        self.assertTrue(any("Pictures are stored for the new direction" in c for c in answer["changes"]))


class Server(unittest.TestCase):
    def setUp(self):
        import importlib.machinery
        import importlib.util
        import tempfile
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        loader = importlib.machinery.SourceFileLoader("hmi_server_device_test", str(HERE.parent / "hmi-server"))
        spec = importlib.util.spec_from_loader(loader.name, loader)
        self.server = importlib.util.module_from_spec(spec)
        writes, sys.dont_write_bytecode = sys.dont_write_bytecode, True
        try:
            loader.exec_module(self.server)
        finally:
            sys.dont_write_bytecode = writes
        self.server.SESSIONS_DIR = Path(folder.name) / "sessions"
        self.server.BACKUPS_DIR = Path(folder.name) / "backups"
        self.server.warm_compiler = lambda: None

    def refused(self, call, body):
        with self.assertRaises(self.server.ApiError) as caught:
            call(body)
        return caught.exception

    def test_status_and_models(self):
        self.assertTrue(self.server.features()["newProject"])
        answer = self.server.models_json()
        json.dumps(answer)
        self.assertEqual(sum(len(s["models"]) for s in answer["series"]), 27)
        self.assertEqual(answer["directions"], [0, 90, 180, 270])
        self.assertEqual(answer["defaults"], {"direction": 0, "encoding": "iso-8859-1"})
        self.assertEqual([e["name"] for e in answer["encodings"] if e["exact"]], ["ascii", "iso-8859-1"])
        self.assertTrue(all(e["note"] for e in answer["encodings"]))
        self.assertIn("one byte per character", answer["encodings"][-1]["note"])
        self.assertEqual(answer["starterFont"], {"name": "16ascii", "height": 16, "encoding": "ascii"})
        self.assertEqual(answer["editor"], "1.68.2")

    def test_new_is_a_session_like_open(self):
        project = self.server.create_project({"name": "my display.HMI", "model": "NX4827P043_011",
                                              "direction": 90, "encoding": "iso-8859-1", "starterFont": True})
        self.assertEqual((project["name"], project["width"], project["height"], project["version"]),
                         ("my display.HMI", 272, 480, 1))
        self.assertEqual([p["name"] for p in project["pages"]], ["page0"])
        self.assertEqual(len(project["fonts"]), 1)
        session = self.server.session_for(project["session"])
        made = newproject.new_project("NX4827P043_011", 90, "iso-8859-1", starter_font=True)
        self.assertEqual(session.hmi.read_bytes(), made.to_bytes())     # what GET /api/file hands out
        for body in ({"model": "NX1"}, {"model": "NX4827P043_011", "direction": 45},
                     {"model": "NX4827P043_011", "encoding": "x"}, {}):
            self.assertEqual(self.refused(self.server.create_project, body).status, 400, body)

    def test_device(self):
        project = self.server.create_project({"name": "d.HMI", "model": "NX4827P043_011", "starterFont": True})
        session = project["session"]
        answer = self.server.change_device({"session": session, "preview": True})
        self.assertEqual((answer["changes"], answer["warnings"]), ([], []))
        self.assertEqual((answer["device"]["direction"], answer["device"]["encoding"],
                          answer["device"]["model"]["name"]), (0, "iso-8859-1", "NX4827P043_011"))
        self.assertNotIn("project", answer)
        preview = self.server.change_device({"session": session, "direction": 90, "preview": True})
        self.assertEqual(self.server.session_for(session).version, 1)
        self.assertTrue(any("272 × 480" in c for c in preview["changes"]))
        applied = self.server.change_device({"session": session, "direction": 90})
        self.assertEqual((applied["changes"], applied["warnings"]), (preview["changes"], preview["warnings"]))
        self.assertEqual((applied["project"]["width"], applied["project"]["height"], applied["project"]["version"]),
                         (272, 480, 2))
        self.assertEqual(Project.load(self.server.session_for(session).hmi).device()["direction"], 90)
        # The same again changes nothing and writes nothing.
        again = self.server.change_device({"session": session, "direction": 90})
        self.assertEqual((again["changes"], again["project"]["version"]), ([], 2))
        self.assertEqual(self.refused(self.server.change_device, {"session": session, "model": "NX1"}).status, 400)
        self.assertEqual(self.refused(self.server.change_device, {"session": "gone"}).status, 410)


if __name__ == "__main__":
    unittest.main()
