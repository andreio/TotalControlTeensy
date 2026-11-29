"""
hmi-server's picture calls (stable picture ids) and its firmware answer.

  cd tools/nextion-hmi && python3 -m unittest discover tests -v

The server's functions are called directly, with no port opened, its data
folder pointed at a temporary one and the headless editor never started. The
development sample is read; nothing is written outside the temporary folder.
"""
import base64
import importlib.machinery
import importlib.util
import os
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

from nextion_hmi import Project, ids  # noqa: E402
from nextion_hmi.pictures import write_png  # noqa: E402

SAMPLE = os.path.expanduser("~/.local/share/nextion-hmi-dev/samples/total.HMI")


def load_server():
    loader = importlib.machinery.SourceFileLoader("hmi_server_under_test", str(HERE.parent / "hmi-server"))
    spec = importlib.util.spec_from_loader(loader.name, loader)
    module = importlib.util.module_from_spec(spec)
    writes, sys.dont_write_bytecode = sys.dont_write_bytecode, True   # leave no .pyc beside the script
    try:
        loader.exec_module(module)
    finally:
        sys.dont_write_bytecode = writes
    return module


@unittest.skipUnless(os.path.exists(SAMPLE), "no development sample")
class Pictures(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.server = load_server()
        self.server.SESSIONS_DIR = Path(self.folder.name) / "sessions"
        self.server.BACKUPS_DIR = Path(self.folder.name) / "backups"
        self.server.warm_compiler = lambda: None
        with open(SAMPLE, "rb") as f:
            self.project = self.server.open_session("total.HMI", f.read())
        self.session = self.project["session"]

    def listing(self, project):
        return [(p["id"], p.get("fileName"), p["free"]) for p in project["pictures"]]

    def put(self, name, colour, **more):
        rgba = bytes(colour) * 4
        return self.server.set_picture({
            "session": self.session, "id": None, "fileName": name, "width": 2, "height": 2,
            "file": base64.b64encode(write_png(2, 2, rgba)).decode(),
            "rgba": base64.b64encode(rgba).decode(), **more})

    def refused(self, call, body):
        with self.assertRaises(self.server.ApiError) as caught:
            call(body)
        return caught.exception

    def test_status(self):
        features = self.server.features()
        self.assertTrue(features["stablePictureIds"])
        self.assertTrue(features["firmware"])

    def test_delete_keeps_ids_and_add_can_take_the_free_one(self):
        count = len(self.project["pictures"])
        self.assertGreaterEqual(count, 3)
        self.assertEqual(self.listing(self.project), [(i, None, False) for i in range(count)])
        before = ids.picture_map(Project.load(SAMPLE))

        # In use: refused with the users, as before; nothing changed.
        error = self.refused(lambda body: self.server.remove_resource(body, "picture"),
                             {"session": self.session, "id": 1})
        self.assertEqual(error.status, 409)
        self.assertIn("picture 1 is still used by: ", str(error))

        answer = self.server.remove_resource({"session": self.session, "id": 1, "force": True}, "picture")
        self.assertEqual(self.listing(answer["project"]),
                         [(i, "_free.png" if i == 1 else None, i == 1) for i in range(count)])
        self.assertTrue(all("free id" in warning for warning in answer["warnings"]), answer["warnings"])
        self.assertEqual(answer["project"]["pictures"][1]["width"], 1)
        error = self.refused(lambda body: self.server.remove_resource(body, "picture"),
                             {"session": self.session, "id": 1, "force": True})
        self.assertEqual((error.status, str(error)), (400, "picture 1 is already a free id"))

        answer = self.put("_gen.toggle.ab12.png", (255, 0, 0, 255))
        self.assertEqual(answer["id"], count)                                # appended
        answer = self.put("_gen.tile.cd34.png", (0, 255, 0, 255), reuseFree=True)
        self.assertEqual(answer["id"], 1)                                    # the free id
        answer = self.put("plain.png", (0, 0, 255, 255), reuseFree=True)
        self.assertEqual(answer["id"], count + 1)                            # nothing free: appended
        self.assertEqual(self.listing(answer["project"])[1], (1, "_gen.tile.cd34.png", False))
        self.assertEqual(self.listing(answer["project"])[count:],
                         [(count, "_gen.toggle.ab12.png", False), (count + 1, "plain.png", False)])

        # The file the browser writes back: no surviving picture moved.
        session = self.server.session_for(self.session)
        changes = ids.diff_pictures(before, ids.picture_map(Project.load(session.hmi)))
        self.assertEqual(ids.moved(changes), [])
        self.assertEqual([(c["from"], c["to"], c.get("replaced", False)) for c in changes],
                         [(1, 1, True), (None, count, False), (None, count + 1, False)])

    def test_the_last_picture_is_really_removed(self):
        count = len(self.project["pictures"])
        answer = self.put("last.png", (1, 2, 3, 255))
        self.assertEqual(answer["id"], count)
        answer = self.server.remove_resource({"session": self.session, "id": count}, "picture")
        self.assertEqual(self.listing(answer["project"]), self.listing(self.project))

    def test_compacting_needs_consent(self):
        count = len(self.project["pictures"])
        nothing = self.server.compact_pictures({"session": self.session})
        self.assertEqual((nothing["idChanges"], nothing["project"]["version"]), ([], 1))
        self.server.remove_resource({"session": self.session, "id": 0, "force": True}, "picture")
        version = self.server.session_for(self.session).version
        error = self.refused(self.server.compact_pictures, {"session": self.session})
        self.assertEqual(error.status, 409)
        self.assertEqual([(c["from"], c["to"]) for c in error.extra["idChanges"]],
                         [(i, i - 1) for i in range(1, count)])
        self.assertTrue(all(c["picture"] for c in error.extra["idChanges"]))
        self.assertEqual(self.server.session_for(self.session).version, version)   # nothing written
        answer = self.server.compact_pictures({"session": self.session, "allowIdChanges": True})
        self.assertEqual(answer["idChanges"], error.extra["idChanges"])
        self.assertEqual(self.listing(answer["project"]), [(i, None, False) for i in range(count - 1)])
        self.assertIsInstance(answer["warnings"], list)

    def test_firmware(self):
        with open(os.path.join(self.folder.name, "display.h"), "w") as f:
            f.write("enum NEXTION_PAGE { MAIN_PAGE };\nenum NEXTION_BUTTONS { EDIT = 3 };\n"
                    "void f() { NEXTION_PRINT(\"page %d\", 0); }\n")
        self.server.FIRMWARE_SRC = self.folder.name
        info = self.server.firmware_json()
        self.assertEqual((info["available"], info["root"]), (True, self.folder.name))
        self.assertEqual([(p["name"], p["value"], p["at"]) for p in info["pages"]],
                         [("MAIN_PAGE", 0, {"file": "display.h", "line": 1})])
        self.assertEqual([(t["name"], t["value"], t["handledAt"], t["pages"]) for t in info["touches"]],
                         [("EDIT", 3, [], [])])
        self.assertEqual([(c["format"], c["kind"], c["values"]) for c in info["commands"]],
                         [("page %d", "page", [0])])
        self.server.FIRMWARE_SRC = os.path.join(self.folder.name, "missing")
        info = self.server.firmware_json()
        self.assertEqual((info["available"], info["pages"], info["touches"], info["commands"]),
                         (False, [], [], []))


if __name__ == "__main__":
    unittest.main()
