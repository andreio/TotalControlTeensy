"""
Structure changes: pages, pictures and fonts added, removed, reordered and
renamed, and the main.HMI checksum that goes with them.

  cd tools/nextion-hmi && python3 -m unittest discover tests -v

Samples are found as in test_roundtrip.py (HMI_SAMPLES, a colon-separated
list), with the development sample as a second default. They are only read.
The tests don't run the editor; that every such file opens and compiles there
was checked by hand with nextion-compile (see dev/README.md).
"""
import hashlib
import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from nextion_hmi import Container, HMIFormatError, Page, Project  # noqa: E402
from nextion_hmi.checksum import main_checksum  # noqa: E402
from nextion_hmi.container import BACKUP_TABLE_OFFSET  # noqa: E402
from nextion_hmi.pictures import (decode_picture, encode_picture, free_picture,  # noqa: E402
                                  read_png, write_png)
from nextion_hmi.project import copy_page, set_page_name  # noqa: E402
from nextion_hmi.resources import FREE_FILE_NAME, file_name_of, with_file_name  # noqa: E402

FREE_PICTURE_SHA1 = "068a85aa0ec74307097bb4005faf95106ad8beed"

DEFAULTS = ("~/Documents/TotalTotalController.HMI",
            "~/.local/share/nextion-hmi-dev/samples/total.HMI")
SAMPLES = [p for p in os.environ.get(
    "HMI_SAMPLES", ":".join(os.path.expanduser(d) for d in DEFAULTS)).split(":")
    if os.path.exists(p)]


def read(path):
    with open(path, "rb") as f:
        return f.read()


def looks_like_settings(data):
    return (len(data) >= 0x60 and struct.unpack_from("<I", data, 4)[0] == 0x60
            and (len(data) - 0x60) % 16 == 0
            and struct.unpack_from("<I", data, 0x1C)[0] == (len(data) - 0x60) // 16)


@unittest.skipUnless(SAMPLES, "no sample .HMI file found")
class Checksum(unittest.TestCase):
    def test_every_main_hmi_version_in_the_samples(self):
        checked = 0
        for path in SAMPLES:
            for entry in Container.load(path).entries:  # deleted ones are old versions
                if looks_like_settings(entry.data):
                    self.assertEqual(struct.unpack_from("<I", entry.data, 0)[0],
                                     main_checksum(entry.data), path)
                    checked += 1
            self.assertTrue(Project.load(path).settings_checksum_ok(), path)
        self.assertGreaterEqual(checked, len(SAMPLES))


@unittest.skipUnless(SAMPLES, "no sample .HMI file found")
class ContainerEntries(unittest.TestCase):
    def setUp(self):
        self.raw = read(SAMPLES[0])
        self.container = Container.from_bytes(self.raw)

    def test_add_then_remove_gives_the_file_back(self):
        before = [(e.raw_name, e.data) for e in self.container.entries]
        self.container.add("77.pa", b"hello")
        data = self.container.to_bytes()
        self.assertEqual(len(data), len(self.raw) + 5)
        again = Container.from_bytes(data)  # checks offsets and the table checksum
        self.assertEqual(again.find("77.pa").data, b"hello")
        self.assertEqual([(e.raw_name, e.data) for e in again.entries[:-1]], before)
        size = 4 + len(again.entries) * 28 + 4
        self.assertEqual(data[:size], data[BACKUP_TABLE_OFFSET:BACKUP_TABLE_OFFSET + size])
        again.remove("77.pa")
        back = again.to_bytes()
        # The original again, but for what an older, longer table had left
        # behind the current one (the added entry was written over that).
        original = 4 + len(before) * 28 + 4
        self.assertEqual(len(back), len(self.raw))
        self.assertEqual(back[:original], self.raw[:original])
        self.assertEqual(back[BACKUP_TABLE_OFFSET:BACKUP_TABLE_OFFSET + original], self.raw[:original])
        self.assertEqual(back[original:size], bytes(28))
        self.assertEqual(back[size:BACKUP_TABLE_OFFSET], self.raw[size:BACKUP_TABLE_OFFSET])
        self.assertEqual(back[BACKUP_TABLE_OFFSET + size:], self.raw[BACKUP_TABLE_OFFSET + size:])
        self.assertEqual([(e.raw_name, e.data) for e in Container.from_bytes(back).entries], before)

    def test_remove_takes_the_data_out(self):
        victim = self.container.live_entries()[-1]
        self.container.remove(victim.name)
        data = self.container.to_bytes()
        self.assertEqual(len(data), len(self.raw) - len(victim.data))
        again = Container.from_bytes(data)
        self.assertIsNone(again.find(victim.name))
        self.assertEqual(len(again.entries), struct.unpack_from("<I", self.raw, 0)[0] - 1)
        size = 4 + len(again.entries) * 28 + 4
        self.assertEqual(data[:size], data[BACKUP_TABLE_OFFSET:BACKUP_TABLE_OFFSET + size])

    def test_names_are_checked(self):
        with self.assertRaises(ValueError):
            self.container.add(self.container.live_entries()[0].name, b"")
        with self.assertRaises(ValueError):
            self.container.add("a-name-longer-than-15", b"")
        with self.assertRaises(KeyError):
            self.container.remove("no-such.pa")


class Structure(unittest.TestCase):
    """Base: a fresh project per test and helpers."""

    def setUp(self):
        self.raw = read(SAMPLES[0])
        self.project = Project(Container.from_bytes(self.raw))

    def ordered(self, project=None):
        project = project or self.project
        return [project.pages[name] for name in project.page_order()]

    def blank(self, name):
        page = copy_page(self.ordered()[0], name)
        del page.components[1:]
        return page

    def reload(self):
        data = self.project.to_bytes()
        again = Project(Container.from_bytes(data))
        self.assertTrue(again.settings_checksum_ok())
        self.assertEqual(again.unparsed_pages, {})
        settings = again.container.find("main.HMI").data
        self.assertEqual(struct.unpack_from("<I", settings, 0x1C)[0], len(again.resources()))
        self.assertEqual(settings[4:0x1C] + settings[0x20:0x60],
                         self.original_settings()[4:0x1C] + self.original_settings()[0x20:0x60])
        # The model and the file agree.
        self.assertEqual(list(self.project.pages), again.page_order())
        self.assertEqual(self.project.page_order(), again.page_order())
        for name, page in self.project.pages.items():
            self.assertEqual(page.to_bytes(), again.container.find(name).data)
        live = [e.name for e in again.container.live_entries()]
        self.assertEqual(len(live), len(set(live)))
        return data, again

    def original_settings(self):
        return Container.from_bytes(self.raw).find("main.HMI").data

    def original_entries(self):
        return {e.name: e.data for e in Container.from_bytes(self.raw).live_entries()}

    def names(self, project=None):
        return [page.name for page in self.ordered(project)]


@unittest.skipUnless(SAMPLES, "no sample .HMI file found")
class Pages(Structure):
    def test_same_pages_change_nothing(self):
        self.project.set_pages(self.ordered())
        self.assertEqual(self.project.to_bytes(), self.raw)

    def test_add_at_the_end(self):
        before = self.names()
        self.project.set_pages(self.ordered() + [self.blank("extra")])
        _, again = self.reload()
        self.assertEqual(self.names(again), before + ["extra"])
        new = again.page_order()[-1]
        used = {name for name in self.original_entries() if name.endswith(".pa")}
        lowest = next(n for n in range(len(used) + 1) if "%d.pa" % n not in used)
        self.assertEqual(new, "%d.pa" % lowest)
        self.assertEqual(len(again.pages[new].components), 1)
        self.assertEqual(again.pages[new].components[0].name, "extra")
        self.assertEqual(again.page("extra"), again.page(len(before)))
        self.assertIn(new, self.project.modified_pages())
        for name, data in self.original_entries().items():  # nothing else moved
            if name != "main.HMI":
                self.assertEqual(again.container.find(name).data, data, name)

    def test_add_in_the_middle(self):
        before = self.names()
        pages = self.ordered()
        pages.insert(1, self.blank("middle"))
        self.project.set_pages(pages)
        _, again = self.reload()
        self.assertEqual(self.names(again), before[:1] + ["middle"] + before[1:])
        self.assertIs(self.project.page(1), pages[1])

    def test_delete(self):
        if len(self.project.pages) < 2:
            self.skipTest("needs two pages")
        pages = self.ordered()
        gone = self.project.page_order()[1]
        self.project.set_pages(pages[:1] + pages[2:])
        data, again = self.reload()
        self.assertIsNone(again.container.find(gone))
        self.assertNotIn(gone, self.project.pages)
        self.assertEqual(self.names(again), [p.name for p in pages[:1] + pages[2:]])
        self.assertEqual(len(data), len(self.raw) - len(self.original_entries()[gone]) - 16)
        # The freed number is the next one used, as in the editor.
        self.project.set_pages(self.ordered() + [self.blank("again")])
        used = {n for n in self.original_entries() if n.endswith(".pa")} - {gone}
        lowest = next(n for n in range(len(used) + 2) if "%d.pa" % n not in used)
        self.assertEqual(self.project.page_order()[-1], "%d.pa" % lowest)
        self.reload()

    def test_reorder_changes_only_the_settings(self):
        if len(self.project.pages) < 2:
            self.skipTest("needs two pages")
        pages = self.ordered()
        self.project.set_pages(pages[1:] + pages[:1])
        data, again = self.reload()
        self.assertEqual(len(data), len(self.raw))
        self.assertEqual(self.names(again), [p.name for p in pages[1:] + pages[:1]])
        for name, original in self.original_entries().items():
            self.assertEqual(again.container.find(name).data == original, name != "main.HMI")
        self.assertEqual(self.project.modified_pages(), [])
        self.assertIs(self.project.page(0), pages[1])
        # and back again gives the original file
        self.project.set_pages(pages)
        self.assertEqual(self.project.to_bytes(), self.raw)

    def test_rename(self):
        page = self.ordered()[-1]
        entry = self.project.page_order()[-1]
        self.project.rename_page(page, "renamed_14char")
        self.project.set_pages(self.ordered())
        _, again = self.reload()
        renamed = again.pages[entry]
        self.assertEqual(renamed.name, "renamed_14char")
        self.assertEqual(renamed.raw_name, b"renamed_14char\0\0")
        self.assertEqual(renamed.components[0].name, "renamed_14char")
        self.assertEqual(self.project.modified_pages(), [entry])
        self.assertIs(self.project.page("renamed_14char"), page)

    def test_rename_by_key_and_bad_names(self):
        first = self.names()[0]
        self.project.rename_page(0, "other")
        self.assertEqual(self.names()[0], "other")
        self.project.rename_page("other", first)
        self.assertEqual(self.project.to_bytes(), self.raw)
        # The editor's own rules, read off its rename box.
        for bad in ("", "x" * 15, "9lives", "a-b", "a.b", 'a"b', "x=y", "a[0]", "a,b", "a/b",
                    "tab\t", "snow\u2603", "keybdB", "keybdD"):
            with self.assertRaises(ValueError, msg=bad):
                self.project.rename_page(0, bad)
        self.assertEqual(self.project.to_bytes(), self.raw)
        for good in ("x" * 14, "_x", "Page_2", "a b", "caf\u00e9", "if", "keybdAP", "keybda"):
            self.project.rename_page(0, good)
            self.assertEqual(self.names()[0], good)
            self.assertEqual(self.ordered()[0].components[0].name, good)
        self.project.rename_page(0, first)
        if len(self.project.pages) > 1:
            with self.assertRaises(ValueError):
                self.project.rename_page(0, self.names()[1])
        self.project.rename_page(0, first)  # its own name is fine
        self.assertEqual(self.project.to_bytes(), self.raw)

    def test_code_that_names_a_page_is_reported(self):
        page = self.ordered()[0]
        old = page.name
        first_event = next(iter(page.components[0].events))
        page.components[0].events[first_event] = [
            "click %s,1" % old, "page %s" % old, "%s_x.val=1" % old, "x%s.val=1" % old,
            't0.txt="%s"' % old, "//%s" % old, "%s.b0.val=1//yes" % old]
        self.project.startup_script = "page %s\npage 0" % old
        where = "%s.%s %s line " % (old, old, first_event)
        expected = [where + "1", where + "2", where + "7", "Program.s line 1"]
        found = self.project.references("page", old)
        self.assertEqual([f for f in found if f.startswith(where) or f.startswith("Program.s")],
                         expected)
        warnings = self.project.rename_page(page, "brand_new")
        self.assertEqual(len(warnings), len(found))
        self.assertIn("brand_new.brand_new %s line 1 still names page %s" % (first_event, old),
                      warnings[0])
        self.assertEqual(self.project.rename_page(page, "brand_new"), [])
        self.assertEqual(self.project.references("page", "no_such_name"), [])

    def test_duplicate(self):
        source = self.ordered()[0]
        copy = copy_page(source, "main_copy")
        self.assertIsNot(copy.components[0], source.components[0])
        copy.components[0].set("x", 0)
        self.project.set_pages(self.ordered() + [copy])
        _, again = self.reload()
        twin = again.page("main_copy")
        self.assertEqual(len(twin.components), len(source.components))
        original = again.page(0)
        self.assertEqual(original.to_bytes(), self.original_entries()[again.page_order()[0]])
        for a, b in zip(original.components[1:], twin.components[1:]):
            self.assertEqual(a.to_bytes(), b.to_bytes())
        # Changing the copy leaves the original alone.
        copy.components[-1].attributes["id"] = b"\x7f" * len(copy.components[-1].attributes["id"])
        self.assertEqual(source.to_bytes(), self.original_entries()[self.project.page_order()[0]])

    def test_refusals_leave_the_project_alone(self):
        pages = self.ordered()
        nameless = self.blank("fine")
        nameless.components[0].set("objname", "different")
        not_a_page = self.blank("fine")
        if len(pages[0].components) > 1:
            not_a_page.components[0] = pages[0].components[1]
        cases = [
            [],                                    # no pages
            pages + [pages[0]],                    # the same page twice
            pages + [self.blank(pages[0].name)],   # duplicate name
            pages + [nameless],                    # header and component disagree
            pages + ["0.pa"],                      # not a Page
        ]
        if len(pages[0].components) > 1:
            cases.append(pages + [not_a_page])
        for case in cases:
            with self.assertRaises((ValueError, TypeError)):
                self.project.set_pages(case)
            self.assertEqual(self.project.to_bytes(), self.raw)
        page = self.blank("fine")
        with self.assertRaises(ValueError):
            set_page_name(page, "much_too_long_a_name")
        self.assertEqual(page.name, "fine")

    def test_several_changes_in_a_row(self):
        pages = self.ordered()
        self.project.rename_page(pages[0], "first_renamed")
        new = [self.blank("n%d" % i) for i in range(3)]
        self.project.set_pages([new[0]] + pages[::-1] + [new[1]])
        self.reload()
        self.project.set_pages([new[1], pages[0], new[2]])
        _, again = self.reload()
        self.assertEqual(self.names(again), ["n1", "first_renamed", "n2"])
        self.assertEqual(sorted(n for n in (e.name for e in again.container.live_entries())
                                if n.endswith(".pa")), sorted(again.page_order()))


def picture_attributes(project):
    out = {}
    for entry, page in project.pages.items():
        for index, component in enumerate(page.components):
            for name, value in component.attributes.items():
                if name.startswith(("pic", "bpic", "ppic")):
                    out[entry, index, name] = int.from_bytes(value, "little")
    return out


def font_attributes(project):
    return {(entry, index): component.get("font")
            for entry, page in project.pages.items()
            for index, component in enumerate(page.components)
            if "font" in component.attributes}


@unittest.skipUnless(SAMPLES, "no sample .HMI file found")
class Pictures(Structure):
    def setUp(self):
        super().setUp()
        self.pictures = self.project.pictures()
        if len(self.pictures) < 2:
            self.skipTest("needs a project with two pictures")
        self.data = [(self.project.container.find(p["entry"]).data,
                      self.project.container.find(p["entry"] + "s").data)
                     for p in self.pictures]

    def test_add(self):
        i_data, is_data = self.data[0]
        new_id = self.project.add_picture(i_data, is_data)
        self.assertEqual(new_id, len(self.pictures))
        _, again = self.reload()
        added = again.pictures()[new_id]
        used = set(self.original_entries())
        lowest = next(n for n in range(len(used)) if "%d.i" % n not in used
                      and "%d.is" % n not in used)
        self.assertEqual(added["entry"], "%d.i" % lowest)
        self.assertEqual(again.container.find(added["entry"]).data, i_data)
        self.assertEqual(again.container.find(added["entry"] + "s").data, is_data)
        self.assertEqual((added["width"], added["height"]),
                         (self.pictures[0]["width"], self.pictures[0]["height"]))
        self.assertEqual([p["entry"] for p in again.pictures()[:-1]],
                         [p["entry"] for p in self.pictures])
        kinds = [kind for kind, _ in again.resources()]
        self.assertEqual(kinds, sorted(kinds, key=["i", "zi", "pa"].index))
        self.assertEqual(self.project.modified_pages(), [])

    def test_add_without_a_source(self):
        new_id = self.project.add_picture(self.data[0][0])
        _, again = self.reload()
        self.assertIsNone(again.pictures()[new_id]["data"])

    def test_replace(self):
        entry = self.pictures[1]["entry"]
        self.project.replace_picture(1, *self.data[0])
        _, again = self.reload()
        self.assertEqual([p["entry"] for p in again.pictures()],
                         [p["entry"] for p in self.pictures])
        self.assertEqual(again.container.find(entry).data, self.data[0][0])
        self.assertEqual(again.container.find(entry + "s").data, self.data[0][1])
        self.assertEqual(again.container.find("main.HMI").data, self.original_settings())
        self.project.replace_picture(1, self.data[1][0])
        self.assertIsNone(self.project.container.find(entry + "s"))
        self.project.replace_picture(1, *self.data[1])
        self.assertEqual(self.project.container.find(entry + "s").data, self.data[1][1])

    def test_remove_renumbers_attributes(self):
        before = picture_attributes(self.project)
        self.assertTrue(any(v not in (0, 65535) for v in before.values()),
                        "the sample has no attribute pointing above picture 0")
        entry = self.pictures[0]["entry"]
        warnings = self.project.remove_picture(0, keep_id=False)
        self.assertIsInstance(warnings, list)
        _, again = self.reload()
        self.assertEqual([p["entry"] for p in again.pictures()],
                         [p["entry"] for p in self.pictures[1:]])
        self.assertIsNone(again.container.find(entry))
        self.assertIsNone(again.container.find(entry + "s"))
        after = picture_attributes(again)
        self.assertEqual(set(after), set(before))
        for key, value in before.items():
            expected = value if value in (0, 65535) else value - 1
            self.assertEqual(after[key], expected, key)

    def test_remove_in_the_middle(self):
        before = picture_attributes(self.project)
        self.project.remove_picture(1, keep_id=False)
        _, again = self.reload()
        for key, value in picture_attributes(again).items():
            old = before[key]
            self.assertEqual(value, old - 1 if 1 < old < 65535 else old, key)

    def test_bad_data_and_ids(self):
        i_data, is_data = self.data[0]
        for call in (lambda: self.project.add_picture(b"not a picture"),
                     lambda: self.project.add_picture(i_data[:-1]),
                     lambda: self.project.add_picture(i_data, b"junk"),
                     lambda: self.project.add_picture(is_data, is_data),
                     lambda: self.project.replace_picture(0, b"")):
            with self.assertRaises(HMIFormatError):
                call()
        for call in (lambda: self.project.remove_picture(len(self.pictures)),
                     lambda: self.project.remove_picture(-1),
                     lambda: self.project.replace_picture(99, i_data, is_data),
                     lambda: self.project.references("picture", 99)):
            with self.assertRaises(KeyError):
                call()
        with self.assertRaises(ValueError):
            self.project.references("sound", 0)
        self.assertEqual(self.project.to_bytes(), self.raw)

    def test_references(self):
        page = self.ordered()[0]
        target = len(self.pictures) - 1
        for component in page.components:           # nobody uses the last picture
            for name in component.attributes:
                if name.startswith("pic") and component.get(name) == target:
                    component.set(name, 65535)
            for section in component.events:
                component.events[section] = []
        self.project.set_pages([page])              # ... and there is no other page
        self.project.startup_script = "page 0"
        if self.project.macros():
            self.project.set_macros([])
        self.assertEqual(self.project.references("picture", target), [])

        users = [c for c in page.components[1:] if "sta" in c.attributes
                 and "pic" in c.attributes and "picc" in c.attributes]
        if len(users) < 2:
            self.skipTest("needs two components with sta, pic and picc")
        image, crop = users[0], users[1]
        for component, sta in ((image, 2), (crop, 0)):
            component.set("sta", sta)
            component.set("pic", target)
            component.set("picc", target)
        first_event = next(iter(page.components[0].events))
        page.components[0].events[first_event] = [
            "//%s.pic=%d is only a comment" % (image.name, target),
            "%s.pic=%d" % (image.name, target),
            "pic 0,0,%d" % target,
            "%s.pic=%d" % (image.name, target + 10),
            'xstr 0,0,10,10,0,0,%d,0,0,2,"text"' % target,
            '%s.txt="pic=%d is only text"' % (image.name, target),
        ]
        self.project.startup_script = "page 0\nif(sys0==1)\n{\n  %s.picc=%d\n}" % (crop.name, target)
        where = "%s.%s %s line " % (page.name, page.components[0].name, first_event)
        self.assertEqual(self.project.references("picture", target), [
            "%s.%s.pic" % (page.name, image.name),
            "%s.%s.picc" % (page.name, crop.name),
            where + "2", where + "3", where + "5",
            "Program.s line 4",
        ])
        warnings = self.project.remove_picture(target - 1, keep_id=False)
        self.assertEqual(image.get("pic"), target - 1)
        self.assertEqual(crop.get("picc"), target - 1)
        self.assertTrue(any("Program.s line 4" in w for w in warnings), warnings)
        self.assertTrue(any(where + "4" in w for w in warnings), warnings)


@unittest.skipUnless(SAMPLES, "no sample .HMI file found")
class StablePictureIds(Structure):
    """Deleting a picture leaves a stand-in, so later pictures keep their ids."""

    def setUp(self):
        super().setUp()
        self.pictures = self.project.pictures()
        if len(self.pictures) < 3:
            self.skipTest("needs a project with three pictures")
        self.entries = [p["entry"] for p in self.pictures]

    def named(self, name, pixel=b"\x10\x20\x30\xff"):
        png = with_file_name(write_png(2, 2, pixel * 4), name)
        return encode_picture(2, 2, None, name, png)

    def test_remove_keeps_every_other_id(self):
        before = picture_attributes(self.project)
        warnings = self.project.remove_picture(1)
        self.assertIsInstance(warnings, list)
        _, again = self.reload()
        listed = again.pictures()
        self.assertEqual([p["entry"] for p in listed], self.entries)
        self.assertEqual([p["free"] for p in listed], [i == 1 for i in range(len(listed))])
        self.assertEqual((listed[1]["width"], listed[1]["height"], listed[1]["file_name"]),
                         (1, 1, FREE_FILE_NAME))
        self.assertEqual(again.free_pictures(), [1])
        self.assertEqual((again.container.find(self.entries[1]).data,
                          again.container.find(self.entries[1] + "s").data), free_picture())
        self.assertEqual(picture_attributes(again), before)       # nothing is rewritten
        self.assertEqual(self.project.modified_pages(), [])
        for entry in self.entries[:1] + self.entries[2:]:
            self.assertEqual(again.container.find(entry).data, self.original_entries()[entry])
        with self.assertRaises(ValueError):
            self.project.remove_picture(1)                         # already free

    def test_the_last_one_is_really_removed_with_stand_ins_before_it(self):
        last = len(self.pictures) - 1
        self.project.remove_picture(last - 1)
        self.assertEqual(self.project.free_pictures(), [last - 1])
        self.project.remove_picture(last)
        _, again = self.reload()
        self.assertEqual([p["entry"] for p in again.pictures()], self.entries[:last - 1])
        self.assertEqual(again.free_pictures(), [])
        for entry in self.entries[last - 1:]:
            self.assertIsNone(again.container.find(entry))
            self.assertIsNone(again.container.find(entry + "s"))

    def test_add_appends_or_takes_a_free_id(self):
        self.project.remove_picture(0)
        self.project.remove_picture(1)
        i_data, is_data = self.named("_gen.toggle.0a1b.png")
        self.assertEqual(self.project.add_picture(i_data, is_data), len(self.pictures))
        self.assertEqual(self.project.free_pictures(), [0, 1])
        self.assertEqual(self.project.add_picture(i_data, is_data, reuse_free=True), 0)
        with self.assertRaises(ValueError):
            self.project.add_picture(i_data, is_data, reuse_free=2)     # not free
        self.assertEqual(self.project.add_picture(i_data, is_data, reuse_free=1), 1)
        # Nothing free any more: it is appended.
        self.assertEqual(self.project.add_picture(i_data, is_data, reuse_free=True),
                         len(self.pictures) + 1)
        _, again = self.reload()
        listed = again.pictures()
        self.assertEqual([p["entry"] for p in listed][:len(self.entries)], self.entries)
        self.assertEqual([p["file_name"] for p in listed][:2], ["_gen.toggle.0a1b.png"] * 2)
        self.assertFalse(any(p["free"] for p in listed))

    def test_compact_moves_ids_and_attributes(self):
        before = picture_attributes(self.project)
        self.project.remove_picture(0)
        self.project.remove_picture(1)
        count = len(self.pictures)
        moves, warnings = self.project.compact_pictures()
        self.assertEqual(moves, [(old, old - 2) for old in range(2, count)])
        self.assertIsInstance(warnings, list)
        _, again = self.reload()
        self.assertEqual([p["entry"] for p in again.pictures()], self.entries[2:])
        for key, value in picture_attributes(again).items():
            old = before[key]
            self.assertEqual(value, old - 2 if 1 < old < 65535 else old, key)
        self.assertEqual(again.compact_pictures(), ([], []))

    def test_warnings_name_only_the_deleted_picture(self):
        page = self.ordered()[0]
        first_event = next(iter(page.components[0].events))
        page.components[0].events[first_event] = ["pic 0,0,1", "pic 0,0,2"]
        warnings = self.project.remove_picture(1)
        where = "%s.%s %s line " % (page.name, page.components[0].name, first_event)
        self.assertTrue(any(where + "1" in w and "is deleted" in w for w in warnings), warnings)
        self.assertFalse(any(where + "2" in w for w in warnings), warnings)

    def test_file_names(self):
        png = write_png(2, 2, bytes(16))
        self.assertIsNone(file_name_of(png))
        named = with_file_name(png, "C:\\art\\knob lit.png")
        self.assertEqual(file_name_of(named), "knob lit.png")
        self.assertEqual(read_png(named), read_png(png))
        self.assertEqual(with_file_name(named, "/x/knob lit.png"), named)   # replaced, not added twice
        self.assertEqual(file_name_of(with_file_name(named, "other.png")), "other.png")
        for other in (b"\xff\xd8\xff\xe0 a jpeg", b"BM a bitmap", png[:20]):
            self.assertEqual(with_file_name(other, "x.jpg"), other)
            self.assertIsNone(file_name_of(other))
        self.assertEqual(with_file_name(png, ""), png)
        # The files in a project the editor wrote carry no name and are not free.
        self.assertEqual([(p["file_name"], p["free"]) for p in self.pictures],
                         [(None, False)] * len(self.pictures))

    def test_the_stand_in_is_always_the_same_bytes(self):
        i_data, is_data = free_picture()
        self.assertEqual(hashlib.sha1(i_data + is_data).hexdigest(), FREE_PICTURE_SHA1)
        self.assertEqual(decode_picture(i_data), (1, 1, bytes(4)))
        self.assertEqual(decode_picture(free_picture(raw=True)[0]), (1, 1, b"\xff" * 4))


@unittest.skipUnless(SAMPLES, "no sample .HMI file found")
class Fonts(Structure):
    def setUp(self):
        super().setUp()
        self.fonts = self.project.fonts()
        if len(self.fonts) < 2:
            self.skipTest("needs a project with two fonts")

    def test_add(self):
        data = self.project.container.find(self.fonts[0]["entry"]).data
        new_id = self.project.add_font(data)
        self.assertEqual(new_id, len(self.fonts))
        _, again = self.reload()
        added = again.fonts()[new_id]
        used = set(self.original_entries())
        lowest = next(n for n in range(len(used)) if "%d.zi" % n not in used)
        self.assertEqual(added["entry"], "%d.zi" % lowest)
        self.assertEqual(again.container.find(added["entry"]).data, data)
        self.assertEqual(added["name"], self.fonts[0]["name"])
        kinds = [kind for kind, _ in again.resources()]
        self.assertEqual(kinds, sorted(kinds, key=["i", "zi", "pa"].index))
        with self.assertRaises(HMIFormatError):
            self.project.add_font(data[:-3])
        with self.assertRaises(HMIFormatError):
            self.project.add_font(b"\0" * 100)

    def test_remove_renumbers_attributes(self):
        before = font_attributes(self.project)
        entry = self.fonts[0]["entry"]
        references = self.project.references("font", 0)
        self.assertEqual(len([r for r in references if r.endswith(".font")]),
                         sum(1 for v in before.values() if v == 0))
        self.project.remove_font(0)
        _, again = self.reload()
        self.assertIsNone(again.container.find(entry))
        self.assertEqual([f["entry"] for f in again.fonts()],
                         [f["entry"] for f in self.fonts[1:]])
        after = font_attributes(again)
        for key, value in before.items():
            self.assertEqual(after[key], value - 1 if value > 0 else 0, key)

    def test_remove_the_last_changes_no_page(self):
        self.project.remove_font(len(self.fonts) - 1)
        self.assertEqual(self.project.modified_pages(), [])
        with self.assertRaises(KeyError):
            self.project.remove_font(len(self.fonts) - 1)
        self.reload()


@unittest.skipUnless(SAMPLES, "no sample .HMI file found")
class Everything(Structure):
    def test_all_samples_survive_a_mix_of_changes(self):
        for path in SAMPLES:
            self.raw = read(path)
            self.project = Project(Container.from_bytes(self.raw))
            pages = self.ordered()
            self.project.set_pages(pages[::-1] + [self.blank("zz_new")])
            pictures, fonts = self.project.pictures(), self.project.fonts()
            if pictures:
                entry = pictures[0]["entry"]
                source = self.project.container.find(entry + "s")
                self.project.add_picture(self.project.container.find(entry).data,
                                         source and source.data)
                self.project.remove_picture(0, keep_id=False)
            if fonts:
                self.project.add_font(self.project.container.find(fonts[-1]["entry"]).data)
                self.project.remove_font(0)
            _, again = self.reload()
            self.assertEqual(len(again.pictures()), len(pictures))
            self.assertEqual(len(again.fonts()), len(fonts))
            self.assertEqual(len(again.pages), len(pages) + 1)
            for page in again.pages.values():
                self.assertIsInstance(page, Page)


if __name__ == "__main__":
    unittest.main()
