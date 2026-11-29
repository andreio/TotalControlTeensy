"""
The web pane's block markers (`//@block`, `//@theme`, `//@+`, `//@gen`):
listed by `hmi blocks`, and plain comments to everything else.

  cd tools/nextion-hmi && python3 -m unittest discover tests -v

Needs no project file, except the command line test, which reads the
development sample and writes only to a temporary folder.
"""
import contextlib
import io
import json
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from nextion_hmi import Project, blocks  # noqa: E402
from nextion_hmi.__main__ import main as hmi  # noqa: E402
from nextion_hmi.catalog import new_component, new_page  # noqa: E402
from nextion_hmi.code import Names, check_all, statement_of, tokenize_line  # noqa: E402

SAMPLE = os.path.expanduser("~/.local/share/nextion-hmi-dev/samples/total.HMI")

# What a page's first event looks like with blocks in it. The JSON holds
# everything that would upset a careless reader: quotes, escaped quotes, //,
# braces that don't balance, an assignment that looks like code.
PAGE_CODE = [
    '//@block r0 toggle {"art":"wrap","parts":{"touch":"r0"},"on":"r0.picc=3","label":"a \\"q\\" }"}',
    '//@block tiles grid {"of":"tile","names":"loop%d","count":8,',
    '//@+ "cols":4,"note":"// not a comment, {{ not a brace",',
    '//@+ "gap":6}',
    "//@block bare button",
    "//@block broken toggle {not json",
    "//@block {\"kind\":\"missing name\"}",
    "//@shared blink",
    "blink.val=1-blink.val",
    "//@end",
    "  //@gen tiles",
    "  if(blink.val==1)",
    "  {",
    "    ref r0",
    "  }",
    "  //@/gen",
    "//@+ a continuation of nothing is ignored",
    "// an ordinary comment",
]
PROGRAM = "\r\n".join([
    'int sys9=0  //@theme {"not":"a marker: code comes first"}',
    '//@theme {"accent":"#3b82f6","radius":8,',
    '//@+ "font":"Inter"}',
    "//@layout perf {\"pages\":[\"performance\",\"performance2\"]}",
    "//@gen startup",
    "baud=921600",
    "//@/gen",
    "page 0",
])


class Markers(unittest.TestCase):
    def test_continuation_lines_are_joined(self):
        found = blocks.markers(PAGE_CODE)
        self.assertEqual([(line, word) for line, word, _ in found],
                         [(1, "block"), (2, "block"), (5, "block"), (6, "block"), (7, "block"),
                          (8, "shared"), (10, "end"), (11, "gen"), (16, "/gen")])
        self.assertEqual(found[1][2], 'tiles grid {"of":"tile","names":"loop%d","count":8,'
                                      '"cols":4,"note":"// not a comment, {{ not a brace","gap":6}')
        self.assertEqual(blocks.markers(["//@+ alone", "x=1", "//@a b", "//@+c", "//@+  d", "//@+"]),
                         [(3, "a", "bc d")])

    def page(self):
        page = new_page("blank", "main")
        for name in ("r0", "blink"):
            page.add_component(new_component(52, name))
        first = next(iter(page.components[0].events))
        page.components[0].events[first] = list(PAGE_CODE)
        return page, first

    def test_page_blocks(self):
        page, first = self.page()
        found = blocks.page_blocks(page)
        self.assertEqual([(b["name"], b["kind"], b["line"], b["component"], b["event"]) for b in found], [
            ("r0", "toggle", 1, "main", first), ("tiles", "grid", 2, "main", first),
            ("bare", "button", 5, "main", first), ("broken", "toggle", 6, "main", first),
            ("", "", 7, "main", first)])
        self.assertEqual(found[0]["data"], {"art": "wrap", "parts": {"touch": "r0"}, "on": "r0.picc=3",
                                            "label": 'a "q" }'})
        self.assertEqual(found[1]["data"]["note"], "// not a comment, {{ not a brace")
        self.assertEqual((found[2]["data"], found[2]["error"]), (None, None))
        self.assertIsNone(found[3]["data"])
        self.assertTrue(found[3]["error"].startswith("not valid JSON"))
        self.assertEqual((found[4]["error"], found[4]["data"]),
                         ("expected //@block NAME KIND {json}", {"kind": "missing name"}))

    def test_project_markers(self):
        found = blocks.project_markers(PROGRAM)
        self.assertEqual([(m["marker"], m["words"], m["line"], m["error"]) for m in found],
                         [("theme", [], 2, None), ("layout", ["perf"], 4, None)])
        self.assertEqual(found[0]["data"], {"accent": "#3b82f6", "radius": 8, "font": "Inter"})
        self.assertEqual(found[1]["data"], {"pages": ["performance", "performance2"]})
        self.assertEqual(blocks.project_markers(None), [])

    def test_markers_are_comments_to_the_checks(self):
        page, first = self.page()
        names = Names([("main", [("main", 0), ("r0", 0), ("blink", 0)])], PROGRAM)
        self.assertEqual(check_all(PAGE_CODE, set(), names, 0), [])
        self.assertEqual(check_all(PROGRAM.split("\r\n"), set(), names, None), [])
        for line in PAGE_CODE[:7] + PAGE_CODE[10:11] + PAGE_CODE[15:17]:
            self.assertEqual(statement_of(line), "", line)
            self.assertEqual([t.type for t in tokenize_line(line) if t.type != "space"], ["comment"], line)

    def test_command_line(self):
        if not os.path.exists(SAMPLE):
            self.skipTest("no development sample")
        project = Project.load(SAMPLE)
        page = project.page(0)
        first = next(iter(page.components[0].events))
        marked = [line for line in PAGE_CODE[:7] + PAGE_CODE[10:11] + PAGE_CODE[15:16]]
        page.components[0].events[first] = marked + page.components[0].events[first]
        program = project.startup_script.replace("\r\n", "\n").split("\n")
        project.startup_script = "\n".join(PROGRAM.split("\r\n")[1:4] + program)
        before = project.references("picture", 3)
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "blocks.HMI")
            project.save(path)
            again = Project.load(path)
            self.assertEqual(again.check(), Project.load(SAMPLE).check())
            # r0.picc=3 inside a marker is not code that names picture 3.
            self.assertEqual(again.references("picture", 3), before)
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(hmi(["blocks", path]), 0)
            text = out.getvalue()
            self.assertIn("page 0: %s  (5 blocks)\n" % page.name, text)
            self.assertIn('\n  tiles   grid    {"of":"tile","names":"loop%d","count":8,"cols":4,', text)
            self.assertIn("\n  bare    button\n", text)
            self.assertIn("\n  broken  toggle  !! not valid JSON", text)
            self.assertIn("\n                  !! expected //@block NAME KIND {json}\n", text)
            self.assertIn('\nProgram.s\n  theme  {"accent":"#3b82f6","radius":8,"font":"Inter"}\n'
                          '  layout perf  {"pages":["performance","performance2"]}\n', text)
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(hmi(["blocks", path, "--format", "json"]), 0)
            listing = json.loads(out.getvalue())
            self.assertEqual(listing, blocks.project_blocks(again))
            self.assertEqual([len(p["blocks"]) for p in listing["pages"]][:2], [5, 0])
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(hmi(["blocks", SAMPLE]), 0)
            self.assertEqual(out.getvalue(), "no block markers\n")


if __name__ == "__main__":
    unittest.main()
