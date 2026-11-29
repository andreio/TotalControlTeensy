"""
Ids: keeping them in place when components come and go, listing them, and
comparing two versions of a project.

  cd tools/nextion-hmi && python3 -m unittest discover tests -v

The page tests build their pages from the catalog and need no file. The
project tests read a sample (HMI_SAMPLES as in test_roundtrip.py, with the
development sample as a second default) and write only to a temporary folder.
They don't run the editor; that the owner's project with a component removed
(id kept free), one added, a free id taken again, and after compacting still
compiles was checked with nextion-compile.
"""
import contextlib
import io
import json
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from nextion_hmi import Page, Project, ids  # noqa: E402
from nextion_hmi.__main__ import main as hmi  # noqa: E402
from nextion_hmi.catalog import new_component, new_page  # noqa: E402
from nextion_hmi.page import is_placeholder, placeholder_name  # noqa: E402

DEFAULTS = ("~/Documents/TotalTotalController.HMI",
            "~/.local/share/nextion-hmi-dev/samples/total.HMI")
SAMPLES = [p for p in os.environ.get(
    "HMI_SAMPLES", ":".join(os.path.expanduser(d) for d in DEFAULTS)).split(":")
    if os.path.exists(p)]

TEXT, BUTTON, TIMER, VARIABLE = 116, 98, 51, 52


def page_with(*names):
    """A blank page holding a text component per name."""
    page = new_page("blank", "p")
    for name in names:
        page.add_component(new_component(TEXT, name))
    return page


def layout(page):
    return [(c.id, c.name) for c in page.components]


class RemoveAddCompact(unittest.TestCase):
    def test_remove_keeps_every_other_id(self):
        page = page_with("a", "b", "c", "d")
        b = page.component("b")
        self.assertEqual(page.remove_component("b"), [])
        self.assertEqual(layout(page), [(0, "p"), (1, "a"), (2, "_free2"), (3, "c"), (4, "d")])
        placeholder = page.components[2]
        self.assertTrue(is_placeholder(placeholder))
        self.assertEqual((placeholder.type, placeholder.get("txt")), (VARIABLE, ""))
        self.assertNotIn(b, page.components)
        self.assertEqual(page.free_ids(), [2])
        # The component object works as well as its name.
        self.assertEqual(page.remove_component(page.component("a")), [])
        self.assertEqual(layout(page), [(0, "p"), (1, "_free1"), (2, "_free2"), (3, "c"), (4, "d")])
        # What is written is a page the library reads back the same.
        self.assertEqual(layout(Page.from_bytes(page.to_bytes())), layout(page))

    def test_remove_at_the_end_leaves_nothing_behind(self):
        page = page_with("a", "b", "c")
        page.remove_component("b")
        self.assertEqual(page.remove_component("c"), [])
        # c was last, and the placeholder before it then held nothing in place.
        self.assertEqual(layout(page), [(0, "p"), (1, "a")])

    def test_remove_without_keeping_ids_reports_what_moved(self):
        page = page_with("a", "b", "c", "d")
        self.assertEqual(page.remove_component("b", keep_id=False), [("c", 3, 2), ("d", 4, 3)])
        self.assertEqual(layout(page), [(0, "p"), (1, "a"), (2, "c"), (3, "d")])
        self.assertEqual(page.remove_component("d", keep_id=False), [])

    def test_the_page_component_and_strangers_cant_be_removed(self):
        page = page_with("a")
        with self.assertRaises(ValueError):
            page.remove_component(page.components[0])
        with self.assertRaises(KeyError):
            page.remove_component("nosuch")
        with self.assertRaises(KeyError):
            page.remove_component(new_component(TEXT, "a"))

    def test_add_appends_or_takes_a_free_id(self):
        page = page_with("a", "b", "c", "d")
        page.remove_component("b")
        page.remove_component("c")
        self.assertEqual(page.add_component(new_component(BUTTON, "e")), 5)
        self.assertEqual(page.add_component(new_component(BUTTON, "f"), reuse_free=3), 3)
        self.assertEqual(page.add_component(new_component(BUTTON, "g"), reuse_free="_free2"), 2)
        self.assertEqual(layout(page),
                         [(0, "p"), (1, "a"), (2, "g"), (3, "f"), (4, "d"), (5, "e")])
        self.assertEqual(page.free_ids(), [])

    def test_add_refuses_what_would_break_the_page(self):
        page = page_with("a", "b", "c")
        page.remove_component("b")
        for bad in (1, 3, 7, "_free9", "a", True):
            with self.assertRaises(ValueError, msg=repr(bad)):
                page.add_component(new_component(TEXT, "x"), reuse_free=bad)
        with self.assertRaises(ValueError):
            page.add_component(new_component(TEXT, "a"))        # name taken
        with self.assertRaises(ValueError):
            page.add_component(page.component("a"))             # already here
        self.assertEqual(layout(page), [(0, "p"), (1, "a"), (2, "_free2"), (3, "c")])
        full = page_with()
        full.components += [new_component(VARIABLE, "v%d" % n) for n in range(255)]
        full.renumber()
        with self.assertRaises(ValueError):
            full.add_component(new_component(TEXT, "x"))

    def test_compact_drops_placeholders_and_reports_what_moved(self):
        page = page_with("a", "b", "c", "d", "e")
        page.remove_component("a")
        page.remove_component("d")
        self.assertEqual(page.compact(), [("b", 2, 1), ("c", 3, 2), ("e", 5, 3)])
        self.assertEqual(layout(page), [(0, "p"), (1, "b"), (2, "c"), (3, "e")])
        self.assertEqual(page.compact(), [])

    def test_renumber_renames_placeholders_after_their_position(self):
        page = page_with("a", "b", "c", "d")
        page.remove_component("a")
        page.remove_component("b")
        # Swap the placeholders and put a component before them.
        page.components[1], page.components[2] = page.components[2], page.components[1]
        page.components.insert(1, new_component(TEXT, "first"))
        page.renumber()
        self.assertEqual(layout(page), [(0, "p"), (1, "first"), (2, "_free2"), (3, "_free3"),
                                        (4, "c"), (5, "d")])
        # A variable that merely looks similar is left alone.
        page.add_component(new_component(VARIABLE, "_freeX"))
        page.add_component(new_component(TEXT, "_free1"))
        page.renumber()
        self.assertEqual([c.name for c in page.components[-2:]], ["_freeX", "_free1"])
        self.assertEqual(page.free_ids(), [2, 3])

    def test_placeholder_names(self):
        self.assertEqual(placeholder_name(5), "_free5")
        self.assertTrue(is_placeholder(new_component(VARIABLE, "_free12")))
        for name, kind in (("_free", VARIABLE), ("_free1a", VARIABLE), ("free1", VARIABLE),
                           ("_free1", TEXT), ("_free1", TIMER)):
            self.assertFalse(is_placeholder(new_component(kind, name)), (name, kind))


class CNames(unittest.TestCase):
    def test_names_become_c_identifiers(self):
        for name, expected in (("edit", "EDIT"), ("bankUp", "BANK_UP"), ("pageLeft", "PAGE_LEFT"),
                               ("tap_timer_off", "TAP_TIMER_OFF"), ("loop0", "LOOP0"),
                               ("pInf0", "P_INF0"), ("aphV", "APH_V"), ("keybdAP", "KEYBD_AP"),
                               ("HTTPServer", "HTTP_SERVER"), ("r0X", "R0_X"), ("a b-c", "A_B_C"),
                               ("caf\xe9", "CAF_"), ("9lives", "_9LIVES"), ("", "_")):
            self.assertEqual(ids.c_name(name), expected)

    def test_enums(self):
        def component(id, name, visual=True, placeholder=False):
            return {"id": id, "name": name, "type": 0, "type_name": "t", "visual": visual,
                    "placeholder": placeholder}
        pages = [
            {"id": 0, "name": "main", "entry": "0.pa", "components": [
                component(0, "main"), component(1, "tick", visual=False), component(2, "edit"),
                component(3, "_free3", visual=False, placeholder=True), component(4, "bankUp"),
                component(5, "bank_up")]},
            {"id": 1, "name": "setupPage", "entry": "2.pa", "components": [
                component(0, "setupPage"), component(1, "edit")]},
            {"id": 2, "name": "empty", "entry": "1.pa", "components": [component(0, "empty")]},
        ]
        text = ids.c_enums(pages, source="x.HMI")
        self.assertIn("enum NEXTION_PAGE {\n  MAIN_PAGE = 0,\n  SETUP_PAGE = 1,\n  EMPTY_PAGE = 2\n};",
                      text)
        # Prefixed, because two pages have an "edit"; names that collide get their id.
        self.assertIn("enum NEXTION_MAIN_IDS {\n  MAIN_EDIT = 2,\n  MAIN_BANK_UP = 4,\n"
                      "  MAIN_BANK_UP_5 = 5\n};", text)
        self.assertIn("enum NEXTION_SETUP_PAGE_IDS {\n  SETUP_PAGE_EDIT = 1\n};", text)
        self.assertIn("// Page empty (id 2) has no components to list.", text)
        self.assertNotIn("FREE", text)
        self.assertNotIn("TICK", text)
        one = ids.c_enums(pages[:1], page_ids=False, include_nonvisual=True)
        self.assertNotIn("NEXTION_PAGE", one)
        self.assertIn("{\n  TICK = 1,\n  EDIT = 2,\n  BANK_UP = 4,\n  BANK_UP_5 = 5\n};", one)
        self.assertIn("MAIN_EDIT = 2", ids.c_enums(pages[:1], prefix=True))


class Diff(unittest.TestCase):
    def maps(self):
        def component(id, name, placeholder=False):
            return {"id": id, "name": name, "placeholder": placeholder}

        def page(id, name, *names):
            return {"id": id, "name": name, "components": [
                component(i, n, n.startswith("_free")) for i, n in enumerate((name,) + names)]}
        old = [page(0, "main", "a", "b", "c", "d"), page(1, "gone", "x"), page(2, "last", "y", "z")]
        new = [page(0, "main", "a", "_free2", "d", "c", "e"), page(1, "last", "z", "y"),
               page(2, "fresh", "q")]
        return old, new

    def test_changes(self):
        old, new = self.maps()
        changes = ids.diff(old, new)
        self.assertEqual([(c["page"], c["component"], c["from"], c["to"]) for c in changes], [
            ("main", "b", 2, None), ("main", "c", 3, 4), ("main", "d", 4, 3), ("main", "e", None, 5),
            ("gone", None, 1, None),
            ("last", None, 2, 1), ("last", "y", 1, 2), ("last", "z", 2, 1),
            ("fresh", None, None, 2)])
        self.assertEqual(len(ids.moved(changes)), 5)
        lines = ids.diff_text(changes, new)
        self.assertEqual(lines[0], "removed  %-30s was id 2 (kept free)" % "main.b")
        self.assertEqual(lines[1], "CHANGED  %-30s id 3 -> 4" % "main.c")
        self.assertEqual(lines[3], "added    %-30s id 5" % "main.e")
        self.assertEqual(lines[4], "removed  %-30s was id 1" % "page gone")
        self.assertEqual(ids.diff(old, old), [])

    def test_placeholders_are_nobody(self):
        old, new = self.maps()
        # A free id that is taken, or one that moves, is not a change of anyone's id.
        taken = [dict(new[0], components=[dict(c, name="f", placeholder=False) if c["placeholder"]
                                          else c for c in new[0]["components"]])]
        self.assertEqual([(c["component"], c["from"], c["to"]) for c in ids.diff(new[:1], taken)],
                         [("f", None, 2)])


@unittest.skipUnless(SAMPLES, "no sample .HMI file found")
class ProjectIds(unittest.TestCase):
    def setUp(self):
        self.project = Project.load(SAMPLES[0])

    def unused(self, page):
        """A component in the middle of the page that no code names."""
        for component in page.components[2:-2]:
            if not self.project.references("page", component.name):
                return component
        self.skipTest("every component is named in code")

    def test_id_map_lists_positions(self):
        pages = self.project.id_map()
        self.assertEqual([p["entry"] for p in pages], self.project.page_order())
        self.assertEqual([p["id"] for p in pages], list(range(len(pages))))
        for listed, page in zip(pages, self.project.pages.values()):
            self.assertEqual(listed["name"], page.name)
            self.assertEqual([c["id"] for c in listed["components"]],
                             list(range(len(page.components))))
            self.assertEqual([c["name"] for c in listed["components"]][1:],
                             [c.name for c in page.components][1:])
            self.assertEqual([c["id"] for c in listed["components"]],
                             [c.id for c in page.components])  # as stored, in files the editor wrote
            self.assertFalse(listed["components"][0]["placeholder"])
            for item, component in zip(listed["components"], page.components):
                self.assertEqual(item["type_name"], component.type_name)
                self.assertEqual(item["visual"], "x" in component.attributes)
        self.assertEqual(json.loads(json.dumps(pages)), pages)

    def test_remove_and_add_keep_the_survivors_ids(self):
        before = self.project.id_map()
        page = self.project.page(0)
        removed = self.unused(page)
        name, removed_id = removed.name, removed.id
        self.assertEqual(page.remove_component(removed), [])
        new_id = page.add_component(new_component(TEXT, "added0"))
        self.assertEqual(new_id, len(page.components) - 1)
        reread = Project(type(self.project.container).from_bytes(self.project.to_bytes()))
        after = reread.id_map()
        changes = ids.diff(before, after)
        self.assertEqual([(c["component"], c["from"], c["to"]) for c in changes],
                         [(name, removed_id, None), ("added0", None, new_id)])
        self.assertEqual(ids.moved(changes), [])
        slot = after[0]["components"][removed_id]
        self.assertEqual((slot["name"], slot["placeholder"], slot["type_name"]),
                         (placeholder_name(removed_id), True, "variable"))
        survivors = {c["name"]: c["id"] for c in before[0]["components"] if c["name"] != name}
        self.assertEqual({c["name"]: c["id"] for c in after[0]["components"]
                          if c["name"] in survivors}, survivors)
        self.assertEqual(after[1:], before[1:])
        # Taking the free id back, then compacting nothing.
        self.assertEqual(reread.page(0).add_component(new_component(BUTTON, "again0"),
                                                      reuse_free=removed_id), removed_id)
        self.assertEqual(reread.page(0).compact(), [])
        self.assertEqual(ids.moved(ids.diff(before, reread.id_map())), [])

    def test_compact_moves_ids_and_diff_says_so(self):
        before = self.project.id_map()
        page = self.project.page(0)
        removed = self.unused(page)
        page.remove_component(removed)
        moved = page.compact()
        self.assertEqual(len(moved), len(page.components) - removed.id)
        changes = ids.diff(before, self.project.id_map())
        self.assertEqual([(c["component"], c["from"], c["to"]) for c in ids.moved(changes)],
                         moved)


@unittest.skipUnless(SAMPLES, "no sample .HMI file found")
class CommandLine(unittest.TestCase):
    def run_hmi(self, *args):
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
            status = hmi(list(args))
        return status, out.getvalue()

    def test_table_json_and_c(self):
        project = Project.load(SAMPLES[0])
        first = project.page(0)
        status, text = self.run_hmi("ids", SAMPLES[0])
        self.assertEqual(status, 0)
        self.assertIn("page 0: %s  (%s, %d components)"
                      % (first.name, project.page_order()[0], len(first.components) - 1), text)
        self.assertEqual(text.count("\npage ") + 1, len(project.pages))
        self.assertIn("\npictures  (%d)\n" % len(project.pictures()), text)
        status, text = self.run_hmi("ids", SAMPLES[0], "--format", "json", "--page", first.name)
        self.assertEqual((status, json.loads(text)), (0, {"pages": project.id_map()[:1]}))
        status, text = self.run_hmi("ids", SAMPLES[0], "--format", "json")
        self.assertEqual((status, json.loads(text)),
                         (0, {"pages": project.id_map(), "pictures": ids.picture_map(project)}))
        status, text = self.run_hmi("ids", SAMPLES[0], "--format", "c", "--page", first.name)
        self.assertEqual(status, 0)
        self.assertNotIn("NEXTION_PAGE", text)
        self.assertNotIn("NEXTION_PICTURE", text)       # pictures belong to no page
        visual = [c for c in first.components[1:] if "x" in c.attributes]
        self.assertEqual(text.count(" = "), len(visual))
        self.assertIn("  %s = %d" % (ids.c_name(visual[0].name), visual[0].id), text)
        status, text = self.run_hmi("ids", SAMPLES[0], "--format", "c", "--all")
        self.assertIn("enum NEXTION_PAGE {\n  %s_PAGE = 0" % ids.c_name(first.name), text)
        self.assertIn("  %s_%s = 1" % (ids.c_name(first.name), ids.c_name(first.components[1].name)),
                      text)
        if project.pictures():
            self.assertIn("enum NEXTION_PICTURE {\n  PIC_0 = 0", text)
        self.assertEqual(self.run_hmi("ids", SAMPLES[0], "--page", "no such page")[0], 2)

    def test_diff_exit_status(self):
        with tempfile.TemporaryDirectory() as folder:
            def variant(name, change):
                project = Project.load(SAMPLES[0])
                change(project.page(0))
                path = os.path.join(folder, name)
                project.save(path)
                return path
            victim = Project.load(SAMPLES[0]).page(0).components[3].name
            kept = variant("kept.HMI", lambda page: (
                page.remove_component(victim), page.add_component(new_component(TEXT, "added0"))))
            moved = variant("moved.HMI", lambda page: page.remove_component(victim, keep_id=False))

            status, text = self.run_hmi("ids", SAMPLES[0], "--diff", SAMPLES[0])
            self.assertEqual((status, text),
                             (0, "no page, component or picture was added, removed or moved\n"))
            status, text = self.run_hmi("ids", SAMPLES[0], "--diff", kept)
            self.assertEqual(status, 0)
            self.assertEqual([line.split()[0] for line in text.splitlines()],
                             ["removed", "added", "no"])
            self.assertIn("(kept free)", text)
            status, text = self.run_hmi("ids", SAMPLES[0], "--diff", moved)
            self.assertEqual(status, 1)
            count = len(Project.load(SAMPLES[0]).page(0).components) - 4
            self.assertEqual(text.count("CHANGED"), count)
            self.assertIn("%d ids changed" % count, text)
            status, text = self.run_hmi("ids", SAMPLES[0], "--diff", moved, "--format", "json")
            self.assertEqual((status, len(json.loads(text))), (1, count + 1))
            # Another page is not affected.
            other = list(Project.load(SAMPLES[0]).pages.values())[-1].name
            self.assertEqual(self.run_hmi("ids", SAMPLES[0], "--diff", moved, "--page", other)[0], 0)


class PictureIds(unittest.TestCase):
    """Maps as `ids.picture_map` gives them, written out by hand."""

    @staticmethod
    def pictures(*items):
        return [{"id": index, "name": name, "entry": "%d.i" % index, "width": 4, "height": 2,
                 "free": name == "_free.png", "hash": content}
                for index, (name, content) in enumerate(items)]

    def changes(self, old, new):
        return [(c["picture"], c["from"], c["to"], c.get("replaced", False))
                for c in ids.diff_pictures(self.pictures(*old), self.pictures(*new))]

    def test_same_pictures_no_changes(self):
        both = [("a.png", "A"), (None, "B")]
        self.assertEqual(self.changes(both, both), [])

    def test_kept_free_added_and_replaced(self):
        old = [("a.png", "A"), (None, "B"), ("c.png", "C")]
        new = [("a.png", "A"), ("_free.png", "F"), ("c2.png", "C2"), ("d.png", "D")]
        self.assertEqual(self.changes(old, new), [
            ("4x2", 1, None, False), ("c2.png", 2, 2, True), ("d.png", None, 3, False)])
        changes = ids.diff_pictures(self.pictures(*old), self.pictures(*new))
        self.assertEqual(ids.moved(changes), [])
        self.assertEqual(ids.diff_text(changes, None, self.pictures(*new)), [
            "removed  picture 4x2                    was id 1 (kept free)",
            "replaced picture c2.png                 id 2 has another picture now",
            "added    picture d.png                  id 3"])

    def test_a_deleted_picture_moves_the_later_ones(self):
        old = [("a.png", "A"), (None, "B"), ("c.png", "C"), ("d.png", "D")]
        new = [("a.png", "A"), ("c.png", "C"), ("d.png", "D")]
        changes = ids.diff_pictures(self.pictures(*old), self.pictures(*new))
        self.assertEqual([(c["picture"], c["from"], c["to"]) for c in changes],
                         [("4x2", 1, None), ("c.png", 2, 1), ("d.png", 3, 2)])
        self.assertEqual(len(ids.moved(changes)), 2)
        self.assertIn("CHANGED  picture c.png                  id 2 -> 1", ids.diff_text(changes))

    def test_a_copy_elsewhere_is_added_not_moved(self):
        old = [("a.png", "A"), ("b.png", "B")]
        new = [("a.png", "A"), ("b.png", "B"), ("a.png", "A")]
        self.assertEqual(self.changes(old, new), [("a.png", None, 2, False)])
        # Two copies swapped with something else: each old one finds one new one.
        self.assertEqual(self.changes([("x", "A"), ("y", "B"), ("z", "A")],
                                      [("y", "B"), ("x", "A"), ("z", "A")]),
                         [("x", 0, 1, False), ("y", 1, 0, False)])

    def test_table_and_c(self):
        pictures = self.pictures(("bg.png", "A"), ("_free.png", "F"),
                                 ("_gen.sheet-lit.0a1b2c.png", "G"), (None, "N"), ("bg.png", "A"))
        self.assertEqual(ids.picture_table(pictures),
                         "pictures  (4, 1 free id)\n"
                         "   id  size  file\n"
                         "    0  4x2   bg.png\n"
                         "    1        (free id)\n"
                         "    2  4x2   _gen.sheet-lit.0a1b2c.png\n"
                         "    3  4x2\n"
                         "    4  4x2   bg.png\n")
        self.assertEqual(ids.c_picture_enum(pictures),
                         "// Pictures (the numbers pic and picc attributes take)\n"
                         "enum NEXTION_PICTURE {\n  PIC_BG = 0,\n  PIC_GEN_SHEET_LIT = 2,\n"
                         "  PIC_3 = 3,\n  PIC_BG_4 = 4\n};\n")
        self.assertEqual(ids.c_picture_enum([]), "// The project has no pictures.\n")


@unittest.skipUnless(SAMPLES, "no sample .HMI file found")
class ProjectPictureIds(unittest.TestCase):
    def test_map_diff_and_command_line(self):
        project = Project.load(SAMPLES[0])
        before = ids.picture_map(project)
        if len(before) < 3:
            self.skipTest("needs a project with three pictures")
        self.assertEqual([p["id"] for p in before], list(range(len(before))))
        self.assertEqual(json.loads(json.dumps(before)), before)
        self.assertEqual(ids.diff_pictures(project, project), [])
        with tempfile.TemporaryDirectory() as folder:
            def variant(name, change):
                changed = Project.load(SAMPLES[0])
                change(changed)
                path = os.path.join(folder, name)
                changed.save(path)
                return path
            kept = variant("kept.HMI", lambda p: p.remove_picture(1))
            moved = variant("moved.HMI", lambda p: p.remove_picture(1, keep_id=False))
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                status = hmi(["ids", SAMPLES[0], "--diff", kept])
            self.assertEqual(status, 0)
            self.assertEqual([line.split()[0] for line in out.getvalue().splitlines()],
                             ["removed", "no"])
            self.assertIn("was id 1 (kept free)", out.getvalue())
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                status = hmi(["ids", SAMPLES[0], "--diff", moved])
            self.assertEqual(status, 1)
            self.assertEqual(out.getvalue().count("CHANGED  picture"), len(before) - 2)
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(hmi(["ids", kept]), 0)
            self.assertIn("pictures  (%d, 1 free id)" % (len(before) - 1), out.getvalue())
            self.assertIn("    1  %s  (free id)" % (" " * len("%dx%d" % (before[0]["width"],
                                                                         before[0]["height"]))),
                          out.getvalue())


if __name__ == "__main__":
    unittest.main()
