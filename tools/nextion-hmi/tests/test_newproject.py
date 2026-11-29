"""
New projects (newproject.py), the model table, and the `hmi` commands for them.

  cd tools/nextion-hmi && python3 -m unittest discover tests -p test_newproject.py -v

No editor and no sample is needed: `newproject_hashes.json` holds the SHA-256
of every project Nextion Editor 1.68.2 made when the table was harvested
(dev/harvest_models.py: every model in every direction, every encoding, the
two Ignore boxes), and the tests make the same projects and compare.
"""
import contextlib
import hashlib
import io
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

from nextion_hmi import Project, __main__ as cli, device, newproject  # noqa: E402
from nextion_hmi.container import Container  # noqa: E402
from nextion_hmi.project import MODELS  # noqa: E402

HASHES = json.loads((HERE / "newproject_hashes.json").read_text())["projects"]


def run_cli(*argv):
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        status = cli.main(list(argv))
    return status, out.getvalue(), err.getvalue()


class Table(unittest.TestCase):
    def test_what_the_editor_offers(self):
        series = device.series()
        self.assertEqual([(s["name"], s["code"], len(s["models"])) for s in series],
                         [("Basic", 0, 7), ("Discovery", 100, 3), ("Enhanced", 1, 7),
                          ("Intelligent", 3, 6), ("Edge", 6, 4)])
        models = device.models()
        self.assertEqual(len(models), 27)
        self.assertEqual(len({m["id"] for m in models}), 27)
        self.assertEqual(len({m["name"] for m in models}), 27)
        for s in series:
            self.assertTrue(s["note"], s["name"])
        for model in models:
            self.assertRegex(model["name"], r"^NX\d{4}[TFKPE]\d{3}_011$")
            # The part number spells the resolution and the size.
            digits = model["name"][2:6]
            spelled = {"3224": (240, 320), "4024": (240, 400), "4832": (320, 480), "4827": (480, 272),
                       "8048": (800, 480), "1060": (1024, 600), "4848": (480, 480), "4880": (480, 800)}
            self.assertEqual((model["width"], model["height"]), spelled[digits], model["name"])
            self.assertEqual(model["inch"], "%d.%d" % (int(model["name"][7:9]), int(model["name"][9])))

    def test_the_models_the_samples_are_for(self):
        self.assertEqual(device.find_model("NX4827P043_011")["id"], 0x181169DA)
        self.assertEqual(device.find_model("NX8048T050_011")["id"], 0x87AD3AE3)
        self.assertEqual(MODELS[0x181169DA], 'NX4827P043_011 (Intelligent 4.3", 480x272)')
        self.assertEqual(len(MODELS), 27)

    def test_find_model(self):
        self.assertEqual(device.find_model("nx4827p043")["name"], "NX4827P043_011")
        self.assertEqual(device.find_model(0x181169DA)["name"], "NX4827P043_011")
        self.assertEqual(device.find_model(device.find_model("NX1060P101_011"))["inch"], "10.1")
        with self.assertRaises(KeyError) as caught:
            device.find_model("NX4827")
        self.assertIn("NX4827T043_011", str(caught.exception))     # the near misses are named
        with self.assertRaises(KeyError):
            device.find_model(12345)
        with self.assertRaises(KeyError):
            device.find_model("")

    def test_encodings(self):
        encodings = device.encodings()
        self.assertEqual(len(encodings), 24)
        self.assertEqual(len({e["code"] for e in encodings}), 24)
        self.assertEqual(device.default_encoding(), "iso-8859-1")
        self.assertEqual([device.encoding_code(n) for n in ("ascii", "gb2312", "iso-8859-1", "UTF-8")],
                         [1, 2, 3, 0x18])
        self.assertEqual(device.encoding_name(0x18), "utf-8")
        self.assertIsNone(device.encoding_name(0))
        for encoding in encodings:
            "x".encode(encoding["codec"])                             # Python knows each one
        self.assertEqual([e["name"] for e in encodings if e["bytes"]], ["ascii", "iso-8859-1"])
        with self.assertRaises(ValueError):
            device.encoding_code("latin1")

    def test_screen_size(self):
        model = device.find_model("NX4827P043_011")
        self.assertEqual([device.screen_size(model, d) for d in (0, 90, 180, 270)],
                         [(480, 272), (272, 480), (480, 272), (272, 480)])
        for bad in (45, 1, True, "90", None):
            with self.assertRaises(ValueError):
                device.screen_size(model, bad)


class NewProject(unittest.TestCase):
    def test_every_project_the_editor_made_is_made_alike(self):
        self.assertEqual(len(HASHES), 139)
        seen = set()
        for model, direction, encoding, ignore_pictures, ignore_libraries, expected in HASHES:
            project = newproject.new_project(model, direction=direction, encoding=encoding,
                                             ignore_pictures=ignore_pictures,
                                             ignore_libraries=ignore_libraries)
            self.assertEqual(hashlib.sha256(project.to_bytes()).hexdigest(), expected,
                             "%s at %d in %s" % (model, direction, encoding))
            seen.add((model, direction))
        # Every model in every direction is among them.
        self.assertEqual(len(seen), 27 * 4)

    def test_what_is_in_it(self):
        project = newproject.new_project("NX8048P070_011", direction=270, encoding="utf-8")
        self.assertEqual([e.name for e in project.container.entries], ["Program.s", "0.pa", "main.HMI"])
        self.assertEqual(project.resources(), [("pa", "0.pa")])
        self.assertTrue(project.settings_checksum_ok())
        page = project.page(0)
        self.assertEqual((page.name, len(page.components)), ("page0", 1))
        own = page.components[0]
        self.assertEqual([own.get(n) for n in ("x", "y", "w", "h", "endx", "endy")], [0, 0, 480, 800, 479, 799])
        self.assertEqual(page.reserved[3], 0x18)
        self.assertIn("page 0", project.startup_script)
        self.assertEqual(project.check(), [])
        self.assertEqual(project.device(), {
            "model": device.find_model("NX8048P070_011"), "modelId": 0xDA27BAA7,
            "series": "Intelligent", "seriesCode": 3, "direction": 270, "encoding": "utf-8",
            "encodingCode": 0x18, "width": 480, "height": 800})
        self.assertEqual(project.model_name, 'NX8048P070_011 (Intelligent 7.0", 800x480)')
        self.assertEqual(project.editor_version, 68)
        # It reads back as it was written.
        again = Project(Container.from_bytes(project.to_bytes()))
        self.assertEqual(again.to_bytes(), project.to_bytes())

    def test_defaults_are_the_editors(self):
        project = newproject.new_project("NX4827T043")
        settings = project.device()
        self.assertEqual((settings["direction"], settings["encoding"]), (0, "iso-8859-1"))

    def test_starter_font(self):
        plain = newproject.new_project("NX4827P043_011", direction=90)
        project = newproject.new_project("NX4827P043_011", direction=90, starter_font=True)
        self.assertEqual(plain.fonts(), [])
        fonts = project.fonts()
        self.assertEqual([(f["id"], f["name"], f["encoding"], f["height"]) for f in fonts],
                         [(0, "16ascii", "ascii", 16)])
        self.assertEqual(project.resources(), [("zi", "0.zi"), ("pa", "0.pa")])
        data = project.container.find("0.zi").data
        self.assertEqual(device.font_direction(data), 90)             # stored for the project's direction
        self.assertEqual(device.upright_font(data), newproject.starter_font_data())
        Project(Container.from_bytes(project.to_bytes()))

    def test_what_is_refused(self):
        for arguments, error in ((("NX0000X000_011",), KeyError), (("NX4827P043_011", 45), ValueError),
                                 (("NX4827P043_011", 0, "latin1"), ValueError)):
            with self.assertRaises(error):
                newproject.new_project(*arguments)

    def test_a_page_added_later_says_the_projects_encoding(self):
        # The catalog's blank page was saved in a utf-8 project; in another
        # project its header must name that project's encoding (device.py).
        from nextion_hmi import catalog
        project = newproject.new_project("NX4827P043_011", encoding="iso-8859-1")
        page = catalog.new_page("blank", "second")
        self.assertEqual(page.reserved[3], 0x18)
        project.set_pages([project.page(0), page])
        self.assertEqual([p.reserved[3] for p in project.pages.values()], [3, 3])
        again = Project(Container.from_bytes(project.to_bytes()))
        self.assertEqual([p.reserved[3] for p in again.pages.values()], [3, 3])


class CommandLine(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)

    def test_models(self):
        status, out, _ = run_cli("models")
        self.assertEqual(status, 0)
        self.assertEqual(sum(1 for line in out.splitlines() if line.startswith("  NX")), 27)
        for name in ("Basic", "Discovery", "Enhanced", "Intelligent", "Edge", "NX1060P101_011", "0x181169da"):
            self.assertIn(name, out)
        status, out, _ = run_cli("models", "4827")
        self.assertEqual([line.split()[0] for line in out.splitlines() if line.startswith("  NX")],
                         ["NX4827T043_011", "NX4827K043_011", "NX4827P043_011"])
        status, out, _ = run_cli("models", "800x480", "7.0", "--format", "json")
        self.assertEqual([m["name"] for m in json.loads(out)],
                         ["NX8048T070_011", "NX8048K070_011", "NX8048P070_011"])
        self.assertEqual(run_cli("models", "nothing-like-this")[0], 1)
        status, out, _ = run_cli("models", "--encodings")
        self.assertEqual(len(out.splitlines()), 24)
        self.assertIn("iso-8859-1       code 0x03  (the editor's default)", out)

    def test_new_and_device(self):
        target = self.folder / "made.HMI"
        status, out, err = run_cli("new", str(target), "--model", "NX4827P043_011", "--direction", "90",
                                   "--encoding", "utf-8")
        self.assertEqual((status, err), (0, ""))
        self.assertIn("272 x 480 at 90°, text in utf-8", out)
        expected = next(row[5] for row in HASHES if row[:3] == ["NX4827P043_011", 90, None])
        made = newproject.new_project("NX4827P043_011", 90)
        self.assertEqual(hashlib.sha256(made.to_bytes()).hexdigest(), expected)
        self.assertEqual(Project.load(target).device()["encoding"], "utf-8")
        # Never over an existing file.
        self.assertEqual(run_cli("new", str(target), "--model", "NX4827P043_011")[0], 1)
        self.assertEqual(run_cli("new", str(self.folder / "x.HMI"), "--model", "NX1")[0], 1)
        self.assertFalse((self.folder / "x.HMI").exists())

        status, out, _ = run_cli("device", str(target))
        self.assertEqual(out.strip(), 'NX4827P043_011 (Intelligent 4.3", 480x272), 272 x 480 at 90°, text in utf-8')
        changed = self.folder / "changed.HMI"
        status, out, err = run_cli("device", str(target), "-o", str(changed), "--model", "NX8048P050_011",
                                   "--direction", "0")
        self.assertEqual(status, 0, err)
        self.assertIn("Screen: 800 × 480 pixels instead of 272 × 480", out)
        after = Project.load(changed)
        self.assertEqual((after.device()["width"], after.device()["height"]), (800, 480))
        self.assertEqual(run_cli("device", str(target), "-o", str(self.folder / "same.HMI"), "--direction", "90")[0], 1)
        self.assertEqual(run_cli("device", str(target), "--direction", "0")[0], 2)   # a change needs -o

    def test_info_names_every_model(self):
        for model in ("NX3224F024_011", "NX4880E043_011"):
            target = self.folder / (model + ".HMI")
            run_cli("new", str(target), "--model", model)
            status, out, _ = run_cli("info", str(target))
            self.assertIn("model: %s (" % model, out)


if __name__ == "__main__":
    unittest.main()
