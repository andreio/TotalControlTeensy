"""
The component and page catalog, and the page.py helpers it relies on.

  cd tools/nextion-hmi && python3 -m unittest discover tests -p test_catalog.py -v

These tests need neither Nextion Editor nor a sample project: the catalog
data carries a hash of every component and page as the editor saved it, and
the tests rebuild them and compare.
"""
import hashlib
import json
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from nextion_hmi import catalog  # noqa: E402
from nextion_hmi.page import COMPONENT_TYPES, EVENT_NAMES, Component, Page  # noqa: E402

HAVE_DATA = (catalog.DATA / "components.json").exists() and (catalog.DATA / "pages.json").exists()


def sha256(data):
    return hashlib.sha256(data).hexdigest()


@unittest.skipUnless(HAVE_DATA, "no catalog data (run dev/harvest_catalog.py)")
class Components(unittest.TestCase):
    def test_the_whole_toolbox_is_there(self):
        types = catalog.component_types()
        self.assertEqual(len(types), 30)
        self.assertEqual(len({t["type"] for t in types}), 30)
        for entry in types:
            self.assertIn(entry["type"], COMPONENT_TYPES, entry["label"])
            self.assertEqual(entry["typeName"], COMPONENT_TYPES[entry["type"]])
            self.assertTrue(entry["label"] and entry["group"] and entry["prefix"])
            self.assertIsInstance(entry["visual"], bool)

    def test_json_shape(self):
        types = catalog.component_types()
        json.dumps(types)
        for entry in types:
            names = [a["name"] for a in entry["attributes"]]
            self.assertEqual(names[:3], ["type", "id", "objname"], entry["label"])
            self.assertEqual(len(names), len(set(names)))
            for attribute in entry["attributes"]:
                if attribute["kind"] == "text":
                    self.assertIsInstance(attribute["value"], str)
                else:
                    self.assertEqual(attribute["kind"], "int")
                    self.assertLessEqual(attribute["min"], attribute["value"])
                    self.assertLessEqual(attribute["value"], attribute["max"])
                for choice in attribute.get("choices", []):
                    self.assertIsInstance(choice["value"], int)
            for event in entry["events"]:
                self.assertIn(event["section"], EVENT_NAMES)
                self.assertEqual(event["code"], "")
            self.assertEqual(entry["visual"], "x" in names)

    def test_new_component_matches_the_json(self):
        for entry in catalog.component_types():
            component = catalog.new_component(entry["type"], "fresh")
            self.assertEqual(component.type, entry["type"])
            self.assertEqual(component.name, "fresh")
            self.assertEqual(component.id, 0)
            self.assertEqual(list(component.attributes), [a["name"] for a in entry["attributes"]])
            self.assertEqual(list(component.events), [e["section"] for e in entry["events"]])
            for attribute in entry["attributes"]:
                name = attribute["name"]
                if name == "objname":
                    continue
                self.assertEqual(component.is_text(name), attribute["kind"] == "text",
                                 "%s.%s" % (entry["label"], name))
                self.assertEqual(component.get(name), attribute["value"],
                                 "%s.%s" % (entry["label"], name))
                if attribute["kind"] == "int":
                    self.assertEqual(component.limits(name), (attribute["min"], attribute["max"]),
                                     "%s.%s" % (entry["label"], name))
            again = Component.from_bytes(component.to_bytes())
            self.assertEqual(again.attributes, component.attributes)
            self.assertEqual(again.events, component.events)

    def test_components_are_byte_identical_to_the_editors(self):
        entries, _ = catalog._component_data()
        for entry in entries.values():
            harvested = entry["harvested"]
            rebuilt = catalog._raw_component(entry, harvested["name"], harvested["id"],
                                             keep_resources=True)
            self.assertEqual(sha256(rebuilt.to_bytes()), harvested["sha256"], entry["editorName"])

    def test_new_components_are_independent(self):
        a = catalog.new_component(116, "a")
        b = catalog.new_component(116, "b")
        a.set("txt", "x")
        a.events["codesup"].append("page 0")
        self.assertEqual(b.get("txt"), "newtxt")
        self.assertEqual(b.events["codesup"], [])

    def test_bad_arguments(self):
        with self.assertRaises(KeyError):
            catalog.new_component(250, "x")
        with self.assertRaises(KeyError):
            catalog.new_component(121, "x")  # a page is not a Toolbox item
        with self.assertRaises(ValueError):
            catalog.new_component(116, "")
        with self.assertRaises(ValueError):
            catalog.new_component(116, "x" * 15)

    def test_file_browser_icons(self):
        self.assertEqual(catalog.component_resources(116), [])
        resources = catalog.component_resources(65)
        self.assertEqual([r["attribute"] for r in resources], ["pic1", "pic2"])
        for resource in resources:
            self.assertTrue(resource["i"] and resource["is"])
        browser = catalog.new_component(65, "fb")
        self.assertEqual((browser.get("pic1"), browser.get("pic2")), (0xFFFF, 0xFFFF))

    def test_text_and_number_attributes_that_share_a_name(self):
        scrolling, record, browser = (catalog.new_component(t, "c") for t in (55, 66, 65))
        self.assertFalse(scrolling.is_text("dir"))
        self.assertEqual(scrolling.get("dir"), 1)
        self.assertTrue(record.is_text("dir"))
        self.assertEqual(record.get("dir"), "head0^head1^head2")
        self.assertTrue(record.is_text("format"))
        self.assertFalse(catalog.new_component(54, "n").is_text("format"))
        self.assertTrue(browser.is_text("vvs2"))
        self.assertFalse(catalog.new_component(122, "z").is_text("vvs2"))
        record.set("dir", "a^b")
        self.assertEqual(record.attributes["dir"], b"a^b")
        with self.assertRaises(ValueError):
            browser.set("filter", "x" * 65)  # filter_m is 64
        with self.assertRaises(TypeError):
            scrolling.set("dir", "left")

    def test_signedness_follows_the_editor(self):
        number, slider, gauge, record = (catalog.new_component(t, "c") for t in (54, 1, 122, 66))
        number.set("val", -5)
        self.assertEqual(number.get("val"), -5)
        self.assertFalse(slider.is_signed("val"))
        slider.set("maxval", 65535)
        self.assertEqual(slider.get("maxval"), 65535)
        self.assertTrue(gauge.is_signed("up"))
        gauge.set("down", -3)
        self.assertEqual(gauge.get("down"), -3)
        self.assertEqual(record.get("val"), -1)
        self.assertEqual(number.limits("x"), (-32768, 32767))
        self.assertEqual(number.limits("aph"), (0, 255))


@unittest.skipUnless(HAVE_DATA, "no catalog data (run dev/harvest_catalog.py)")
class Pages(unittest.TestCase):
    def test_templates(self):
        templates = catalog.page_templates()
        json.dumps(templates)
        self.assertEqual(templates[0], {"template": "blank", "label": "Blank page",
                                        "system": False, "keyboard": 0})
        self.assertEqual({t["template"]: t["keyboard"] for t in templates[1:]},
                         {"keybdA": 1, "keybdB": 2, "keybdC": 3, "keybdAP": 4})
        self.assertTrue(all(t["system"] for t in templates[1:]))

    def test_pages_are_byte_identical_to_the_editors(self):
        for name, entry in catalog._page_data().items():
            stored = (catalog.DATA / entry["file"]).read_bytes()
            self.assertEqual(sha256(stored), entry["sha256"], name)
            harvested_name = Page.from_bytes(stored).name
            if entry["system"]:
                self.assertEqual(harvested_name, name)
            self.assertEqual(catalog.new_page(name, harvested_name).to_bytes(), stored, name)

    def test_blank_page(self):
        page = catalog.new_page("blank", "settings")
        self.assertEqual(page.name, "settings")
        self.assertEqual(len(page.components), 1)
        own = page.components[0]
        self.assertEqual((own.type, own.name, own.id), (121, "settings", 0))
        self.assertEqual(page.unknown17, 0)
        self.assertEqual(Page.from_bytes(page.to_bytes()).name, "settings")
        source = catalog.source()
        self.assertEqual((own.get("w"), own.get("h")), (source["width"], source["height"]))
        wide = catalog.new_page("blank", "wide", width=800, height=480)
        self.assertEqual([wide.components[0].get(a) for a in ("w", "h", "endx", "endy")],
                         [800, 480, 799, 479])

    def test_keyboard_pages(self):
        for template in catalog.page_templates()[1:]:
            name = template["template"]
            page = catalog.new_page(name, name)
            self.assertEqual(page.name, name)
            self.assertEqual(page.components[0].name, name)
            self.assertEqual(page.unknown17, template["keyboard"])
            with self.assertRaises(ValueError):
                catalog.new_page(name, "kb")  # the editor finds it by name
            self.assertEqual([c.id for c in page.components], list(range(len(page.components))))
            again = Page.from_bytes(page.to_bytes())
            self.assertEqual(again.to_bytes(), page.to_bytes())
            fonts = catalog.template_fonts(name)
            self.assertTrue(fonts)
            for data in fonts:
                self.assertGreater(len(data), 0x2c)
            ids = list(range(40, 40 + len(fonts)))
            moved = catalog.new_page(name, name, font_ids=ids)
            used = {c.get("font") for c in moved.components if "font" in c.attributes}
            self.assertTrue(used and used <= set(ids), name)
            with self.assertRaises(ValueError):
                catalog.new_page(name, name, font_ids=ids + [99])
        self.assertEqual(catalog.template_fonts("blank"), [])

    def test_bad_arguments(self):
        with self.assertRaises(KeyError):
            catalog.new_page("nonsense", "x")
        with self.assertRaises(ValueError):
            catalog.new_page("blank", "")
        with self.assertRaises(ValueError):
            catalog.new_page("keybdA", "keybdA", width=800)


@unittest.skipUnless(HAVE_DATA, "no catalog data (run dev/harvest_catalog.py)")
class PageHelpers(unittest.TestCase):
    def test_renumber(self):
        page = catalog.new_page("blank", "p")
        for i, type_code in enumerate((116, 98, 51)):
            page.components.append(catalog.new_component(type_code, "c%d" % i))
        page.components.insert(1, catalog.new_component(54, "first"))
        page.renumber()
        self.assertEqual([c.id for c in page.components], [0, 1, 2, 3, 4])
        again = Page.from_bytes(page.to_bytes())
        self.assertEqual([c.name for c in again.components], ["p", "first", "c0", "c1", "c2"])
        del page.components[2]
        page.renumber()
        self.assertEqual([c.id for c in page.components], [0, 1, 2, 3])

    def test_clone(self):
        original = catalog.new_component(98, "b0")
        original.set_event_code("codesup", "page 1")
        copy = original.clone()
        self.assertEqual(copy.to_bytes(), original.to_bytes())
        copy.set("objname", "b1")
        copy.set("txt", "other")
        copy.events["codesup"].append("page 2")
        copy.events["extra"] = []
        self.assertEqual(original.name, "b0")
        self.assertEqual(original.get("txt"), "newtxt")
        self.assertEqual(original.events, {"codesdown": [], "codesup": ["page 1"]})


if __name__ == "__main__":
    unittest.main()
