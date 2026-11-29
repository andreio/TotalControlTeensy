"""
What can be added to a project: every component type of Nextion Editor's
Toolbox, and its ready-made pages, with the editor's own defaults.

Everything here was read from Nextion Editor 1.68.2 for the display model
NX4827P043_011 (Intelligent series, 480x272) by `dev/harvest_catalog.py`,
which clicks each Toolbox item, saves, and reads the result back. The data is
in `catalog_data/`:

  components.json   one entry per Toolbox item: the attributes in the order
                    the editor writes them (name, text or integer, width,
                    signedness, default value, and what the editor's
                    Attribute pane says about it), and the event sections
  pages.json        the page templates
  pages/*.pa        each template's page exactly as the editor saved it
  fonts/*.zi        the fonts the editor imports with its keyboard pages
  pictures/*        the two icons the editor imports with a file browser

Components
----------
`new_component(type, name)` gives a component as the editor creates it, at
0,0 with id 0; put it in `page.components` and call `page.renumber()`.

Some defaults point at project resources:

- Picture ids (`pic`, `picc`, ...), `font` and `vid` are positions in the
  project's lists. New components use font 0 and no picture (65535), as in
  the editor; the project needs at least one font for components with text.
- The file browser is the one component the editor imports resources for: a
  folder icon (`pic1`) and a file icon (`pic2`). `new_component` leaves both
  at 65535 (no icon), which compiles; `component_resources(65)` returns the
  two icons so that a caller that can add pictures can do what the editor does.

Pages
-----
`new_page("blank", name)` is the page the editor's "Add page" makes.

The other templates are the editor's on-screen keyboards. A text or number
component uses one through its `key` attribute, which holds the keyboard's
number (`page_templates()[i]["keyboard"]`: 1 keybdA, 2 keybdB, 3 keybdC,
4 keybdAP; 255 = none), not a page id. The editor finds the page by its name
and by the same number in page header byte 0x17 (`Page.unknown17`); with
either one changed the compile fails with "Lost on-screen keyboard page". So a
keyboard page must keep its template's name, and `new_page` refuses another.
The editor also requires the component to have `vscope` 1 (global), keeps one
page per keyboard, and won't delete a keyboard page that a component is bound
to.

A keyboard page needs fonts that the editor imports with it (and reuses if
they are already there). `template_fonts(template)` returns them;
`new_page(template, name, font_ids=[...])` points the page's `font`
attributes at the project's ids for them, in the same order. Without
`font_ids` the page keeps the ids it had in the harvested project, which are
only right by accident. `install_fonts(project, template)` does the adding
for a project that has `add_font`, and `new_page_for(project, template, name)`
is both steps in one.

In main.HMI the editor marks the resources it imported by itself (these fonts,
the file browser's icons) with 1 in the last byte of the record's kind field.
"""
import functools
import json
from pathlib import Path

from .page import COMPONENT_TYPES, EVENT_NAMES, TEXT_ENCODING, Component, Page

DATA = Path(__file__).resolve().parent / "catalog_data"

NO_PICTURE = 0xFFFF

# The Attribute pane's kind codes, for the ones with an obvious meaning. The
# rest (1, 2, 8, 9, 11-14, 66, 97) are plain numbers of various widths.
ROLES = {15: "text", 18: "color", 34: "picture", 49: "font", 81: "choice",
         113: "keyboard", 130: "video", 146: "gmov", 162: "audio"}


@functools.lru_cache(maxsize=None)
def _component_data():
    with open(DATA / "components.json", encoding="utf-8") as f:
        data = json.load(f)
    return {entry["type"]: entry for entry in data["components"]}, data["source"]


@functools.lru_cache(maxsize=None)
def _page_data():
    with open(DATA / "pages.json", encoding="utf-8") as f:
        data = json.load(f)
    return {entry["template"]: entry for entry in data["pages"]}


def source():
    """What the catalog was read from: {"editor", "model", "modelId", "width", "height"}."""
    return dict(_component_data()[1])


# ---- components -------------------------------------------------------------

def _choices(note):
    """[{"value", "label"}] from an editor note like "Wordwrap:0-False;1-True"."""
    if ":" not in note:
        return None
    out = []
    for part in note.rsplit(":", 1)[1].split(";"):
        number, dash, label = part.partition("-")
        if not dash or not number.strip().isdigit() or not label.strip():
            return None
        out.append({"value": int(number), "label": label.strip()})
    return out or None


def _attribute_json(attribute):
    if attribute["kind"] == "text":
        out = {"name": attribute["name"], "kind": "text", "value": attribute["value"]}
    else:
        bits = 8 * attribute["width"]
        signed = attribute["signed"]
        out = {"name": attribute["name"], "kind": "int", "value": attribute["value"],
               "min": -(1 << (bits - 1)) if signed else 0,
               "max": (1 << (bits - 1)) - 1 if signed else (1 << bits) - 1}
    editor = attribute["editor"]
    out["shown"] = editor is not None  # listed in the editor's Attribute pane
    if editor is not None:
        out["note"] = editor["note"]
        out["runtime"] = editor["runtime"]  # green in the pane: code can change it
        if editor["kind"] in ROLES:
            out["role"] = ROLES[editor["kind"]]
        if editor["kind"] == 81:
            choices = _choices(editor["note"])
            if choices:
                out["choices"] = choices
    return out


def component_types():
    """The Toolbox, JSON-ready: [{type, typeName, label, group, visual,
    attributes, events}], in the editor's order.

    Each attribute is {name, kind: "text", value} or {name, kind: "int",
    value, min, max} with the editor's default, plus `shown` (the editor lists
    it in its Attribute pane) and, for shown ones, `note` (the editor's own
    description), `runtime` (code may change it while running), `role`
    ("color", "picture", "font", "choice", ...) and `choices` where the note
    lists them. Each event is {section, label, code: ""}. `prefix` is what
    the editor names new components with ("t" gives t0, t1, ...).
    """
    out = []
    for entry in _component_data()[0].values():
        attributes = [_attribute_json(a) for a in entry["attributes"]]
        for attribute in attributes:
            if attribute["name"] == "id":
                attribute["value"] = 0
            if attribute["name"] in _unset_resources(entry):
                attribute["value"] = NO_PICTURE
        out.append({
            "type": entry["type"],
            "typeName": COMPONENT_TYPES.get(entry["type"], entry["editorName"]),
            "label": entry["label"],
            "group": entry["group"],
            "visual": entry["visual"],
            "editorName": entry["editorName"],
            "prefix": entry["prefix"],
            "attributes": attributes,
            "events": [{"section": e["section"],
                        "label": EVENT_NAMES.get(e["section"], e["label"]), "code": ""}
                       for e in entry["events"]],
        })
    return out


def _unset_resources(entry):
    return {resource["attribute"] for resource in entry.get("resources", [])}


def _raw_component(entry, name, component_id, keep_resources=False):
    attributes = {}
    unset = set() if keep_resources else _unset_resources(entry)
    for attribute in entry["attributes"]:
        if attribute["kind"] == "text":
            value = attribute["value"].encode(TEXT_ENCODING)
        else:
            number = attribute["value"]
            if attribute["name"] in unset:
                number = NO_PICTURE
            value = number.to_bytes(attribute["width"], "little", signed=attribute["signed"])
        attributes[attribute["name"]] = value
    component = Component(attributes, {event["section"]: [] for event in entry["events"]})
    component.set("objname", name)
    component.set("id", component_id)
    return component


def new_component(type, name):
    """A component of `type` (a type code from `component_types()`) called
    `name`, with the editor's defaults: at 0,0, id 0, no event code. Raises
    KeyError for a type the catalog doesn't have and ValueError for a name
    that isn't 1 to 14 characters."""
    entries = _component_data()[0]
    if type not in entries:
        raise KeyError("the catalog has no component type %r" % (type,))
    return _raw_component(entries[type], name, 0)


def component_resources(type):
    """Resources the editor imports when it creates a component of `type`:
    [{"attribute", "kind": "picture", "i": bytes, "is": bytes}], empty for
    all but the file browser. Add the picture to the project and set the
    attribute to its id; `new_component` leaves these attributes at 65535."""
    entries = _component_data()[0]
    if type not in entries:
        raise KeyError("the catalog has no component type %r" % (type,))
    return [{"attribute": resource["attribute"], "kind": resource["kind"],
             "i": (DATA / resource["i"]).read_bytes(),
             "is": (DATA / resource["is"]).read_bytes()}
            for resource in entries[type].get("resources", [])]


# ---- pages ------------------------------------------------------------------

def page_templates():
    """[{template, label, system, keyboard}]: "blank" first, then the editor's
    keyboard pages. `keyboard` is the number a component's `key` attribute
    takes to use that page (0 for pages that aren't keyboards)."""
    return [{"template": entry["template"], "label": entry["label"],
             "system": entry["system"], "keyboard": entry["keyboard"]}
            for entry in _page_data().values()]


def _template(template):
    entries = _page_data()
    if template not in entries:
        raise KeyError("the catalog has no page template %r" % (template,))
    return entries[template]


def template_fonts(template):
    """The fonts (`.zi` entry data) a page template needs, in the order
    `new_page(..., font_ids=)` expects their project ids. Empty for "blank"."""
    return [(DATA / font["file"]).read_bytes() for font in _template(template)["fonts"]]


def new_page(template, name, font_ids=None, width=None, height=None):
    """A new page called `name`: "blank", or one of the editor's system pages
    (see `page_templates()`); KeyError if `template` is unknown. A system
    page only works under its own name, so `name` must equal `template` for
    those (ValueError otherwise).

    `font_ids` are the project's font ids for `template_fonts(template)`, in
    that order; the page's `font` attributes are pointed at them. `width` and
    `height` resize a blank page for a display other than the catalog's.
    """
    entry = _template(template)
    if entry["system"] and name != template:
        raise ValueError("the editor only finds the %s keyboard page under that name; "
                         "it can't be called %r" % (template, name))
    page = Page.from_bytes((DATA / entry["file"]).read_bytes())
    page.name = name
    if font_ids is not None:
        if len(font_ids) != len(entry["fonts"]):
            raise ValueError("template %s needs %d font ids, got %d"
                             % (template, len(entry["fonts"]), len(font_ids)))
        mapping = {font["harvestedId"]: new for font, new in zip(entry["fonts"], font_ids)}
        for component in page.components:
            if "font" in component.attributes:
                component.set("font", mapping[component.get("font")])
    if width is not None or height is not None:
        if entry["system"]:
            raise ValueError("only a blank page can be resized")
        page.components[0].move(w=width, h=height)
    return page


def install_fonts(project, template):
    """Make sure `project` has the fonts `template` needs and return their
    ids, for `new_page(..., font_ids=)`. A font the project already holds
    (the same bytes) is reused, as the editor does; others are added with
    `project.add_font`."""
    ids = []
    for data in template_fonts(template):
        found = None
        for font in project.fonts():
            entry = project.container.find(font["entry"])
            if entry is not None and entry.data == data:
                found = font["id"]
                break
        if found is None:
            if not hasattr(project, "add_font"):
                raise NotImplementedError("this Project can't add fonts yet")
            found = project.add_font(data)
        ids.append(found)
    return ids


def new_page_for(project, template, name):
    """`new_page` for a page that is going into `project`: the fonts the
    template needs are added to the project first (or found there) and the
    page uses them. Hand the result to `project.set_pages`."""
    if not _template(template)["fonts"]:
        return new_page(template, name)
    return new_page(template, name, font_ids=install_fonts(project, template))
