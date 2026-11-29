#!/usr/bin/env python3
"""
Rebuild nextion_hmi/catalog_data/ from Nextion Editor itself.

  export NEXTION_COMPILE_HOME=~/.local/share/nextion-compile-mine
  dev/harvest_catalog.py [--sample FILE.HMI] [--work DIR] [--out DIR] [--verify]

It starts a headless editor (see nxed) on a scratch copy of the sample project
and works through the editor's own user interface:

  1. deletes the keyboard pages the sample already has (page list, Delete);
  2. adds a page (page list, Add) and saves: that page is the "blank" template;
  3. clicks every Toolbox item once, reads the Attribute pane and the Event
     tabs for each new component, saves, and reads the page back with the
     library: these are the component defaults;
  4. binds each on-screen keyboard to the first Text component (its `key`
     dropdown), accepts the "resources are automatically imported" dialog, and
     saves: the pages and fonts the editor adds are the keyboard templates;
  5. with --verify: types a marker into every text attribute and -1 into every
     number the pane lets one type into, and reports what the editor stored
     (written to WORK/verify.json; nothing in catalog_data depends on it).

The catalog is for the sample's display model; the Toolbox, the defaults and
the keyboard pages all depend on it.

It needs these agent commands of compile/NxHook.cs beyond the ones the compile
uses: get, call, mouse, key, grid, cell, cellclick, combo, and PATH@EXPR
paths. An editor environment whose agent is older rebuilds itself when the
editor is started; the script checks for the commands and stops if they are
missing.

To see what a new harvest would change without touching the catalog:

  dev/harvest_catalog.py --work /scratch/harvest --out /scratch/catalog
  diff -r /scratch/catalog nextion_hmi/catalog_data

Things learned about the editor's UI on the way (names are control Names):

  Toolbox            bargongju/colListBox1, a custom list: public `Items`
                     (each with a `Text`), `ScrollValue`, `ScrollDown()`,
                     `ScrollUp()`; rows are 24 px. A mouse click on a row adds
                     the component at 0,0 on the shown page and selects it.
  Page list          pageadmin1/colListBox1, the same control with 20 px rows;
                     a click shows the page. Add/Delete are bar1/buttonItem1
                     and bar1/buttonItem2 (Delete asks; "Yes" is MessageForm/pp1).
  Design surface     TFTEDIT0; its public list `allobjedits` has one control
                     per component in id order; a click on one selects it.
  Attribute pane     objatt2/dataGridView1: columns name, value, the editor's
                     kind code, its note, ...; objatt2/comboBox1 names the
                     selection ("t0(Text)"). Numbers are typed into the cell.
                     Everything else is edited through objatt2/comboBox2,
                     which appears on a click in the value cell: pick an item
                     for choices, or set its Text and press Enter for text.
                     Text that holds several lines opens the form inputmtxt
                     instead (textBox1, OK is button1). The pane lists only
                     the attributes that matter for the current values: a
                     video's `path` appears once `from` is "external file".
  Messages           MessageForm (text in MessageForm/textmessage, OK is pp2);
                     the imported-resources list is the form rsview_add (OK is
                     buttonX2).
"""
import argparse
import hashlib
import importlib.machinery
import importlib.util
import json
import os
import re
import shutil
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOL = HERE.parent
sys.path.insert(0, str(TOOL))

from nextion_hmi import Project  # noqa: E402
from nextion_hmi.page import COMPONENT_TYPES  # noqa: E402
from nextion_hmi.resources import font_info  # noqa: E402

DEV_DATA = Path("~/.local/share/nextion-hmi-dev").expanduser()

# What the editor doesn't say: a label and a palette group per Toolbox item.
CURATED = {
    "Text": ("Text", "display"),
    "Scrolling text": ("Scrolling text", "display"),
    "Number": ("Number", "display"),
    "Xfloat": ("Float number", "display"),
    "Button": ("Button", "input"),
    "Progress bar": ("Progress bar", "display"),
    "Picture": ("Picture", "media"),
    "Crop": ("Crop picture", "media"),
    "Hotspot": ("Hotspot", "input"),
    "TouchCap": ("Touch capture", "logic"),
    "Gauge": ("Gauge", "display"),
    "Waveform": ("Waveform", "display"),
    "Slider": ("Slider", "input"),
    "Timer": ("Timer", "logic"),
    "Variable": ("Variable", "logic"),
    "Dual-state button": ("Dual-state button", "input"),
    "Checkbox": ("Checkbox", "input"),
    "Radio": ("Radio button", "input"),
    "QRcode": ("QR code", "display"),
    "Switch": ("Switch", "input"),
    "ComboBox": ("Combo box", "input"),
    "TextSelect": ("Text select", "input"),
    "SLText": ("Sliding text", "display"),
    "DataRecord": ("Data record", "data"),
    "FileBrowser": ("File browser", "data"),
    "FileStream": ("File stream", "data"),
    "Gmov": ("Animation (Gmov)", "media"),
    "Video": ("Video", "media"),
    "Audio": ("Audio", "media"),
    "ExPicture": ("External picture", "media"),
}

KEYBOARD_LABELS = {
    "keybdA": "Keyboard: full qwerty",
    "keybdB": "Keyboard: numeric",
    "keybdC": "Keyboard: speed dial",
    "keybdAP": "Keyboard: Chinese input",
}

# The Attribute pane's kind codes. Signed numbers are 8 (16-bit, the gauge's
# up/down), 9 (32-bit), 11 and 12 (x, y); unsigned ones 1 (8-bit), 2 (16-bit),
# 13 and 14 (w, h). Found by typing -1 (see --verify). 15 is text.
SIGNED_KINDS = {8, 9, 11, 12}
UNSIGNED_KINDS = {1, 2, 13, 14}
TEXT_KIND = 15


def load_nxed():
    loader = importlib.machinery.SourceFileLoader("nxed", str(HERE / "nxed"))
    spec = importlib.util.spec_from_loader("nxed", loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


class Editor:
    def __init__(self):
        self.nxed = load_nxed()

    # ---- plumbing ------------------------------------------------------

    def ask(self, command, timeout=40):
        answer = self.nxed.ask(command, timeout)
        if answer is None:
            raise RuntimeError("the editor didn't answer %r" % command)
        return answer.rstrip("\n")

    def must(self, command, timeout=40):
        answer = self.ask(command, timeout)
        if answer.startswith(("ERROR", "PENDING")):
            raise RuntimeError("%r -> %s" % (command, answer))
        return answer

    def start(self, path):
        if self.nxed.start(str(path)) != 0:
            raise RuntimeError("the editor didn't open %s" % path)
        if self.ask("get main Name").startswith("ERROR unknown command"):
            raise RuntimeError("this editor environment's NxHook.dll lacks the harvest commands; "
                               "rebuild it from compile/NxHook.cs (nextion-compile --setup)")

    def stop(self):
        self.nxed.ask("close main", 5)
        time.sleep(2)
        self.nxed.nc.stop_wine()

    # ---- forms and messages --------------------------------------------

    def other_forms(self):
        return [line.split(" name=")[1].split()[0] for line in self.ask("forms").split("\n")
                if line.strip() and not any(x in line for x in
                                            ("TopMessage", "ListMessage", "webform", "HMIFORM.main"))]

    def messages(self):
        out = []
        if "MessageForm" in self.other_forms():
            out.append(self.ask("text MessageForm/textmessage"))
        system = self.ask("dialogs").strip()
        if system:
            out.append(system)
        return out

    def dismiss(self, button="pp2"):
        """Close the editor's message boxes; returns their texts."""
        seen = []
        for _ in range(10):
            now = self.messages()
            if not now:
                break
            seen += now
            self.ask("click MessageForm/" + button)
            time.sleep(0.6)
        return seen

    def confirm_resources(self):
        """The imported-resources dialog: its lines, or None if it isn't open."""
        if "rsview_add" not in self.other_forms():
            return None
        dump = self.ask("dump")
        part = dump[dump.index("rsview_add name=rsview_add"):].split("\nmain name=")[0]
        lines = [text for name, text in re.findall(r"Label name=(\S+) text=(.*?) visible=", part)
                 if name != "label1"]
        self.must("click rsview_add/buttonX2")
        time.sleep(1.5)
        return lines

    # ---- pages, toolbox, selection -------------------------------------

    def pages(self):
        return [line.split("Text=")[1].split(";")[0]
                for line in self.must("get pageadmin1/colListBox1 Items").split("\n") if "Text=" in line]

    def show_page(self, name):
        index = self.pages().index(name)
        self.must("mouse pageadmin1/colListBox1 click 60 %d" % (index * 20 + 10))
        time.sleep(1.5)
        if self.selected() != "%s(Page)" % name:
            raise RuntimeError("couldn't show page %s (selection is %s)" % (name, self.selected()))

    def add_page(self):
        before = self.pages()
        self.must("click pageadmin1/bar1/buttonItem1")
        time.sleep(1.2)
        new = [name for name in self.pages() if name not in before]
        if len(new) != 1:
            raise RuntimeError("adding a page gave %r" % new)
        return new[0]

    def delete_page(self, name):
        self.show_page(name)
        self.ask("click pageadmin1/bar1/buttonItem2", 10)  # opens a modal question
        time.sleep(1.0)
        asked = self.messages()
        if not asked or "Confirm deletion" not in asked[0]:
            raise RuntimeError("deleting page %s: %r" % (name, asked))
        self.must("click MessageForm/pp1")
        time.sleep(1.5)
        if name in self.pages():
            raise RuntimeError("page %s is still there" % name)

    def toolbox(self):
        return [re.search(r"Text=(.*?); obj=", line).group(1)
                for line in self.must("get bargongju/colListBox1 Items").split("\n") if "Text=" in line]

    def click_tool(self, index):
        for _ in range(100):
            scroll = int(self.must("get bargongju/colListBox1 ScrollValue").split()[0])
            y = index * 24 + 12 - scroll
            if y < 0:
                self.must("call bargongju/colListBox1 ScrollUp")
            elif y > 280:
                self.must("call bargongju/colListBox1 ScrollDown")
            else:
                break
        self.must("mouse bargongju/colListBox1 click 60 %d" % y)
        time.sleep(0.8)

    def selected(self):
        return self.ask("text objatt2/comboBox1")

    def select(self, component_id):
        self.must("mouse TFTEDIT0@allobjedits[%d] click 3 3" % component_id)
        time.sleep(0.8)
        return self.selected()

    def save(self):
        self.must("click main/tsave")
        time.sleep(1.2)
        left = self.dismiss()
        if left:
            raise RuntimeError("saving: %r" % left)

    # ---- attribute pane ------------------------------------------------

    def grid(self):
        rows = []
        for line in self.must("grid objatt2/dataGridView1").split("\n"):
            if not line.strip():
                continue
            cells = line.split("\t")
            clean = [re.sub(r"( \(ro\))? <[^<>]*> fg=\w+$", "", cell) for cell in cells[1:]]
            rows.append({"name": clean[0], "shown": clean[1], "kind": int(clean[2]), "note": clean[3],
                         "readOnly": " (ro) <" in cells[2],
                         "runtime": cells[2].endswith("fg=Green")})
        return rows

    def row_of(self, attribute):
        for index, row in enumerate(self.grid()):
            if row["name"] == attribute:
                return index
        raise KeyError(attribute)

    def shown(self, attribute):
        return self.grid()[self.row_of(attribute)]["shown"]

    def open_cell(self, attribute):
        self.must("cellclick objatt2/dataGridView1 %d 1" % self.row_of(attribute))
        time.sleep(0.6)

    def choices(self, attribute):
        self.open_cell(attribute)
        return [re.sub(r"^\d+: (.*?)\s+<String>$", r"\1", line)
                for line in self.must("get objatt2/comboBox2 Items").split("\n")]

    def choose(self, attribute, index):
        self.open_cell(attribute)
        self.must("combo objatt2/comboBox2 %d" % index)
        time.sleep(1.0)

    def type_text(self, attribute, text):
        self.open_cell(attribute)
        if "inputmtxt" in self.other_forms():  # the editor's box for text with several lines
            self.must("set inputmtxt/textBox1 Text " + text)
            self.must("click inputmtxt/button1")
        else:
            self.must("set objatt2/comboBox2 Text " + text)
            self.must("key objatt2/comboBox2 13")
        time.sleep(0.6)

    def type_number(self, attribute, text):
        """Type into a number cell; returns the pane's value afterwards."""
        self.ask("cell objatt2/dataGridView1 %d 1 %s" % (self.row_of(attribute), text), 12)
        time.sleep(0.3)
        refused = self.dismiss()
        return self.shown(attribute), refused

    def event_tabs(self):
        return [re.match(r"\d+: (.*?)\(\d+\)\s+<SuperTabItem>", line).group(1)
                for line in self.must("get objatt1/tabControl1 Tabs").split("\n")
                if re.match(r"\d+: .*\(\d+\)\s+<SuperTabItem>", line)]


# ---- turning what was read into catalog data --------------------------------

def resource_records(project):
    """main.HMI records as (kind, system flag, entry name). The flag (the last
    byte of the kind field) is 1 on resources the editor imported by itself."""
    data = project.container.find("main.HMI").data
    return [(data[i:i + 7].rstrip(b"\0").decode("latin-1"), data[i + 7],
             data[i + 8:i + 16].rstrip(b"\0").decode("latin-1"))
            for i in range(0x60, len(data), 16)]


def attribute_json(component, name, pane):
    raw = component.attributes[name]
    row = pane.get(name)
    # The library's rules decide; the pane, where it shows the attribute, must agree.
    is_text = component.is_text(name)
    if row is not None and (row["kind"] == TEXT_KIND) != is_text:
        raise RuntimeError("%s.%s: the pane's kind %d disagrees with Component.is_text"
                           % (component.name, name, row["kind"]))
    editor = None if row is None else {
        "kind": row["kind"], "note": row["note"], "readOnly": row["readOnly"], "runtime": row["runtime"]}
    if is_text:
        return {"name": name, "kind": "text", "value": raw.decode("latin-1"), "editor": editor}
    if len(raw) not in (1, 2, 4):
        raise RuntimeError("%s.%s: %d-byte value that isn't text" % (component.name, name, len(raw)))
    signed = component.is_signed(name)
    if row is not None and row["kind"] in SIGNED_KINDS | UNSIGNED_KINDS \
            and (row["kind"] in SIGNED_KINDS) != signed:
        raise RuntimeError("%s.%s: the pane's kind %d disagrees with Component.is_signed"
                           % (component.name, name, row["kind"]))
    return {"name": name, "kind": "int", "width": len(raw), "signed": signed,
            "value": int.from_bytes(raw, "little", signed=signed), "editor": editor}


def component_json(component, tool, seen):
    pane = {row["name"]: row for row in seen["grid"]}
    missing = [name for name in pane if name not in component.attributes]
    if missing:
        raise RuntimeError("%s: the pane shows %r, the file doesn't have them" % (tool, missing))
    if len(seen["events"]) != len(component.events):
        raise RuntimeError("%s: %d event tabs, %d event sections"
                           % (tool, len(seen["events"]), len(component.events)))
    label, group = CURATED.get(tool, (tool, "other"))
    return {
        "type": component.type,
        "editorName": tool,
        "label": label,
        "group": group,
        "visual": "x" in component.attributes,
        "prefix": re.sub(r"\d+$", "", component.name),
        "attributes": [attribute_json(component, name, pane) for name in component.attributes],
        "events": [{"section": section, "label": tab}
                   for section, tab in zip(component.events, seen["events"])],
        "messages": seen["messages"],
        "harvested": {"name": component.name, "id": component.id,
                      "sha256": hashlib.sha256(component.to_bytes()).hexdigest()},
    }


def harvest(args):
    work = Path(args.work).expanduser()
    out = Path(args.out).expanduser()
    work.mkdir(parents=True, exist_ok=True)
    scratch = work / "harvest.HMI"
    scratch.unlink(missing_ok=True)
    shutil.copyfile(Path(args.sample).expanduser(), scratch)
    os.chmod(scratch, 0o644)

    sample = Project.load(scratch)
    old_system_pages = [page.name for page in sample.pages.values() if page.unknown17]
    width, height = sample.page(0).components[0].get("w"), sample.page(0).components[0].get("h")

    editor = Editor()
    editor.start(scratch)
    try:
        model = editor.ask("text labelItem1")
        version = editor.ask("text labelX1")
        for name in old_system_pages:
            print("deleting the sample's system page %s" % name, flush=True)
            editor.delete_page(name)

        # ---- blank page ----
        page_name = editor.add_page()
        editor.save()
        blank = Project.load(scratch).page(page_name)
        if len(blank.components) != 1:
            raise RuntimeError("the new page isn't empty")
        blank_bytes = blank.to_bytes()
        page_pane = editor.grid()
        page_tabs = editor.event_tabs()

        # ---- one of every Toolbox item ----
        tools = editor.toolbox()
        seen = []
        for index, tool in enumerate(tools):
            editor.click_tool(index)
            messages = editor.dismiss()
            selection = editor.selected()
            match = re.fullmatch(r"(\w+)\((.*)\)", selection)
            if not match or match.group(2) != tool:
                raise RuntimeError("clicking %s selected %r" % (tool, selection))
            seen.append({"tool": tool, "name": match.group(1), "messages": messages,
                         "grid": editor.grid(), "events": editor.event_tabs()})
            print("%-18s -> %s %s" % (tool, match.group(1), messages or ""), flush=True)
        editor.save()
        project = Project.load(scratch)
        page = project.page(page_name)
        if [c.name for c in page.components[1:]] != [s["name"] for s in seen]:
            raise RuntimeError("the saved page doesn't hold the components in Toolbox order")
        components = [component_json(component, s["tool"], s)
                      for component, s in zip(page.components[1:], seen)]
        for entry in components:
            if entry["type"] not in COMPONENT_TYPES:
                print("NOTE: type %d (%s) is missing from page.COMPONENT_TYPES"
                      % (entry["type"], entry["editorName"]))
        pictures_by_system = [(kind, name) for kind, flag, name in resource_records(project)
                              if flag and kind == "i"]
        picture_ids = {name: i for i, name in
                       enumerate(n for kind, flag, n in resource_records(project) if kind == "i")}

        # Pictures a component brought with it (the file browser's two icons).
        picture_files = {}
        for entry in components:
            needs = []
            for attribute in entry["attributes"]:
                if attribute["editor"] and attribute["editor"]["kind"] == 34 and attribute["value"] != 0xFFFF:
                    names = [name for name, pid in picture_ids.items() if pid == attribute["value"]]
                    if not names or ("i", names[0]) not in pictures_by_system:
                        raise RuntimeError("%s.%s points at a picture the editor didn't import"
                                           % (entry["editorName"], attribute["name"]))
                    i_data = project.container.find(names[0]).data
                    is_data = project.container.find(names[0] + "s").data
                    stem = "%s-%s" % (entry["editorName"].lower(), attribute["name"])
                    picture_files[stem + ".i"] = i_data
                    picture_files[stem + ".is"] = is_data
                    needs.append({"attribute": attribute["name"], "kind": "picture",
                                  "harvestedId": attribute["value"],
                                  "i": "pictures/%s.i" % stem, "is": "pictures/%s.is" % stem})
            entry["resources"] = needs

        # ---- keyboards ----
        text = next(s for s in seen if s["tool"] == "Text")
        text_id = page.component(text["name"]).id
        editor.select(text_id)
        offered = editor.choices("key")
        editor.choose("vscope", 1)  # the editor refuses to bind a keyboard to a local component
        if editor.shown("vscope") != "global":
            raise RuntimeError("couldn't make %s global" % text["name"])
        keyboards = []
        font_files = {}
        for index, offer in enumerate(offered):
            if offer == "None":
                continue
            before = set(Project.load(scratch).pages)
            editor.choose("key", index)
            refused = editor.dismiss()
            imported = editor.confirm_resources() or []
            refused += editor.dismiss()
            if refused or editor.shown("key") != offer:
                raise RuntimeError("binding %r: %r" % (offer, refused))
            editor.save()
            project = Project.load(scratch)
            new = [name for name in project.pages if name not in before]
            if len(new) != 1:
                raise RuntimeError("binding %r added pages %r" % (offer, new))
            keyboard = project.pages[new[0]]
            key = project.page(page_name).component(text["name"]).get("key")
            if keyboard.unknown17 != key:
                raise RuntimeError("%s: key %d but page marker %d" % (offer, key, keyboard.unknown17))
            # Font ids are positions among main.HMI's font records.
            fonts = [(name, flag) for kind, flag, name in resource_records(project) if kind == "zi"]
            used = sorted({c.get("font") for c in keyboard.components if "font" in c.attributes})
            needs = []
            for font_id in used:
                entry_name, flag = fonts[font_id]
                if not flag:
                    raise RuntimeError("%s uses font %d, which the editor didn't import" % (offer, font_id))
                data = project.container.find(entry_name).data
                info = font_info(data)
                try:  # font_info reads Latin-1; the editor writes names as UTF-8
                    info["name"] = info["name"].encode("latin-1").decode("utf-8")
                except UnicodeError:
                    pass
                file_name = "%s-%s-%s.zi" % (re.sub(r"[^A-Za-z0-9]", "", info["name"]) or "font",
                                             info["encoding"],
                                          hashlib.sha256(data).hexdigest()[:8])
                font_files[file_name] = data
                needs.append({"harvestedId": font_id, "file": "fonts/" + file_name,
                              "name": info["name"], "encoding": info["encoding"],
                              "height": info["height"]})
            keyboards.append({"template": keyboard.name, "label": KEYBOARD_LABELS.get(keyboard.name, offer),
                              "editorName": offer, "system": True, "keyboard": key,
                              "file": "pages/%s.pa" % keyboard.name, "fonts": needs,
                              "imported": imported, "bytes": keyboard.to_bytes()})
            print("%-28s -> page %s, key %d, %d components, fonts %r, imported %r"
                  % (offer, keyboard.name, key, len(keyboard.components), used, imported), flush=True)

        # ---- write ----
        for folder in ("pages", "fonts", "pictures"):
            shutil.rmtree(out / folder, ignore_errors=True)
            (out / folder).mkdir(parents=True)
        source = {"editor": version.replace("Ver:", "").strip(),
                  "model": re.sub(r"^Model:(\S+).*$", r"\1", model.strip()),
                  "modelId": sample.model_id, "width": width, "height": height}
        (out / "components.json").write_text(json.dumps(
            {"source": source, "components": components}, indent=1, ensure_ascii=True) + "\n")
        pages = [{"template": "blank", "label": "Blank page", "system": False, "keyboard": 0,
                  "file": "pages/blank.pa", "fonts": [],
                  "editor": {"attributes": page_pane, "events": page_tabs}}]
        (out / "pages" / "blank.pa").write_bytes(blank_bytes)
        for keyboard in keyboards:
            (out / keyboard["file"]).write_bytes(keyboard.pop("bytes"))
            pages.append(keyboard)
        for entry in pages:
            entry["sha256"] = hashlib.sha256((out / entry["file"]).read_bytes()).hexdigest()
        (out / "pages.json").write_text(json.dumps(
            {"source": source, "pages": pages}, indent=1, ensure_ascii=True) + "\n")
        for name, data in font_files.items():
            (out / "fonts" / name).write_bytes(data)
        for name, data in picture_files.items():
            (out / "pictures" / name).write_bytes(data)
        print("wrote %d component types, %d page templates, %d fonts, %d picture files to %s"
              % (len(components), len(pages), len(font_files), len(picture_files), out))

        if args.verify:
            verify(editor, scratch, page_name, components, work)
    finally:
        editor.stop()


def verify(editor, scratch, page_name, components, work):
    """Type into the pane and see what the editor stores."""
    report = {"text": [], "numbers": []}
    marker = "Zq7"
    typed = []
    for entry in components:
        component_id = entry["harvested"]["id"]
        editor.select(component_id)
        if entry["editorName"] == "Variable":
            editor.choose("sta", 1)  # String: shows txt
        if entry["editorName"] in ("Video", "Audio"):
            editor.choose("from", 1)  # external file: shows path
        pane = {row["name"]: row for row in editor.grid()}
        for name, row in pane.items():
            if name in ("id", "type", "objname", "x", "y", "w", "h"):
                continue
            if row["kind"] == TEXT_KIND:
                try:
                    editor.type_text(name, marker)
                    refused = editor.dismiss()
                    typed.append((entry, name, editor.shown(name), refused))
                except (RuntimeError, KeyError) as e:
                    typed.append((entry, name, None, [str(e)]))
            elif not row["readOnly"]:
                try:
                    before = row["shown"]
                    after, refused = editor.type_number(name, "-1")
                    report["numbers"].append({
                        "component": entry["editorName"], "attribute": name, "kind": row["kind"],
                        "before": before, "afterTypingMinus1": after, "message": refused})
                    if after != before:
                        editor.type_number(name, before)
                except (RuntimeError, KeyError) as e:
                    report["numbers"].append({"component": entry["editorName"], "attribute": name,
                                              "kind": row["kind"], "error": str(e)})
        print("verified %s" % entry["editorName"], flush=True)
    editor.save()
    page = Project.load(scratch).page(page_name)
    for entry, name, shown, refused in typed:
        stored = page.components[entry["harvested"]["id"]].attributes[name]
        report["text"].append({"component": entry["editorName"], "attribute": name, "typed": marker,
                               "paneShows": shown, "stored": stored.decode("latin-1"),
                               "message": refused, "ok": stored == marker.encode()})
    (work / "verify.json").write_text(json.dumps(report, indent=1) + "\n")
    bad = [r for r in report["text"] if not r["ok"]]
    print("text attributes typed: %d, stored as typed: %d" % (len(report["text"]), len(report["text"]) - len(bad)))
    for r in bad:
        print("  not stored as typed: %(component)s.%(attribute)s -> %(stored)r %(message)r" % r)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--sample", default=str(DEV_DATA / "samples" / "total.HMI"),
                        help="project whose display model the catalog is for (only read)")
    parser.add_argument("--work", default=str(DEV_DATA / "scratch" / "catalog-harvest"),
                        help="scratch folder for the copy the editor works on")
    parser.add_argument("--out", default=str(TOOL / "nextion_hmi" / "catalog_data"))
    parser.add_argument("--verify", action="store_true",
                        help="also type into text and number attributes and report what is stored")
    args = parser.parse_args()
    harvest(args)
    return 0


if __name__ == "__main__":
    sys.exit(main())
