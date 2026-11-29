"""
The firmware reader: what the controller's sources say about the display, and
where a project no longer matches it.

  cd tools/nextion-hmi && python3 -m unittest discover tests -v

The sources here are fixture text. One test reads the real `src/` of this
repository (skipped if it isn't there) and only checks that the answer makes
sense; nothing is ever written there.
"""
import contextlib
import io
import json
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from nextion_hmi import Project, firmware, ids  # noqa: E402
from nextion_hmi.__main__ import main as hmi  # noqa: E402

REAL = firmware.default_root()
SAMPLE = os.path.expanduser("~/.local/share/nextion-hmi-dev/samples/total.HMI")

# The shapes the controller's sources have today.
HEADER = r'''#pragma once
#define NT 255
#define NEXTION Serial2
#define NEXTION_PRINT(...)                                                     \
  do {                                                                         \
    NEXTION.printf(__VA_ARGS__);                                               \
    NEXTION.write(NT);                                                         \
    DEBUG_PRINTF(__VA_ARGS__);                                                 \
  } while (0)

// enum OLD_PAGE { GONE_PAGE = 9 };
enum NEXTION_PAGE {
  MAIN_PAGE = 0,
  PERF1_PAGE = 1,
  TAP_PAGE = 3
};

enum NEXTION_RETURN { TOUCH_EVENT = 0x65, NEXTION_READY = 0x88 };

enum NEXTION_BUTTONS {
  EDIT = 3,
  BANK_UP = 6, /* PASTE = 5, */
  PAGE_LEFT = 8,
  L0 = 11,
  L1 = 12,
  TAP_BTN = 36
};
'''

MAIN = r'''#include "nextion_main.h"
void processNextionBuffer() {
  NEXTION_RETURN nextionReturn = (NEXTION_RETURN)nextionBuffer[0];
  DEBUG_PRINTF("Nextion return: %d", nextionReturn);
  switch (nextionReturn) {
  case TOUCH_EVENT:
    processNextionTouch();
    break;
  }
}

void processNextionTouch() {
  uint8_t pageNumber = nextionBuffer[1];
  NEXTION_BUTTONS button = (NEXTION_BUTTONS)nextionBuffer[2];
  switch (button) {
  case BANK_UP:
    if (!toggle && pageNumber == MAIN_PAGE) {
      selectBank(currentBank.index + 1);
    }
    break;
  case PAGE_LEFT:
    setNextionPageRolled(nextionPage - 1);
    break;
  case L0:
  case L1:
    if (toggle) {
      return;
    }
    toggleRackState(button - L0);
    break;
  }
}

void updateNextionLoop(uint8_t index, bool toggled) {
  NEXTION_PRINT("r%d.picc=%d", index, toggled ? 3 : 2);
}

void updateUI() {
  for (int i = 0; i < 8; i++) {
    NEXTION_PRINT("loop%d.txt=\"%s\"", i, currentBank.presets[i].presetName);
  }
  NEXTION_PRINT("pInf0.txt=\"Bank %d\"", currentBank.index);
  // NEXTION_PRINT("gone.txt=\"x\"");
  NEXTION_PRINT("page %d", page);
  NEXTION_PRINT("tap_timer.tim=%d", tapValue);
}
'''

# Sources that look different.
OTHER = r'''
#define FIRST_ID  (0x10)
#define LIT 4
#define nexSerial Serial1
typedef enum { PAGE_HOME, PAGE_SETUP, PAGE_ABOUT = PAGE_SETUP + 5 } DisplayPage_t;
enum class HmiComponent : uint8_t {
  Ok = FIRST_ID, Cancel, Star = '*', Wide = 1 << 4 | 1,
  Odd = sizeof(int), AfterOdd,          // can't be worked out: left out
  Last = 0x7f,
};
enum Colours { RED, GREEN };

static const char *text = "case Ok: { not code } // not a comment";

void touched(uint8_t page, uint8_t id) {
  switch (page) {
    case PAGE_HOME: {
      switch (id) {
        case (uint8_t)HmiComponent::Ok:      // not a plain label: left out
          break;
        case HmiComponent::Cancel:
          close();
          break;
      }
      break;
    }
    case PAGE_SETUP:
      if (id == HmiComponent::Star) { star(); }
      break;
  }
  if (id == HmiComponent::Wide && page == PAGE_ABOUT) about();
  if (id == HmiComponent::Last || page != PAGE_HOME) last();
}

void show() {
  nexSerial.print(F("page 1"));
  Serial1.print("vis b0,0");
  Serial1.printf("bg.pic=%d", LIT);
  Serial.print("page 9");                      // the debug port, not the display
  sendCommand("t0.txt=\"a\" " "\"b\"\xff\xff\xff");
  sendCommand(buffer);
  nextion.write("\xFF\xFF\xFF");
  nextionSend("b%d.pic=%d", n, on ? (dim ? 5 : LIT) : 7);
  NEXTION_LOG("x.val=1");
  nextion_send("dim=50");
  nextion_send("page %s", name);
  nextion_send("q%d.picc=%d", i, base + 1);
  nextion_send("main.t1.pco=%d", 63488);
  nextion_send("n0.val=%d
}}}}
'''


class Reading(unittest.TestCase):
    def setUp(self):
        self.info = firmware.parse_sources({"nextion_main.h": HEADER, "nextion_main.cpp": MAIN})

    def test_pages_and_touches(self):
        self.assertTrue(self.info["available"])
        self.assertEqual([(p["name"], p["value"], p["enum"], p["at"]) for p in self.info["pages"]], [
            ("MAIN_PAGE", 0, "NEXTION_PAGE", {"file": "nextion_main.h", "line": 13}),
            ("PERF1_PAGE", 1, "NEXTION_PAGE", {"file": "nextion_main.h", "line": 14}),
            ("TAP_PAGE", 3, "NEXTION_PAGE", {"file": "nextion_main.h", "line": 15})])
        touches = {t["name"]: t for t in self.info["touches"]}
        self.assertEqual([(t["name"], t["value"]) for t in self.info["touches"]],
                         [("EDIT", 3), ("BANK_UP", 6), ("PAGE_LEFT", 8), ("L0", 11), ("L1", 12),
                          ("TAP_BTN", 36)])
        self.assertTrue(all(t["enum"] == "NEXTION_BUTTONS" for t in self.info["touches"]))
        self.assertEqual(touches["BANK_UP"]["at"], {"file": "nextion_main.h", "line": 22})
        cpp = "nextion_main.cpp"
        self.assertEqual((touches["EDIT"]["handledAt"], touches["EDIT"]["pages"]), ([], []))
        self.assertEqual((touches["BANK_UP"]["handledAt"], touches["BANK_UP"]["pages"]),
                         ([{"file": cpp, "line": 16}], ["MAIN_PAGE"]))
        self.assertEqual((touches["PAGE_LEFT"]["handledAt"], touches["PAGE_LEFT"]["pages"]),
                         ([{"file": cpp, "line": 21}], []))
        # L0 falls through to L1; "button - L0" is not a comparison.
        self.assertEqual(touches["L0"]["handledAt"], [{"file": cpp, "line": 24}])
        self.assertEqual(touches["L1"]["handledAt"], [{"file": cpp, "line": 25}])

    def test_commands(self):
        commands = [(c["at"]["line"], c["format"], c["kind"], c.get("target"), c.get("attribute"),
                     c["args"], c["values"]) for c in self.info["commands"]]
        self.assertEqual(commands, [
            (35, "r%d.picc=%d", "set", "r%d", "picc", "index, toggled ? 3 : 2", [3, 2]),
            (40, 'loop%d.txt="%s"', "set", "loop%d", "txt", "i, currentBank.presets[i].presetName", []),
            (42, 'pInf0.txt="Bank %d"', "set", "pInf0", "txt", "currentBank.index", []),
            (44, "page %d", "page", None, None, "page", []),
            (45, "tap_timer.tim=%d", "set", "tap_timer", "tim", "tapValue", [])])
        self.assertTrue(all(c["at"]["file"] == "nextion_main.cpp" for c in self.info["commands"]))
        self.assertEqual(json.loads(json.dumps(self.info)), self.info)

    def test_nothing_to_read(self):
        empty = firmware.parse_sources({})
        self.assertEqual(empty, {"available": False, "pages": [], "touches": [], "commands": []})
        with tempfile.TemporaryDirectory() as folder:
            info = firmware.read_firmware(os.path.join(folder, "missing"))
            self.assertEqual((info["available"], info["pages"], info["commands"]), (False, [], []))
            with open(os.path.join(folder, "notes.txt"), "w") as f:
                f.write("enum NEXTION_PAGE { A };")
            self.assertFalse(firmware.read_firmware(folder)["available"])
            os.mkdir(os.path.join(folder, "ui"))
            with open(os.path.join(folder, "ui", "display.h"), "w") as f:
                f.write(HEADER)
            info = firmware.read_firmware(folder)
            self.assertEqual((info["available"], info["root"], info["pages"][0]["at"]),
                             (True, folder, {"file": "ui/display.h", "line": 13}))
            # Read again after a change.
            with open(os.path.join(folder, "ui", "display.h"), "w") as f:
                f.write(HEADER.replace("MAIN_PAGE = 0", "HOME_PAGE = 0, EXTRA_PAGE = 7"))
            self.assertEqual([p["name"] for p in firmware.read_firmware(folder)["pages"]][:2],
                             ["HOME_PAGE", "EXTRA_PAGE"])


class OtherShapes(unittest.TestCase):
    def setUp(self):
        self.info = firmware.parse_sources([("ui.ino", OTHER)])

    def test_enums_in_other_clothes(self):
        self.assertEqual([(p["name"], p["value"], p["enum"]) for p in self.info["pages"]],
                         [("PAGE_HOME", 0, "DisplayPage_t"), ("PAGE_SETUP", 1, "DisplayPage_t"),
                          ("PAGE_ABOUT", 6, "DisplayPage_t")])
        self.assertEqual([(t["name"], t["value"]) for t in self.info["touches"]],
                         [("Ok", 16), ("Cancel", 17), ("Star", 42), ("Wide", 17), ("Last", 127)])
        touches = {t["name"]: t for t in self.info["touches"]}
        self.assertEqual(touches["Ok"]["handledAt"], [])
        self.assertEqual((len(touches["Cancel"]["handledAt"]), touches["Cancel"]["pages"]),
                         (1, ["PAGE_HOME"]))
        self.assertEqual((len(touches["Star"]["handledAt"]), touches["Star"]["pages"]),
                         (1, ["PAGE_SETUP"]))
        self.assertEqual((len(touches["Wide"]["handledAt"]), touches["Wide"]["pages"]),
                         (1, ["PAGE_ABOUT"]))
        self.assertEqual((len(touches["Last"]["handledAt"]), touches["Last"]["pages"]), (1, []))

    def test_commands_in_other_clothes(self):
        commands = [(c["format"], c["kind"], c.get("target"), c.get("attribute"), c["values"])
                    for c in self.info["commands"]]
        self.assertEqual(commands, [
            ("page 1", "page", None, None, [1]),
            ("vis b0,0", "other", None, None, []),
            ("bg.pic=%d", "set", "bg", "pic", [4]),
            ('t0.txt="a" "b"\xff\xff\xff', "set", "t0", "txt", []),
            ("b%d.pic=%d", "set", "b%d", "pic", [5, 4, 7]),
            ("dim=50", "other", None, None, []),
            ("page %s", "page", None, None, []),
            ("q%d.picc=%d", "set", "q%d", "picc", []),
            ("main.t1.pco=%d", "set", "main.t1", "pco", [63488])])

    def test_odd_input_is_no_error(self):
        for text in ("", "enum", "enum {", "enum NEXTION_PAGE { = , , A = , B = B, C = 1/0, D = 1 << 999 };",
                     "switch (x) { case", "}}}} case A: {{{{", 'NEXTION_PRINT("', "NEXTION_PRINT(\"a.b=%d\", (",
                     "#define", "#define X(", "/* never closed", "'", '"', "\\", "?:" * 50,
                     "enum NEXTION_BUTTONS { A = 1 }; int f() { return x == A ? 1 : 2; } " + "(" * 400):
            info = firmware.parse_sources({"x.c": text})
            self.assertEqual(json.loads(json.dumps(info)), info, text)
        info = firmware.parse_sources({"x.c": "enum NEXTION_PAGE { = , , A = , B = B, C = 1/0, D = 2, E };"})
        self.assertEqual([(p["name"], p["value"]) for p in info["pages"]], [("D", 2), ("E", 3)])

    def test_per_page_enums_as_hmi_ids_writes_them(self):
        pages = [{"id": 0, "name": "main", "entry": "0.pa", "components": [
            {"id": 0, "name": "main", "type": 121, "type_name": "page", "visual": True, "placeholder": False},
            {"id": 1, "name": "edit", "type": 113, "type_name": "crop", "visual": True, "placeholder": False}]},
            {"id": 1, "name": "setup", "entry": "1.pa", "components": [
                {"id": 0, "name": "setup", "type": 121, "type_name": "page", "visual": True, "placeholder": False},
                {"id": 1, "name": "ok", "type": 98, "type_name": "button", "visual": True, "placeholder": False},
                {"id": 2, "name": "back", "type": 98, "type_name": "button", "visual": True, "placeholder": False}]}]
        info = firmware.parse_sources({"ids.h": ids.c_enums(pages)})
        self.assertEqual([(p["name"], p["value"]) for p in info["pages"]],
                         [("MAIN_PAGE", 0), ("SETUP_PAGE", 1)])
        self.assertEqual([(t["name"], t["value"], t["pages"]) for t in info["touches"]],
                         [("MAIN_EDIT", 1, ["MAIN_PAGE"]), ("SETUP_OK", 1, ["SETUP_PAGE"]),
                          ("SETUP_BACK", 2, ["SETUP_PAGE"])])
        self.assertEqual(firmware.compare(info, pages, []), [])      # back = 2 is not asked of main


def component(index, name, type_name="crop", visual=True, placeholder=False):
    return {"id": index, "name": name, "type": 0, "type_name": type_name, "visual": visual,
            "placeholder": placeholder}


def page(index, name, *components):
    return {"id": index, "name": name, "entry": "%d.pa" % index,
            "components": [component(0, name, "page")] + list(components)}


def picture(index, free=False):
    return {"id": index, "name": "_free.png" if free else None, "entry": "%d.i" % index,
            "width": 1, "height": 1, "free": free, "hash": str(index)}


class Comparing(unittest.TestCase):
    def setUp(self):
        self.info = firmware.parse_sources({"nextion_main.h": HEADER, "nextion_main.cpp": MAIN})

    def filled(self, name, count=37, **special):
        """A page with components c1..c<count-1>; `special` replaces some by id."""
        items = [special.get("c%d" % i, component(i, "c%d" % i)) for i in range(1, count)]
        return [c if isinstance(c, dict) else component(i + 1, *c) for i, c in enumerate(items)]

    def messages(self, pages, pictures=None):
        return ["%s:%d %s" % (p["at"]["file"], p["at"]["line"], p["message"])
                for p in firmware.compare(self.info, pages, pictures)]

    def test_everything_in_place(self):
        names = {"c11": ("r0",), "c12": ("r1",), "c20": ("loop0", "text"), "c21": ("pInf0", "text"),
                 "c30": ("tap_timer", "timer", False)}
        pages = [page(0, "main", *self.filled("main", **names)),
                 page(1, "perf", *self.filled("perf")),
                 page(2, "unknown_to_fw", component(1, "only")),
                 page(3, "tap", *self.filled("tap"))]
        self.assertEqual(self.messages(pages, [picture(i) for i in range(4)]), [])

    def test_mismatches(self):
        names = {"c11": ("r0",), "c20": ("loop0", "text"), "c30": ("tap_timer", "timer", False),
                 "c6": ("_free6", "variable", False, True),      # BANK_UP, only asked of main
                 "c8": ("blink", "variable", False)}             # PAGE_LEFT is a variable here
        pages = [page(0, "main", *self.filled("main", **names)),
                 page(1, "perf", *self.filled("perf", 12, c6=("_free6", "variable", False, True)))]
        found = self.messages(pages, [picture(0), picture(1), picture(2, free=True)])
        self.assertEqual(found, [
            "nextion_main.h:15 TAP_PAGE = 3: the project has no page 3 (it has 0 to 1)",
            "nextion_main.h:22 BANK_UP = 6: id 6 is free on page main (its component was deleted)",
            "nextion_main.h:23 PAGE_LEFT = 8: on page main id 8 is blink, a variable, "
            "which never reports a touch",
            "nextion_main.h:25 L1 = 12: page perf has no component with id 12",
            "nextion_main.h:26 TAP_BTN = 36: page perf has no component with id 36",
            "nextion_main.cpp:35 r%d.picc=%d: there is no picture 3 (the project has 0 to 2)",
            "nextion_main.cpp:35 r%d.picc=%d: picture 2 is a free id (the picture was deleted)",
            'nextion_main.cpp:42 pInf0.txt="Bank %d": no page has a component called pInf0'])
        # Without a picture map pictures are not looked at.
        self.assertEqual(len(self.messages(pages)), len(found) - 2)

    def test_command_line(self):
        if not os.path.exists(SAMPLE):
            self.skipTest("no development sample")
        with tempfile.TemporaryDirectory() as folder:
            for name, text in (("nextion_main.h", HEADER.replace("TAP_BTN = 36", "TAP_BTN = 36, NOPE = 200")),
                               ("nextion_main.cpp", MAIN.replace("? 3 : 2", "? 3 : 12"))):
                with open(os.path.join(folder, name), "w") as f:
                    f.write(text)
            out = io.StringIO()
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
                status = hmi(["ids", SAMPLE, "--firmware", folder])
            self.assertEqual(status, 1)
            self.assertIn("nextion_main.h:26: NOPE = 200: page main has no component with id 200", out.getvalue())
            self.assertIn("nextion_main.cpp:35: r%d.picc=%d: there is no picture 12", out.getvalue())
            self.assertIn("MAIN_PAGE = 0 (main)", out.getvalue())
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(hmi(["firmware", folder]), 0)
            self.assertIn("  6  BANK_UP          nextion_main.cpp:16  only on MAIN_PAGE", out.getvalue())
            self.assertIn("set r%d . picc = 3 or 12", out.getvalue())
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(hmi(["firmware", folder, "--format", "json"]), 0)
            self.assertEqual(json.loads(out.getvalue())["touches"][-1]["name"], "NOPE")
            with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(hmi(["firmware", os.path.join(folder, "none")]), 1)
                self.assertEqual(hmi(["ids", SAMPLE, "--firmware", os.path.join(folder, "none")]), 2)


@unittest.skipUnless((REAL / "nextion_main.h").is_file(), "the controller's sources are not here")
class RealSources(unittest.TestCase):
    def test_the_real_sources_parse_to_something_sensible(self):
        info = firmware.read_firmware(REAL)
        self.assertTrue(info["available"])
        self.assertEqual(info["root"], str(REAL))
        pages = {p["name"]: p["value"] for p in info["pages"]}
        self.assertGreaterEqual(len(pages), 2)
        self.assertEqual(min(pages.values()), 0)
        self.assertTrue(all(p["at"]["line"] > 0 and (REAL / p["at"]["file"]).is_file()
                            for p in info["pages"] + info["touches"]))
        touches = {t["name"]: t for t in info["touches"]}
        self.assertGreaterEqual(len(touches), 5)
        self.assertTrue(all(0 < t["value"] < 256 for t in info["touches"]))
        handled = [t for t in info["touches"] if t["handledAt"]]
        self.assertTrue(handled, "no touch is handled anywhere")
        for touch in info["touches"]:
            self.assertTrue(set(touch["pages"]) <= set(pages))
        kinds = {c["kind"] for c in info["commands"]}
        self.assertIn("set", kinds)
        self.assertIn("page", kinds)
        for command in info["commands"]:
            self.assertTrue(command["format"].strip())
            self.assertEqual(command["kind"] == "set", "target" in command and "attribute" in command)
            # The source line really holds the format's first word.
            with open(REAL / command["at"]["file"], encoding="utf-8", errors="replace") as f:
                line = f.read().split("\n")[command["at"]["line"] - 1]
            self.assertIn(command["format"].split("%")[0].split('"')[0], line)
        sample = os.path.expanduser("~/Documents/TotalTotalController.HMI")
        if os.path.exists(sample):
            project = Project.load(sample)
            problems = firmware.compare(info, project.id_map(), ids.picture_map(project))
            self.assertIsInstance(problems, list)


if __name__ == "__main__":
    unittest.main()
