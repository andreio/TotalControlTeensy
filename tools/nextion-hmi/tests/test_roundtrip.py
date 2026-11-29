"""
Round-trip and edit tests against real .HMI files.

  cd tools/nextion-hmi && python3 -m unittest discover tests -v

By default the tests read ~/Documents/TotalTotalController.HMI (read-only; it
is never written). Set HMI_SAMPLES to a colon-separated list of other files.
Tests are skipped if no sample exists.
"""
import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from nextion_hmi import Container, Page, Project  # noqa: E402

SAMPLES = [p for p in os.environ.get(
    "HMI_SAMPLES", os.path.expanduser("~/Documents/TotalTotalController.HMI")).split(":")
    if os.path.exists(p)]


def read(path):
    with open(path, "rb") as f:
        return f.read()


@unittest.skipUnless(SAMPLES, "no sample .HMI file found")
class RoundTrip(unittest.TestCase):
    def test_container_is_byte_identical(self):
        for path in SAMPLES:
            raw = read(path)
            self.assertEqual(Container.from_bytes(raw).to_bytes(), raw, path)

    def test_every_page_is_parsed_and_byte_identical(self):
        for path in SAMPLES:
            raw = read(path)
            project = Project(Container.from_bytes(raw))
            self.assertEqual(project.unparsed_pages, {}, path)
            self.assertTrue(project.pages, path)
            for name, page in project.pages.items():
                self.assertEqual(page.to_bytes(), project.container.find(name).data, name)
            self.assertEqual(project.modified_pages(), [])
            self.assertEqual(project.to_bytes(), raw, path)

    def test_deleted_pages_parse_too(self):
        # Old page versions left in the file exercise the parser on more data.
        for path in SAMPLES:
            for entry in Container.load(path).entries:
                data = entry.data
                if entry.name is None and len(data) >= 0x38 and \
                        struct.unpack_from("<II", data, 4) == (len(data), 0x38):
                    self.assertEqual(Page.from_bytes(data).to_bytes(), data)


@unittest.skipUnless(SAMPLES, "no sample .HMI file found")
class Edits(unittest.TestCase):
    def setUp(self):
        self.raw = read(SAMPLES[0])
        self.project = Project(Container.from_bytes(self.raw))
        self.entry_name = self.project.page_order()[0]
        self.page = self.project.pages[self.entry_name]

    def reload(self):
        data = self.project.to_bytes()
        return data, Project(Container.from_bytes(data))

    def first(self, attribute):
        return next(c for c in self.page.components[1:] if attribute in c.attributes)

    def test_same_size_edit_changes_only_that_page(self):
        component = self.first("x")
        old_x = component.get("x")
        component.move(x=old_x + 5)
        data, again = self.reload()
        self.assertEqual(len(data), len(self.raw))
        self.assertEqual(self.project.modified_pages(), [self.entry_name])
        changed = again.pages[self.entry_name].component(component.name)
        self.assertEqual(changed.get("x"), old_x + 5)
        self.assertEqual(changed.get("endx"), old_x + 5 + changed.get("w") - 1)
        # Every other entry is untouched.
        for before, after in zip(Container.from_bytes(self.raw).entries, again.container.entries):
            if before.name != self.entry_name:
                self.assertEqual(before.data, after.data)
        # Undoing the edit gives the original file back.
        component.move(x=old_x)
        self.assertEqual(self.project.to_bytes(), self.raw)

    def test_text_and_event_code_edits_survive_reload(self):
        text = self.first("txt")
        text.set("txt", "Zq")
        button = next(c for c in self.page.components[1:] if "codesup" in c.events)
        button.set_event_code("codesup", "sys0=1\n  sys1=2\n")
        data, again = self.reload()
        self.assertNotEqual(len(data), len(self.raw))
        page = again.pages[self.entry_name]
        self.assertEqual(page.component(text.name).get("txt"), "Zq")
        self.assertEqual(page.component(button.name).events["codesup"], ["sys0=1", "  sys1=2"])
        self.assertEqual(again.unparsed_pages, {})
        # Other pages are byte-for-byte what they were.
        for name in self.project.pages:
            if name != self.entry_name:
                self.assertEqual(again.container.find(name).data,
                                 Container.from_bytes(self.raw).find(name).data)

    def test_limits_are_enforced(self):
        text = self.first("txt_maxl")
        with self.assertRaises(ValueError):
            text.set("txt", "x" * (text.get("txt_maxl") + 1))
        with self.assertRaises(ValueError):
            self.first("x").set("w", 70000)
        with self.assertRaises(KeyError):
            self.first("x").set("no_such_attribute", 1)

    def test_save_refuses_to_overwrite(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "copy.HMI")
            self.project.save(path)
            self.assertEqual(read(path), self.raw)
            with self.assertRaises(FileExistsError):
                self.project.save(path)


if __name__ == "__main__":
    unittest.main()
