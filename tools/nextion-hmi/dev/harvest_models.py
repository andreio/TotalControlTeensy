#!/usr/bin/env python3
"""
Rebuild nextion_hmi/catalog_data/models.json and catalog_data/new/ from
Nextion Editor itself: every display model its New-project dialog offers, the
display directions, the character encodings, and the project it creates.

  export NEXTION_COMPILE_HOME=~/.local/share/nextion-compile-mine
  dev/harvest_models.py [--work DIR] [--out DIR] [--quick] [--keep]
  dev/harvest_models.py --tables [--work DIR] [--out DIR]     (encodings.json only)

It starts a headless editor (see nxed) on a scratch copy of a sample project
and works through the editor's own user interface:

  1. File > New, a file name in the Save dialog: the form `appset` opens (the
     same form as the toolbar's Device button). Its controls are read: the
     series tiles, the model tiles of every series (part number, size,
     resolution, flash, RAM, frequency), the direction tiles and the encoding
     list, and what is preselected.
  2. For every model and every direction it creates a project (series tile,
     model tile, direction tile, OK) and reads the file back with the library:
     the series byte, the model id, the direction byte, the encoding byte, the
     size of the page, and whether anything else differs from the first
     project made (the page apart from its size and the encoding byte of its
     header, Program.s, the rest of main.HMI, the entries, the bytes between
     the tables).
  3. For every encoding it creates a project of the first model: the encoding
     byte. A few more with other models check that the choices are independent.
  4. With the two "Ignore ... resources at compile time" boxes ticked (the
     only ones of the Project tab the dialog enables for a new project).

With --tables it harvests catalog_data/encodings.json instead: what the editor
writes for every character when it rewrites a project's code into another
encoding. A utf-8 project whose Program.s holds every character of the Basic
Multilingual Plane (U+0080 to U+FFFF, 63354 of them, 40 to a comment line, each
followed by "~|") is opened, its encoding changed in the Device dialog (the
toolbar's Device button, main/gongju3/buttonItem31; File > Open is
main/bar5/buttonItem1/buttonItem8), saved and read back, once per encoding.
The editor does not only use the encoding's own table: for most encodings it
puts a look-alike for a character the encoding lacks ("z" for "\u017e"), and
some of its tables are Windows' (its gb2312 is code page 936). So the result
keeps, per encoding, the Python codec closest to the editor and every
character for which the editor wrote something else (a few hundred each, more
for the East Asian ones), as runs.

Nothing is guessed: a model, direction or encoding is in the result only with
the bytes the editor wrote for it. The script stops if a created project
differs from the reference in a way the result has no place for.

It writes OUT/models.json and OUT/new/ (Program.s and page0.pa of a new
project) and WORK/harvest.json (per created file: its choices, the SHA-256 of
the whole file, its main.HMI). --keep leaves every created file in WORK/made
(7 MB each); otherwise only one per series and direction stays, for
comparisons. --quick creates one project per series plus the directions and
encodings of the first model, to try the script (never use its output).

To see what a new harvest would change without touching the catalog:

  dev/harvest_models.py --work /scratch/models --out /scratch/models/out
  diff -r /scratch/models/out/models.json nextion_hmi/catalog_data/models.json

Things learned about the dialog (names are control Names, editor 1.68.2):

  File > New         main/bar5/buttonItem1/buttonItem9 (the toolbar's New is a
                     buttonItem3, a Name other panels also use). It opens a
                     system Save dialog; `dialogfile` answers it. The project
                     file is written when the dialog's OK is pressed.
  Series             appset/metroTileItem<N>: N is the byte the series gets in
                     main.HMI (0 Basic, 100 Discovery, 1 Enhanced, 3
                     Intelligent, 6 Edge); TitleText is its name. The chosen
                     one has TileColor Orange.
  Models             the items of appset/itemPanel2 (Items[0].SubItems[i]) have
                     no Name: TitleText is the part number, Text the rest
                     ("inch:4.3(480X272) Flash:128M RAM:524288B Frequency:200M"
                     inside markup). `clickn appset/itemPanel2 i` chooses one.
  Direction          appset/itemshow0 .. itemshow3 (0, 90, 180, 270). None is
                     preselected for a new project; OK without one answers
                     "Please choose the display direction of device".
  Encoding           appset/comboBox2; iso-8859-1 is preselected.
  Project tab        for a new project only checkBox3 ("Ignore image resources
                     at compile time") and checkBox4 ("Ignore library resources
                     at compile time") are enabled.
  OK / Cancel        appset/buttonX2, appset/buttonX1.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOL = HERE.parent
sys.path.insert(0, str(TOOL))
sys.path.insert(0, str(HERE))

from harvest_catalog import DEV_DATA, Editor  # noqa: E402
from nextion_hmi import Project  # noqa: E402
from nextion_hmi.container import Container  # noqa: E402

NEW_ITEM = "main/bar5/buttonItem1/buttonItem9"
OPEN_ITEM = "main/bar5/buttonItem1/buttonItem8"
DEVICE_ITEM = "main/gongju3/buttonItem31"
DIRECTIONS = (0, 90, 180, 270)
# What the editor doesn't say: a line about each series, for people choosing one.
# The memory and speed are what the dialog shows; the rest is the maker's description.
SERIES_NOTES = {
    "Basic": "T series, the entry level: little memory and the slowest processor.",
    "Discovery": "F series: the memory of the Basic series with a faster processor.",
    "Enhanced": "K series: more flash than Basic and, from 3.5 inches up, more RAM and speed; adds a clock, EEPROM and GPIO pins.",
    "Intelligent": "P series: far more memory and speed than Basic, Discovery and Enhanced; has audio, video, animation and transparency.",
    "Edge": "E series: 480 \u00d7 480 and 480 \u00d7 800 panels with the memory and speed of the Intelligent series.",
}
# main.HMI bytes a new project's choices decide; every other header byte must
# be the same in every project the dialog creates.
SERIES_AT, DIRECTION_AT, ENCODING_AT, MODEL_AT = 0x0B, 0x0C, 0x0D, 0x10
LIBRARY_FLAG_AT, PICTURE_FLAG_AT = 0x26, 0x27
VARIABLE = set(range(0, 4)) | {SERIES_AT, DIRECTION_AT, ENCODING_AT} | set(range(MODEL_AT, MODEL_AT + 4))


def win_path(path):
    return "Z:" + str(path).replace("/", "\\")


class Dialog:
    """The editor's New-project flow."""

    def __init__(self, editor):
        self.editor = editor

    def ask(self, command, timeout=40):
        return self.editor.ask(command, timeout)

    def value(self, path, expression):
        answer = self.editor.must("get %s %s" % (path, expression))
        return re.sub(r"\s+<[^<>]*>\s*$", "", answer)

    def title(self):
        for line in self.ask("forms").split("\n"):
            if line.startswith("HMIFORM.main "):
                return line.split(" text=", 1)[1]
        return ""

    def wait(self, what, check, timeout=30):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if check():
                return
            time.sleep(0.15)
        raise RuntimeError("timed out waiting for %s (forms: %r, messages: %r)"
                           % (what, self.editor.other_forms(), self.editor.messages()))

    def open(self, path):
        """File > New with `path` as the project file: leaves the dialog open."""
        path.unlink(missing_ok=True)
        self.editor.must("clickasync " + NEW_ITEM)

        def save_dialog():
            if "MessageForm" in self.editor.other_forms():
                # "Do you want to save the changes?": No.
                self.ask("click MessageForm/pp1")
            return "File name:" in self.ask("dialogs")
        self.wait("the Save dialog", save_dialog)
        self.editor.must("dialogfile " + win_path(path))
        self.wait("the New dialog", lambda: "appset" in self.editor.other_forms())
        time.sleep(0.3)

    def series(self):
        """[(code, name)] in the dialog's order."""
        dump = self.ask("dump")
        part = dump[dump.index("appset name=appset"):].split("\nmain name=")[0]
        codes = [int(n) for n in re.findall(r"MetroTileItem name=metroTileItem(\d+) ", part)]
        codes = list(dict.fromkeys(codes))
        return [(code, self.value("appset/metroTileItem%d" % code, "TitleText")) for code in codes]

    def models(self, series_code):
        """The model tiles of one series, as the dialog words them."""
        self.editor.must("click appset/metroTileItem%d" % series_code)
        time.sleep(0.5)
        count = int(self.value("appset/itemPanel2", "Items[0].SubItems.Count"))
        out = []
        for index in range(count):
            item = "Items[0].SubItems[%d]" % index
            out.append({"index": index,
                        "name": self.value("appset/itemPanel2", item + ".TitleText"),
                        "text": re.sub(r"<[^<>]*>", "", self.value("appset/itemPanel2", item + ".Text")).strip()})
        return out

    def directions(self):
        out = []
        for index in range(8):
            answer = self.ask("get appset/itemshow%d Text" % index)
            if answer.startswith("ERROR"):
                break
            out.append(int(re.sub(r"<[^<>]*>", "", answer).split()[0]))
        return out

    def encodings(self):
        names = [re.sub(r"^\d+: (.*?)\s+<String>$", r"\1", line)
                 for line in self.editor.must("get appset/comboBox2 Items").split("\n") if line.strip()]
        return names, int(self.value("appset/comboBox2", "SelectedIndex"))

    def project_tab(self):
        out = {}
        for name in ("checkBox1", "checkBox2", "checkBox3", "checkBox4", "textBox1", "textBox2", "buttonX3"):
            out[name] = {"text": self.ask("text appset/" + name),
                         "enabled": self.value("appset/" + name, "Enabled") == "True"}
        return out

    def choose(self, series=None, model=None, direction=None, encoding=None, boxes=()):
        if series is not None:
            self.editor.must("click appset/metroTileItem%d" % series)
            time.sleep(0.35)
        if model is not None:
            self.editor.must("clickn appset/itemPanel2 %d" % model)
            time.sleep(0.2)
        if direction is not None:
            self.editor.must("click appset/itemshow%d" % direction)
            time.sleep(0.2)
        if encoding is not None:
            self.editor.must("combo appset/comboBox2 %d" % encoding)
            time.sleep(0.2)
        for box in boxes:
            self.editor.must("set appset/%s Checked True" % box)

    def confirm(self, path):
        """OK: the editor writes the project and opens it. Returns the
        messages it showed on the way."""
        self.ask("click appset/buttonX2", 10)
        messages = []

        def opened():
            forms = self.editor.other_forms()
            if "MessageForm" in forms:
                messages.append(self.ask("text MessageForm/textmessage"))
                self.ask("click MessageForm/pp2")
                return False
            return "appset" not in forms and path.name in self.title()
        self.wait("the new project to open", opened)
        time.sleep(0.4)
        return messages

    def create(self, path, **choices):
        self.open(path)
        self.choose(**choices)
        return self.confirm(path)

    # ---- the same dialog on an existing project ----

    def open_project(self, path):
        """File > Open: the project replaces the one that was open."""
        self.editor.must("clickasync " + OPEN_ITEM)

        def open_dialog():
            if "MessageForm" in self.editor.other_forms():
                self.ask("click MessageForm/pp1")      # "Do you want to save the changes?": No
            return "File name:" in self.ask("dialogs")
        self.wait("the Open dialog", open_dialog)
        self.editor.must("dialogfile " + win_path(path))
        self.wait("the project to open", lambda: path.name in self.title(), 60)
        time.sleep(2.5)                                # let the editor finish loading its panels

    def change(self, path, settle=3, **choices):
        """The toolbar's Device button, the choices, OK, Save. Returns the
        messages the editor showed."""
        self.editor.must("clickasync " + DEVICE_ITEM)
        self.wait("the Device dialog", lambda: "appset" in self.editor.other_forms())
        time.sleep(0.3)
        self.choose(**choices)
        messages = self.confirm(path)
        time.sleep(settle)                             # fonts and code are rewritten after OK
        if self.value("main/tsave", "Enabled") == "True":
            self.editor.save()
        time.sleep(1)
        return messages


def read_created(path):
    """What a created project holds, for comparison."""
    raw = path.read_bytes()
    container = Container.from_bytes(raw)
    project = Project(Container.from_bytes(raw))
    if len(project.pages) != 1:
        raise RuntimeError("%s: %d pages" % (path, len(project.pages)))
    main = container.find("main.HMI").data
    page = next(iter(project.pages.values()))
    own = page.components[0]
    width, height = own.get("w"), own.get("h")
    if (own.get("endx"), own.get("endy"), own.get("x"), own.get("y")) != (width - 1, height - 1, 0, 0):
        raise RuntimeError("%s: the page's end doesn't follow from its size" % path)
    # The page without what the choices decide: its size, and the encoding
    # its header names (byte 0x2b; see project.py).
    normal = Project(Container.from_bytes(raw)).page(0)
    normal.components[0].move(w=2, h=2)
    normal.reserved = normal.reserved[:3] + b"\0" + normal.reserved[4:]
    header = bytearray(raw[:container.data_start])
    table_size = 4 + len(container.entries) * 28 + 4
    header[:table_size] = bytes(table_size)
    header[0x80000:0x80000 + table_size] = bytes(table_size)
    return {
        "raw": raw,
        "main": main,
        "series": main[SERIES_AT],
        "direction": main[DIRECTION_AT],
        "encoding": main[ENCODING_AT],
        "modelId": struct.unpack_from("<I", main, MODEL_AT)[0],
        "width": width, "height": height,
        "page": project.container.find(next(iter(project.pages))).data,
        "pageNormal": normal.to_bytes(),
        "pageName": page.name,
        "pageEncoding": page.reserved[3],
        "program": container.find("Program.s").data,
        "entries": [(e.name, e.deleted, e.pad.hex()) for e in container.entries],
        "dataStart": container.data_start,
        "between": hashlib.sha256(bytes(header)).hexdigest(),
        "tablesAgree": raw[:table_size] == raw[0x80000:0x80000 + table_size],
    }


def parse_model_text(text):
    """("4.3", 480, 272, "128M", 524288, "200M") from the tile's words."""
    match = re.fullmatch(r"inch:([\d.]+)\((\d+)X(\d+)\)\s+Flash:(\S+)\s+RAM:(\d+)B\s+Frequency:(\S+)", text)
    if not match:
        raise RuntimeError("a model tile says %r, which this script can't read" % text)
    inch, width, height, flash, ram, frequency = match.groups()
    return inch, int(width), int(height), flash, int(ram), frequency


def harvest(args):
    work = Path(args.work).expanduser()
    out = Path(args.out).expanduser()
    made = work / "made"
    shutil.rmtree(made, ignore_errors=True)
    made.mkdir(parents=True)
    start = work / "start.HMI"
    start.unlink(missing_ok=True)
    shutil.copyfile(Path(args.sample).expanduser(), start)
    os.chmod(start, 0o644)

    editor = Editor()
    editor.start(start)
    dialog = Dialog(editor)
    log = []          # one record per created project
    try:
        version = editor.ask("text labelX1").replace("Ver:", "").strip()

        # ---- what the dialog offers ----
        first_path = made / "probe.HMI"
        dialog.open(first_path)
        series = dialog.series()
        preselected = [code for code, _ in series
                       if dialog.value("appset/metroTileItem%d" % code, "TileColor") == "Orange"]
        directions = dialog.directions()
        encodings, default_encoding = dialog.encodings()
        project_tab = dialog.project_tab()
        offered = {code: dialog.models(code) for code, _ in series}
        if directions != list(DIRECTIONS):
            raise RuntimeError("the dialog offers the directions %r" % directions)
        print("editor %s: %d series, %d models, %d encodings (default %s)"
              % (version, len(series), sum(map(len, offered.values())), len(encodings),
                 encodings[default_encoding]), flush=True)
        # Leave this dialog by creating the reference project: first series, first model.
        dialog.editor.must("click appset/buttonX1")
        dialog.wait("the dialog to close", lambda: "appset" not in editor.other_forms())

        def create(tag, series_code, model_index, direction_index, encoding_index=None, boxes=(), keep=False):
            path = made / (tag + ".HMI")
            messages = dialog.create(path, series=series_code, model=model_index,
                                     direction=direction_index, encoding=encoding_index, boxes=boxes)
            if messages:
                raise RuntimeError("%s: the editor said %r" % (tag, messages))
            got = read_created(path)
            record = {"tag": tag, "series": series_code, "model": model_index,
                      "direction": direction_index, "encodingIndex": encoding_index, "boxes": list(boxes),
                      "sha256": hashlib.sha256(got["raw"]).hexdigest(), "main": got["main"].hex(),
                      "entries": got["entries"]}
            log.append(record)
            if not (keep or args.keep):
                # The editor still has the file open; it is deleted when the next one is.
                record["deleteLater"] = str(path)
            return got

        def tidy():
            for record in log[:-1]:
                path = record.pop("deleteLater", None)
                if path:
                    Path(path).unlink(missing_ok=True)

        first_series = series[0][0]
        reference = create("reference", first_series, 0, 0, keep=True)

        def same_but_choices(got, tag):
            """Everything a choice doesn't decide must equal the reference."""
            problems = []
            differing = [i for i in range(len(reference["main"])) if got["main"][i] != reference["main"][i]]
            extra = [hex(i) for i in differing if i not in VARIABLE]
            if len(got["main"]) != len(reference["main"]) or extra:
                problems.append("main.HMI differs at %s" % extra)
            for key in ("pageNormal", "program", "pageName", "dataStart", "between", "tablesAgree"):
                if got[key] != reference[key]:
                    problems.append("%s differs" % key)
            if [e[:2] for e in got["entries"]] != [e[:2] for e in reference["entries"]]:
                problems.append("entries %r" % (got["entries"],))
            if got["pageEncoding"] != got["encoding"]:
                problems.append("the page header names encoding %d, main.HMI %d"
                                % (got["pageEncoding"], got["encoding"]))
            if problems:
                raise RuntimeError("%s is not the reference project with other choices: %s"
                                   % (tag, "; ".join(problems)))

        # ---- every model, every direction ----
        result_series = []
        pads = set()
        for code, name in series:
            models = []
            for model in offered[code]:
                inch, width, height, flash, ram, frequency = parse_model_text(model["text"])
                entry = {"name": model["name"], "inch": inch, "width": width, "height": height,
                         "flash": flash, "ram": ram, "frequency": frequency}
                wanted = range(4) if not args.quick or (model["index"] == 0 and code == first_series) else (0,)
                if args.quick and model["index"] > 0:
                    continue
                for direction in wanted:
                    tag = "%s-%d" % (model["name"], DIRECTIONS[direction])
                    got = create(tag, code, model["index"], direction,
                                 keep=model["index"] == 0)
                    tidy()
                    same_but_choices(got, tag)
                    pads.add(tuple(e[2] for e in got["entries"]))
                    sideways = direction % 2 == 1
                    expect = (height, width) if sideways else (width, height)
                    if (got["width"], got["height"]) != expect:
                        raise RuntimeError("%s: the page is %dx%d, the dialog says %dx%d"
                                           % (tag, got["width"], got["height"], width, height))
                    if got["series"] != code or got["direction"] != direction \
                            or got["encoding"] != reference["encoding"]:
                        raise RuntimeError("%s: series %d direction %d encoding %d in main.HMI"
                                           % (tag, got["series"], got["direction"], got["encoding"]))
                    if entry.setdefault("id", got["modelId"]) != got["modelId"]:
                        raise RuntimeError("%s: the model id changes with the direction" % tag)
                models.append(entry)
                print("%-10s %-16s id 0x%08x  %s\" %dx%d" % (name, entry["name"], entry["id"], inch, width, height),
                      flush=True)
            result_series.append({"code": code, "name": name, "note": SERIES_NOTES.get(name, ""),
                                  "models": models})
        ids = [m["id"] for s in result_series for m in s["models"]]
        if len(set(ids)) != len(ids):
            raise RuntimeError("two models share an id")

        # ---- every encoding ----
        result_encodings = []
        for index, name in enumerate(encodings):
            if args.quick and index not in (0, 1, len(encodings) - 1):
                continue
            got = create("encoding-%s" % name, first_series, 0, 0, encoding_index=index, keep=index % 6 == 0)
            tidy()
            same_but_choices(got, name)
            result_encodings.append({"name": name, "code": got["encoding"]})
            print("encoding %-16s code 0x%02x" % (name, got["encoding"]), flush=True)
        codes = [e["code"] for e in result_encodings]
        if len(set(codes)) != len(codes):
            raise RuntimeError("two encodings share a code")
        if result_encodings[default_encoding if not args.quick else 1]["code"] != reference["encoding"]:
            raise RuntimeError("the preselected encoding isn't the one a new project gets")

        # ---- the choices are independent: other models with other encodings and directions ----
        last = len(encodings) - 1
        for code, _ in series[1:]:
            model = offered[code][-1]
            direction = (code + 1) % 4
            tag = "mix-%s-%d-%s" % (model["name"], DIRECTIONS[direction], encodings[last])
            got = create(tag, code, model["index"], direction, encoding_index=last, keep=True)
            tidy()
            same_but_choices(got, tag)
            entry = next(m for s in result_series if s["code"] == code
                         for m in s["models"] if m["name"] == model["name"]) if not args.quick else None
            if (got["series"], got["direction"], got["encoding"]) != (code, direction, result_encodings[-1]["code"]) \
                    or (entry and got["modelId"] != entry["id"]):
                raise RuntimeError("%s: the choices aren't independent" % tag)

        # ---- the two boxes of the Project tab ----
        flags = {}
        for box, at, key in (("checkBox3", PICTURE_FLAG_AT, "ignorePictures"),
                             ("checkBox4", LIBRARY_FLAG_AT, "ignoreLibraries")):
            got = create("box-" + box, first_series, 0, 0, boxes=(box,), keep=True)
            tidy()
            differing = [i for i in range(4, len(reference["main"])) if got["main"][i] != reference["main"][i]]
            if differing != [at] or got["main"][at] != 1:
                raise RuntimeError("%s changed main.HMI at %r" % (box, [hex(i) for i in differing]))
            flags[key] = {"offset": at, "label": project_tab[box]["text"]}

        # ---- write ----
        (out / "new").mkdir(parents=True, exist_ok=True)
        (out / "new" / "Program.s").write_bytes(reference["program"])
        (out / "new" / "page0.pa").write_bytes(reference["page"])
        template = bytearray(reference["main"][:0x60])
        for at in VARIABLE:
            template[at] = 0
        data = {
            "source": {"editor": version},
            "series": result_series,
            "directions": list(DIRECTIONS),
            "encodings": result_encodings,
            "defaults": {"series": preselected[0] if preselected else None,
                         "encoding": result_encodings[default_encoding if not args.quick else 1]["name"],
                         "direction": None},
            "flags": flags,
            "new": {
                "main": bytes(template).hex(),
                "program": "new/Program.s",
                "page": "new/page0.pa",
                "pageName": reference["pageName"],
                "pageSize": [reference["width"], reference["height"]],
                "entries": [e[0] for e in reference["entries"]],
                "entryPads": sorted("/".join(p) for p in pads),
                "dataStart": reference["dataStart"],
            },
        }
        (out / "models.json").write_text(json.dumps(data, indent=1, ensure_ascii=True) + "\n")
        (work / "harvest.json").write_text(json.dumps(
            {"editor": version, "projectTab": project_tab, "created": log}, indent=1) + "\n")
        print("wrote %d series, %d models, %d encodings to %s; %d projects created"
              % (len(result_series), len(ids), len(result_encodings), out, len(log)))
    finally:
        editor.stop()


# ---- what the editor writes for each character, per encoding ----------------------

# Characters that can't stand in a line of code with others: line ends, the
# byte order mark, the two non-characters. Each gets a line of its own.
ALONE = (0x85, 0x2028, 0x2029, 0xFEFF, 0xFFFE, 0xFFFF)
ASTRAL = (0x1F600, 0x20000)        # beyond the BMP: two code units for the editor
PER_LINE = 40
# Python codecs to try for an encoding; the one closest to the editor is kept.
CODECS = {
    "ascii": ["ascii"], "iso-8859-1": ["latin-1"], "utf-8": ["utf-8"], "koi8-r": ["koi8-r"],
    "gb2312": ["gbk", "gb2312"], "big5": ["cp950", "big5"], "shift-jis": ["cp932", "shift_jis"],
    "ks_c_5601-1987": ["cp949", "euc_kr"], "windows-874": ["cp874"],
    "iso-8859-11": ["iso8859-11", "cp874"],
}


def table_characters():
    return [c for c in range(0x80, 0x10000) if not 0xD800 <= c < 0xE000 and c not in ALONE]


def table_project(path):
    """A utf-8 project whose Program.s holds every character to be tried."""
    from nextion_hmi import newproject
    project = newproject.new_project(0x181169DA, encoding="utf-8")
    characters = table_characters()
    lines = ["//" + "".join(chr(c) + "~|" for c in characters[i:i + PER_LINE]) + "."
             for i in range(0, len(characters), PER_LINE)]
    lines += ["//S%X=%s=." % (c, chr(c)) for c in ALONE + ASTRAL]
    text = project.startup_script + "\r\n".join(lines) + "\r\n"
    project.startup_script = text.encode("utf-8").decode("latin-1")
    path.unlink(missing_ok=True)
    project.save(path)


def read_table(path):
    """{character: the bytes the editor wrote for it} from a converted project."""
    raw = Project.load(path).container.find("Program.s").data
    characters = table_characters()
    table = {}
    done = 0
    for line in raw.split(b"\r\n"):
        if line.startswith(b"//S"):
            name, _, rest = line[3:].partition(b"=")
            table[int(name, 16)] = rest[:-2]
            continue
        if not (line.startswith(b"//") and line.endswith(b"~|.")):
            continue
        body = line[2:-1]
        position = 0
        for character in characters[done:done + PER_LINE]:
            # A character's bytes end at the first "~|" after their first byte
            # (the bytes of one character can be "~" or "|" themselves).
            end = position if body[position:position + 2] == b"~|" else body.index(b"~|", position + 1)
            table[character] = body[position:end]
            position = end + 2
            done += 1
        if position != len(body):
            raise RuntimeError("a line of the table reads differently than it was written: %r" % line[:60])
    if done != len(characters) or any(c not in table for c in ALONE + ASTRAL):
        raise RuntimeError("%d of %d characters came back" % (done, len(characters)))
    return table


def runs_of(differing):
    """[[first character, count, bytes as hex, step]]: `count` characters in
    a row whose bytes are the same (step 0) or count up by one (step 1)."""
    runs = []
    for character in sorted(differing):
        data = differing[character]
        if runs:
            first, count, start, step = runs[-1]
            value = int.from_bytes(start, "big")
            for candidate in ((step,) if count > 1 else (1, 0)):
                if (character == first + count and len(data) == len(start)
                        and int.from_bytes(data, "big") == value + candidate * count):
                    runs[-1] = [first, count + 1, start, candidate]
                    break
            else:
                runs.append([character, 1, data, 0])
        else:
            runs.append([character, 1, data, 0])
    return [[first, count, start.hex(), step] for first, count, start, step in runs]


def encoding_entry(name, table):
    """The closest Python codec for one encoding, and where the editor differs from it."""
    best = None
    for codec in CODECS.get(name, [name.replace("iso-", "iso").replace("windows-", "cp")]):
        differing = {}
        for character in table_characters() + list(ALONE):
            try:
                mine = chr(character).encode(codec)
            except UnicodeEncodeError:
                mine = b"?"
            if mine != table[character]:
                differing[character] = table[character]
        if best is None or len(differing) < len(best[1]):
            best = (codec, differing)
    astral = {table[c] for c in ASTRAL}
    if astral != {b"??"}:
        raise RuntimeError("%s: characters beyond the BMP became %r" % (name, astral))
    return {"codec": best[0], "differing": len(best[1]), "runs": runs_of(best[1])}


def harvest_tables(args):
    work = Path(args.work).expanduser()
    out = Path(args.out).expanduser()
    folder = work / "tables"
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    base = folder / "base.HMI"
    table_project(base)
    start = work / "start.HMI"
    start.unlink(missing_ok=True)
    shutil.copyfile(Path(args.sample).expanduser(), start)
    os.chmod(start, 0o644)

    editor = Editor()
    editor.start(start)
    dialog = Dialog(editor)
    result = {}
    try:
        version = editor.ask("text labelX1").replace("Ver:", "").strip()
        # The encoding list, read from the dialog of a new project.
        probe = folder / "probe.HMI"
        dialog.open(probe)
        names, _ = dialog.encodings()
        dialog.editor.must("click appset/buttonX1")
        dialog.wait("the dialog to close", lambda: "appset" not in editor.other_forms())
        made = []
        for index, name in enumerate(names):
            if name == "utf-8":
                continue
            path = folder / ("to-%s.HMI" % name)
            shutil.copyfile(base, path)
            dialog.open_project(path)
            messages = dialog.change(path, encoding=index)
            if messages:
                raise RuntimeError("%s: the editor said %r" % (name, messages))
            made.append((name, path))
            print("rewritten into %s" % name, flush=True)
        dialog.open_project(start)           # the editor lets go of the last file
        for name, path in made:
            got = Project.load(path).device()["encoding"] if hasattr(Project, "device") else name
            if got != name:
                raise RuntimeError("%s was saved as %s" % (path, got))
            result[name] = encoding_entry(name, read_table(path))
            print("%-16s closest to Python's %-10s %5d characters differ, %d runs"
                  % (name, result[name]["codec"], result[name]["differing"], len(result[name]["runs"])),
                  flush=True)
    finally:
        editor.stop()
    write_tables(out, version, names, result)


def write_tables(out, version, names, result):
    """encodings.json: one line of runs after the other, so that a diff shows what changed."""
    result = dict(result)
    result["utf-8"] = {"codec": "utf-8", "differing": 0, "runs": []}
    source = {"editor": version, "characters": "U+0080..U+FFFF"}
    out.mkdir(parents=True, exist_ok=True)
    lines = ['{\n "source": %s,\n "beyond": "??",\n "encodings": {' % json.dumps(source)]
    for index, name in enumerate(names):
        entry = result[name]
        lines.append('  %s: {"codec": %s, "differing": %d, "runs": [' % (
            json.dumps(name), json.dumps(entry["codec"]), entry["differing"]))
        rows = [json.dumps(run, separators=(",", ":")) for run in entry["runs"]]
        for i in range(0, len(rows), 8):
            lines.append("   " + ",".join(rows[i:i + 8]) + ("," if i + 8 < len(rows) else ""))
        lines.append("  ]}" + ("," if index + 1 < len(names) else ""))
    lines.append(" }\n}")
    (out / "encodings.json").write_text("\n".join(lines) + "\n")
    json.loads((out / "encodings.json").read_text())
    print("wrote %d encodings to %s" % (len(names), out / "encodings.json"))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--sample", default=str(DEV_DATA / "samples" / "total.HMI"),
                        help="any project the editor can start on (only read)")
    parser.add_argument("--work", default=str(DEV_DATA / "scratch" / "models-harvest"),
                        help="scratch folder for the projects the editor creates")
    parser.add_argument("--out", default=str(TOOL / "nextion_hmi" / "catalog_data"))
    parser.add_argument("--quick", action="store_true", help="a few projects only, to try the script")
    parser.add_argument("--keep", action="store_true", help="keep every created project")
    parser.add_argument("--tables", action="store_true",
                        help="harvest encodings.json (what the editor writes for each character) instead")
    args = parser.parse_args()
    if args.tables:
        harvest_tables(args)
    else:
        harvest(args)
    return 0


if __name__ == "__main__":
    sys.exit(main())
