"""
A whole .HMI project: the container plus its parsed pages and settings.

`main.HMI` (project settings), as far as it is understood:

  0x00  uint32   checksum (see checksum.py)
  0x04  uint32   header size (0x60); the editor only uses it in the checksum
  0x09  uint8    editor version that saved the file (0x44 = 1.68)
  0x0a  uint8    file format version (0x21); another value: "Unsupported file
                 version"
  0x0b  uint8    display series: 0 Basic, 1 Enhanced, 3 Intelligent, 6 Edge,
                 100 Discovery (device.py has the models of each)
  0x0c  uint8    display direction: 0, 1 (90), 2 (180), 3 (270)
  0x0d  uint8    character encoding, the code fonts carry in their byte 4:
                 1 ascii, 2 gb2312, 3 iso-8859-1, 0x18 utf-8 (all 24 are in
                 catalog_data/models.json)
  0x0e  uint8    0x4f, as byte 0x15 of pages; the editor accepts nothing else
  0x0f  uint8    1 = "One-time update of TFT files"
  0x10  uint32   display model id
  0x18  uint32   0x60 again (the editor opens the project with 0x61 here too)
  0x1c  uint32   resource count
  0x20  uint32   "Memory file storage size" in bytes
  0x24  uint8    1 or 2; unknown. No setting in the editor's Device dialog
                 and no change to pages, pictures or fonts moves it
  0x25  uint8    1 = "Enable description pointer memory settings"
  0x26  uint8    1 = "Ignore library resources at compile time"
  0x27  uint8    1 = "Ignore image resources at compile time"
  0x41  uint8    0, 2 or 3; unknown, like 0x24
  0x60  count x { char[8] kind ("i", "zi", "pa"), char[8] entry name }

(The settings were identified by changing them one at a time in the editor's
Device dialog and comparing saves.)

The resource list is grouped by kind: pictures ("i"), fonts ("zi"), pages
("pa"). Within a kind the order is the id: picture and font ids used by
`pic*`, `picc*` and `font` attributes, and page ids. Entry names say nothing
about the order ("3.pa" can be page 1).

Changing pages, pictures or fonts takes the count, the list and the checksum
and nothing else in the header: that is all that differs between the editor's
own saves before and after adding, deleting, moving and copying pages, and
adding, replacing and deleting pictures and fonts.

What the editor does, and this module does the same unless noted:

  * A new page, picture or font gets the lowest number no live entry of its
    kind uses ("1.pa" again after 1.pa was deleted), and goes to the end of
    its kind in the list. A picture has two entries, `N.i` and `N.is`.
  * Renaming a page changes the name in the page header and the `objname` of
    the page's own component. Copying a page changes only those two. Code
    that names the page (`page old`, `click old,1` in the page's own events)
    is left as it is and then fails to compile ("Invalid Component ID");
    `rename_page` and `references("page", name)` report such lines.
  * Deleting, adding or moving a page changes no other page and no code
    (a text's `key` attribute set to a page id stayed as it was when pages
    before that one were deleted).
  * Deleting a picture or font lowers every `pic*`/`picc*` or `font`
    attribute that pointed above it, in all pages. Code is not touched.
    The editor refuses to delete one that an attribute in use points at;
    `references` lists those so the caller can decide.
  * Replacing a picture: the editor moves it to a new entry number in the
    same list position; this module keeps the entry and replaces its data.

Stable picture ids. A picture's id is its position, and code and firmware use
it as a plain number (`r3.picc=3`), so deleting one must not move the others.
Here this module does not do what the editor does: `remove_picture` puts a
stand-in in the deleted picture's place (one transparent pixel whose source
file is called `_free.png`; see pictures.free_picture), unless it is the last
picture, which is really removed together with stand-ins that end up last.
`free_pictures` lists the ids kept free that way, `add_picture(...,
reuse_free=True)` takes the lowest of them instead of appending, and
`remove_picture(id, keep_id=False)` and `compact_pictures` are the two calls
that renumber, for when that is what the user asked for. It is the same
arrangement as the `_free<N>` placeholders for components (page.py). The
editor shows a stand-in as an ordinary 1x1 picture.
"""
import os
import re
import struct

from . import ids
from .checksum import main_checksum
from .container import Container, HMIFormatError
from .code import Names, build_macros, check_all, parse_macros, split_code
from .page import Page
from .resources import FREE_FILE_NAME, file_name_of, font_info, picture_source

# The least width and height Nextion Editor loads a component with (see
# Project.size_problems).
MIN_SIDE = 2

SETTINGS_HEADER_SIZE = 0x60
PAGE_TYPE = 121
NAME_LIMIT = 14  # bytes, for page names as for component names

# Attributes that hold a picture id. Over all component types of editor 1.68
# these are pic, pic1, pic2, picc, picc1, picc2 and the progress bar's bpic
# and ppic; `font` is the only one for fonts. All-ones (65535) is "none".
_PICTURE_ATTRIBUTE = re.compile(r"[bp]?picc?\d*\Z")
_STA_CHECKED_TYPES = (PAGE_TYPE, 116, 98)   # page, text, button: see _in_use
_FONT_ATTRIBUTE = re.compile(r"font\Z")
_COMPARE = r"\s*(?:==|!=|<=|>=|=|<|>)\s*(\d+)\b"
_PICTURE_IN_CODE = re.compile(r"(?<![A-Za-z0-9_])[bp]?picc?\d*" + _COMPARE)
_FONT_IN_CODE = re.compile(r"(?<![A-Za-z0-9_])font" + _COMPARE)
# What the editor's rename box refuses ("Illegal character in Name"); it does
# accept spaces and other punctuation. Names are case-sensitive.
_ILLEGAL_IN_NAMES = "\"%&'*+,-./=[\\]"
# "Illegal name" there: keybdA to keybdD were tried, keybdAP and keybda are fine.
_KEYBOARD_PAGE_NAME = re.compile(r"keybd[A-Z]\Z")
# Drawing instructions that take ids: instruction -> index of the argument.
_PICTURE_ARGUMENT = {"pic": 2, "picq": 4, "xpic": 6}
_FONT_ARGUMENT = {"xstr": 4}


def set_page_name(page, name):
    """Rename a page: the header name and the page component's `objname`.
    The rules are the editor's: 1 to 14 bytes, no digit first, none of
    " % & ' * + , - . / = [ \\ ], and keybdA, keybdB, ... only for the
    editor's own keyboard pages (header byte 0x17 set)."""
    _check_name(name)
    if (_KEYBOARD_PAGE_NAME.match(name) and name != page.name
            and not getattr(page, "unknown17", 0)):
        raise ValueError("%s is a name the editor keeps for its keyboard pages" % name)
    page.components[0].set("objname", name)
    page.raw_name = name.encode("latin-1").ljust(16, b"\0")


def copy_page(page, name=None):
    """An independent copy of `page` that belongs to no project yet, for
    `Project.set_pages`. `name` renames the copy."""
    copy = Page.from_bytes(page.to_bytes())
    if name is not None:
        set_page_name(copy, name)
    return copy


def _check_name(name):
    if not isinstance(name, str):
        raise TypeError("a page name is text")
    try:
        raw = name.encode("latin-1")
    except UnicodeEncodeError:
        raise ValueError("page name %r has characters outside Latin-1" % name) from None
    if not raw:
        raise ValueError("a page name can't be empty")
    if len(raw) > NAME_LIMIT:
        raise ValueError("page name %r is longer than %d bytes" % (name, NAME_LIMIT))
    if name[0].isdigit():
        raise ValueError("page name %r starts with a digit" % name)
    bad = sorted(set(c for c in name if c in _ILLEGAL_IN_NAMES or ord(c) < 0x20 or ord(c) == 0x7F))
    if bad:
        raise ValueError("page name %r has characters that aren't allowed in names: %s"
                         % (name, " ".join(repr(c)[1:-1] for c in bad)))


def _in_use(component, attribute):
    """Whether the component, as set up, shows the picture that `attribute`
    names. The editor's own test, read off its "is used by" message for
    pages, texts and buttons: under `sta` 2 (image) `pic` and `pic2` count,
    under `sta` 0 (crop image) `picc` and `picc2`, under other values none.
    Anything not checked that way (other component types, other attributes,
    fonts) counts as used."""
    if (component.type not in _STA_CHECKED_TYPES or "sta" not in component.attributes
            or attribute not in ("pic", "pic2", "picc", "picc2")):
        return True
    return component.get("sta") == (0 if attribute.startswith("picc") else 2)


def _bare_code(line):
    """A code line without its // comment and with its "texts" emptied, so
    that what is left is only instructions, names and numbers."""
    out = []
    quoted = False
    i = 0
    while i < len(line):
        char = line[i]
        if quoted:
            if char == "\\" and i + 1 < len(line):
                i += 1
            elif char == '"':
                quoted = False
                out.append(char)
        elif char == '"':
            quoted = True
            out.append(char)
        elif line[i:i + 2] == "//":
            break
        else:
            out.append(char)
        i += 1
    return "".join(out)


def _ids_in_code(kind, line):
    """Picture or font ids a line of code names as plain numbers."""
    line = _bare_code(line)
    pattern, arguments = ((_PICTURE_IN_CODE, _PICTURE_ARGUMENT) if kind == "picture"
                          else (_FONT_IN_CODE, _FONT_ARGUMENT))
    ids = [int(m.group(1)) for m in pattern.finditer(line)]
    instruction, _, rest = line.strip().partition(" ")
    if instruction in arguments or instruction == "xstr":
        values = [v.strip() for v in rest.split(",")]
        index = arguments.get(instruction)
        if index is not None and index < len(values) and values[index].isdigit():
            ids.append(int(values[index]))
        # xstr x,y,w,h,font,pco,bco,xcen,ycen,sta,text: with sta 0 (crop) or
        # 2 (image) the bco argument is a picture id.
        if (kind == "picture" and instruction == "xstr" and len(values) > 9
                and values[9] in ("0", "2") and values[6].isdigit()):
            ids.append(int(values[6]))
    return ids


def _model_names():
    """{model id: 'NX4827P043_011 (Intelligent 4.3", 480x272)'} for every
    model Nextion Editor's New dialog offers, as harvested from it
    (dev/harvest_models.py, catalog_data/models.json; see device.py)."""
    try:
        from . import device
        return device.model_names()
    except (OSError, ValueError, KeyError):
        # Without the table: the two models the samples are for.
        return {0x181169DA: "NX4827P043_011 (Intelligent 4.3\", 480x272)",
                0x87AD3AE3: "NX8048T050_011 (Basic 5.0\", 800x480)"}


MODELS = _model_names()


class Project:
    def __init__(self, container):
        self.container = container
        self.pages = {}          # entry name ("0.pa") -> Page, in page-id order
        self.unparsed_pages = {}  # entry name -> reason it couldn't be parsed
        self._page_bytes = {}    # entry name -> bytes the Page was parsed from
        for entry in container.live_entries():
            if entry.name.endswith(".pa"):
                try:
                    self.pages[entry.name] = Page.from_bytes(entry.data)
                    self._page_bytes[entry.name] = entry.data
                except HMIFormatError as e:
                    self.unparsed_pages[entry.name] = str(e)
        # Keep `pages` in page-id order (pages main.HMI doesn't list go last).
        try:
            order = self.page_order()
        except HMIFormatError:
            order = []
        self.pages = {**{name: self.pages[name] for name in order if name in self.pages},
                      **self.pages}

    @classmethod
    def load(cls, path):
        return cls(Container.load(path))

    # ---- settings ------------------------------------------------------

    def _settings(self):
        entry = self.container.find("main.HMI")
        if entry is None or len(entry.data) < SETTINGS_HEADER_SIZE:
            raise HMIFormatError("no usable main.HMI entry")
        return entry.data

    @property
    def model_id(self):
        return struct.unpack_from("<I", self._settings(), 0x10)[0]

    @property
    def model_name(self):
        return MODELS.get(self.model_id, "unknown model 0x%08x" % self.model_id)

    @property
    def editor_version(self):
        """Minor version of the editor that last saved the project (68 = 1.68)."""
        return self._settings()[0x09]

    def settings_checksum_ok(self):
        """Whether main.HMI's stored checksum is the one this library computes."""
        data = self._settings()
        return struct.unpack_from("<I", data, 0)[0] == main_checksum(data)

    def device(self):
        """The device settings: {"model" (a dict as in `device.models()`, or
        None for an id the table lacks), "modelId", "series", "seriesCode",
        "direction" (0, 90, 180, 270), "encoding" (the editor's name for
        it), "encodingCode", "width", "height" (the screen in that
        direction)}. See device.py."""
        from . import device
        return device.read(self)

    def set_device(self, model=None, direction=None, encoding=None, apply=True):
        """Change the display model (a part number such as
        "NX8048P050_011"), the direction (0, 90, 180, 270) and/or the
        character encoding (one of the editor's names), with the effects
        the editor's Device dialog has: device.py describes them. Returns
        {"changes": [...], "warnings": [...], "device": {...}}: sentences on
        what was done, sentences on what is left to the user (components
        off the new screen, keyboard pages to add again, text that isn't
        converted), and the settings afterwards. `apply=False` changes
        nothing and says what would be. KeyError for an unknown model,
        ValueError for a direction or encoding the editor doesn't offer."""
        from . import device
        return device.change(self, model=model, direction=direction, encoding=encoding, apply=apply)

    def _set_resources(self, resources):
        """Rewrite main.HMI's resource list, count and checksum."""
        entry = self.container.find("main.HMI")
        # The editor flags resources it imported itself (keyboard fonts, file
        # browser icons) with 1 in the last byte of the kind field. Keep each
        # existing record's kind field as it is.
        old = self._settings()
        (count,) = struct.unpack_from("<I", old, 0x1C)
        kept = {}
        for i in range(count):
            raw_kind, raw_name = struct.unpack_from("<8s8s", old, SETTINGS_HEADER_SIZE + i * 16)
            kept[raw_name.split(b"\0", 1)[0]] = raw_kind
        records = []
        for kind, name in resources:
            kind, name = kind.encode("ascii"), name.encode("ascii")
            if not 0 < len(kind) <= 8 or not 0 < len(name) <= 8:
                raise ValueError("resource %r %r doesn't fit main.HMI's list" % (kind, name))
            records.append(struct.pack("<8s8s", kept.get(name, kind), name))
        data = bytearray(self._settings()[:SETTINGS_HEADER_SIZE] + b"".join(records))
        struct.pack_into("<I", data, 0x1C, len(records))
        struct.pack_into("<I", data, 0, main_checksum(data))
        entry.data = bytes(data)

    def resources(self):
        """[(kind, entry name)] in the order main.HMI lists them."""
        data = self._settings()
        (count,) = struct.unpack_from("<I", data, 0x1C)
        if SETTINGS_HEADER_SIZE + count * 16 != len(data):
            raise HMIFormatError("main.HMI resource list doesn't match its size")
        out = []
        for i in range(count):
            kind, name = struct.unpack_from("<8s8s", data, SETTINGS_HEADER_SIZE + i * 16)
            # The kind ends at its first NUL; the field's last byte can hold
            # the editor's "imported by me" flag.
            out.append((kind.split(b"\0", 1)[0].decode("latin-1"),
                        name.split(b"\0", 1)[0].decode("latin-1")))
        return out

    def page_order(self):
        """Page entry names in page-id order."""
        return [name for kind, name in self.resources() if kind == "pa"]

    def page(self, key):
        """A page by id (int), page name ("main") or entry name ("0.pa")."""
        if isinstance(key, int):
            key = self.page_order()[key]
        if key in self.pages:
            return self.pages[key]
        for page in self.pages.values():
            if page.name == key:
                return page
        raise KeyError("no page %r" % (key,))

    @property
    def startup_script(self):
        """The Program.s text (CRLF line ends, as stored)."""
        entry = self.container.find("Program.s")
        return None if entry is None else entry.data.decode("latin-1")

    @startup_script.setter
    def startup_script(self, text):
        entry = self.container.find("Program.s")
        if entry is None:
            raise HMIFormatError("the project has no Program.s entry")
        text = text.replace("\r\n", "\n").replace("\n", "\r\n")
        entry.data = text.encode("latin-1")

    def macros(self):
        """Macros (global events run with `call NAME`): [(name, code text)]."""
        entry = self.container.find("comcode.sn")
        if entry is None:
            return []
        return [(name, "\n".join(lines)) for name, lines in parse_macros(entry.data)]

    def set_macros(self, macros):
        """Replace all macros with [(name, code text)], in that order."""
        entry = self.container.find("comcode.sn")
        if entry is None:
            raise HMIFormatError("this project has no macro entry (comcode.sn); it was "
                                 "saved by an editor older than 1.68.2")
        try:
            entry.data = build_macros([(name, split_code(code)) for name, code in macros])
        except UnicodeEncodeError:
            raise ValueError("macro code may only use Latin-1 characters") from None

    def code_names(self):
        """The names code can use, for `code.check_names`: a `code.Names`
        of the pages in page-id order and the globals of Program.s."""
        return Names(
            [(page.name, [(c.name, c.get("vscope") if "vscope" in c.attributes else None)
                          for c in page.components])
             for page in self.pages.values()],
            self.startup_script or "")

    def check(self):
        """Mistakes in all code that the editor's compiler would reject,
        found without it: [(where, line number, message)]. `where` is
        "macro NAME", "Program.s" or "page.component codesup".

        The rules are in the docstring of code.py: goto, labels and call;
        braces, `} else`, `if(..){`, hex numbers and unclosed text; and
        names that certainly don't exist (`nosuch.val`, `page.nosuch.val`,
        `vis nosuch,0`). No problems doesn't mean the project compiles."""
        macros = self.macros()
        macro_names = {name for name, _ in macros}
        names = self.code_names()
        problems = []

        def add(where, lines, page):
            problems.extend((where, number, message)
                            for number, message in check_all(lines, macro_names, names, page))
        for name, code in macros:
            add("macro %s" % name, code.split("\n"), None)
        if self.startup_script is not None:
            add("Program.s", self.startup_script.replace("\r\n", "\n").split("\n"), None)
        for index, page in enumerate(self.pages.values()):
            for component in page.components:
                for section, lines in component.events.items():
                    add("%s.%s %s" % (page.name, component.name, section), lines, index)
        return problems

    def size_problems(self):
        """Components Nextion Editor refuses to load: [(where, message)],
        `where` as "page.component".

        The editor does not open a project that holds a component less than
        2 pixels wide or high: it shows "Width can not be less than 2" (or
        "Height ...") and stays empty, so such a file can't be compiled
        either. Checked in editor 1.68.2 on copies of the real project: a
        Crop at width 1 and 0 and at height 1 and 0, a Text at width 1, a
        Hotspot at height 1 and a keyboard page's Button at width 1 are all
        refused; a Crop of 2 by 2 opens and compiles. Nothing else here knows the rule (`hmi verify` and a
        round trip are fine with any size), so it is checked on its own:
        `hmi check` prints these, and hmi-server refuses a save that has
        any. Components with no place on screen (timers, variables) have no
        size and are not looked at."""
        problems = []
        for page in self.pages.values():
            for index, component in enumerate(page.components):
                for attribute, word, side in (("w", "wide", "Width"), ("h", "high", "Height")):
                    if attribute not in component.attributes:
                        continue
                    size = component.get(attribute)
                    if size < MIN_SIDE:
                        where = page.name if index == 0 else "%s.%s" % (page.name, component.name)
                        problems.append((where, "%d pixel%s %s: Nextion Editor does not open a project "
                                         "with a component less than %d pixels %s (\"%s can not be "
                                         "less than %d\")" % (size, "" if size == 1 else "s", word,
                                                               MIN_SIDE, word, side, MIN_SIDE)))
        return problems

    def id_map(self):
        """The ids the display gives pages and components (their positions):
        the pages in id order, each with its components. See `ids.id_map`
        for the shape, and `ids.diff` to compare two versions of a project."""
        return ids.id_map(self)

    def pictures(self):
        """Pictures in id order: [{"id", "entry", "extension", "width",
        "height", "data", "file_name", "free"}]; "data" is the imported file,
        or None if the project doesn't hold it. "file_name" is the name that
        file was imported under where the file carries it (resources.py),
        else None; "free" marks the stand-in a deleted picture left."""
        out = []
        for name in (n for kind, n in self.resources() if kind == "i"):
            item = {"id": len(out), "entry": name, "extension": None,
                    "width": None, "height": None, "data": None,
                    "file_name": None, "free": False}
            source = self.container.find(name + "s")
            if source is not None:
                try:
                    (item["extension"], item["width"], item["height"],
                     item["data"]) = picture_source(source.data)
                except HMIFormatError:
                    pass
                else:
                    item["file_name"] = file_name_of(item["data"])
                    item["free"] = item["file_name"] == FREE_FILE_NAME
            out.append(item)
        return out

    def free_pictures(self):
        """The picture ids kept free by stand-ins, lowest first."""
        return [picture["id"] for picture in self.pictures() if picture["free"]]

    def picture_format(self):
        """The picture coding the editor writes for this project's display
        series: "raw", "runs" or "discovery" (pictures.SERIES_FORMAT), or
        None for a series not seen yet."""
        from .pictures import SERIES_FORMAT  # pictures is only needed for this
        return SERIES_FORMAT.get(self._settings()[0x0B])

    def fonts(self):
        """Fonts in id order: [{"id", "entry", "name", "encoding", "height"}]."""
        out = []
        for name in (n for kind, n in self.resources() if kind == "zi"):
            item = {"id": len(out), "entry": name, "name": name, "encoding": "", "height": None}
            entry = self.container.find(name)
            if entry is not None:
                try:
                    item.update(font_info(entry.data))
                except HMIFormatError:
                    pass
            out.append(item)
        return out

    # ---- pages ---------------------------------------------------------

    def _free_number(self, *extensions):
        """The lowest N for which no live entry `N.ext` exists (the editor's
        rule for naming a new page, picture or font)."""
        used = {e.name for e in self.container.live_entries()}
        number = 0
        while any("%d.%s" % (number, ext) in used for ext in extensions):
            number += 1
        return number

    def _replace_kind(self, kind, names):
        """The resource list with the entries of one kind replaced, kept
        where that kind was (or where the editor puts it: i, zi, pa)."""
        resources = self.resources()
        at = [i for i, (k, _) in enumerate(resources) if k == kind]
        if at:
            position = at[0]
        elif kind == "i":
            position = 0
        elif kind == "zi":
            position = sum(1 for k, _ in resources if k == "i")
        else:
            position = len(resources)
        rest = [r for r in resources if r[0] != kind]
        self._set_resources(rest[:position] + [(kind, n) for n in names] + rest[position:])

    def rename_page(self, page, name):
        """Rename a page (a Page, or a key as for `page()`); the name must
        not be another page's. Returns warnings: the code lines that name
        the page by its old name (`page old`, `old.t0.txt`, `click old,1`).
        Like the editor, this doesn't rewrite them, and they no longer
        compile."""
        if not isinstance(page, Page):
            page = self.page(page)
        if any(other is not page and other.name == name for other in self.pages.values()):
            raise ValueError("there already is a page called %r" % name)
        old = page.name
        set_page_name(page, name)
        if old == name:
            return []
        return ["%s still names page %s (code is not rewritten)" % (text, old)
                for text in self._name_references(old)]

    def set_pages(self, pages):
        """Make the project's pages be `pages`, in that order (the order is
        the page id). Pages from `project.pages` keep their entry; any other
        Page becomes a new entry; pages not listed are deleted.

        Names must be unique, follow the editor's rules (see `set_page_name`)
        and be the same in the page header and the page component
        (`rename_page`/`set_page_name` keep them so).
        Nothing else refers to pages by id, so no other page is changed.
        """
        pages = list(pages)
        if self.unparsed_pages:
            raise HMIFormatError("pages can't be rearranged: %s couldn't be read"
                                 % ", ".join(sorted(self.unparsed_pages)))
        if not pages:
            raise ValueError("a project needs at least one page")
        seen = {}
        for index, page in enumerate(pages):
            if not isinstance(page, Page):
                raise TypeError("set_pages takes Page objects, not %r" % (page,))
            if any(page is other for other in pages[:index]):
                raise ValueError("page %r is listed twice; use copy_page for a duplicate"
                                 % page.name)
            if not page.components or page.components[0].type != PAGE_TYPE:
                raise ValueError("page %r doesn't start with its page component" % page.name)
            _check_name(page.name)
            if page.components[0].name != page.name:
                raise ValueError("page %r: its page component is called %r; rename with "
                                 "rename_page so both change"
                                 % (page.name, page.components[0].name))
            if page.name in seen:
                raise ValueError("two pages are called %r" % page.name)
            seen[page.name] = page
            page.to_bytes()  # anything that can't be written fails here, before changes

        entry_of = {id(page): name for name, page in self.pages.items()}
        kept = {entry_of[id(page)] for page in pages if id(page) in entry_of}
        for name in list(self.pages):
            if name not in kept:
                self.container.remove(name)
                del self.pages[name]
                self._page_bytes.pop(name, None)
        ordered = {}
        for page in pages:
            name = entry_of.get(id(page))
            if name is None:
                name = "%d.pa" % self._free_number("pa")
                # A page says which encoding its code is in (header byte
                # 0x2b, see device.py); a template brings another project's.
                if page.reserved[3]:
                    page.reserved = (page.reserved[:3] + self._settings()[0x0D:0x0E]
                                     + page.reserved[4:])
                self.container.add(name, page.to_bytes())
            ordered[name] = page
        self.pages = ordered
        if self.page_order() != list(ordered):
            self._replace_kind("pa", list(ordered))

    # ---- pictures and fonts --------------------------------------------

    def _entries_of(self, kind):
        return [name for k, name in self.resources() if k == kind]

    def _entry_for(self, kind, id):
        names = self._entries_of("i" if kind == "picture" else "zi")
        if isinstance(id, bool) or not isinstance(id, int) or not 0 <= id < len(names):
            raise KeyError("no %s %r (the project has %d)" % (kind, id, len(names)))
        return names[id]

    @staticmethod
    def _check_picture(i_data, is_data):
        if (len(i_data) < 0x18 or i_data[:3] != b"\x0a\x64\x01"
                or struct.unpack_from("<II", i_data, 8)[0] != 0x18
                or 0x18 + struct.unpack_from("<I", i_data, 0x10)[0] != len(i_data)):
            raise HMIFormatError("that isn't the data of a picture entry (N.i)")
        if is_data is not None:
            picture_source(is_data)  # raises HMIFormatError

    @staticmethod
    def _check_font(zi_data):
        font_info(zi_data)  # raises HMIFormatError
        if zi_data[0] != 0x04 or sum(struct.unpack_from("<II", zi_data, 0x14)) != len(zi_data):
            raise HMIFormatError("that isn't a .zi font file")

    def add_picture(self, i_data, is_data=None, reuse_free=False):
        """Add a picture and return its id. `i_data` is the display's
        encoding (an `N.i` entry), `is_data` the imported file in its wrapper
        (an `N.is` entry; None to store no source).

        It becomes the last picture (a new, highest id). With `reuse_free` it
        takes a free id instead, if there is one: True for the lowest, or the
        id itself (ValueError if that id isn't free). No other picture moves
        either way."""
        self._check_picture(i_data, is_data)
        if reuse_free is not False and reuse_free is not None:
            free = self.free_pictures()
            if reuse_free is not True and reuse_free not in free:
                raise ValueError("picture %r is not a free id (free: %s)"
                                 % (reuse_free, ", ".join(map(str, free)) or "none"))
            if free:
                target = free[0] if reuse_free is True else reuse_free
                self.replace_picture(target, i_data, is_data)
                return target
        names = self._entries_of("i")
        number = self._free_number("i", "is")
        self.container.add("%d.i" % number, i_data)
        if is_data is not None:
            self.container.add("%d.is" % number, is_data)
        self._replace_kind("i", names + ["%d.i" % number])
        return len(names)

    def replace_picture(self, id, i_data, is_data=None):
        """Give picture `id` new content. Its id and entry name stay."""
        name = self._entry_for("picture", id)
        self._check_picture(i_data, is_data)
        self.container.find(name).data = bytes(i_data)
        source = self.container.find(name + "s")
        if is_data is None:
            if source is not None:
                self.container.remove(name + "s")
        elif source is None:
            self.container.add(name + "s", is_data)
        else:
            source.data = bytes(is_data)

    def remove_picture(self, id, keep_id=True):
        """Delete picture `id`.

        With `keep_id` (the default) every other picture keeps its id: a
        stand-in takes the deleted one's place (see the module docstring),
        unless it was the last picture, which is taken out together with
        stand-ins that end up last. No attribute is rewritten. Deleting a
        stand-in that isn't last changes nothing and is a ValueError.

        With `keep_id=False` it is taken out as the editor does it: later
        pictures move down one id, and every `pic*`/`picc*` attribute that
        pointed above `id` follows; one that said `id` keeps its number.

        Returns warnings: the attributes in use that said `id` (see
        `references`) and the code lines that name `id` (or, with
        `keep_id=False`, a later id); code is never rewritten."""
        name = self._entry_for("picture", id)
        names = self._entries_of("i")
        if keep_id:
            free = self.free_pictures()
            if id < len(names) - 1:
                if id in free:
                    raise ValueError("picture %d is already a free id" % id)
                i_data, is_data = self._free_picture()
                warnings = self._warnings_for_removal("picture", id, kept="a free id")
                self.replace_picture(id, i_data, is_data)
                return warnings
            warnings = self._warnings_for_removal("picture", id, kept="no picture")
            gone = [id]
            while gone[-1] - 1 in free:
                gone.append(gone[-1] - 1)
            for index in gone:
                self._drop_picture_entry(names[index])
            self._replace_kind("i", names[:gone[-1]])
            return warnings
        warnings = self._warnings_for_removal("picture", id)
        self._drop_picture_entry(name)
        names.remove(name)
        self._replace_kind("i", names)
        self._renumber(_PICTURE_ATTRIBUTE, {old: old - 1 for old in range(id + 1, len(names) + 1)})
        return warnings

    def compact_pictures(self):
        """Take out every stand-in, so that picture ids run without gaps
        again. This moves the pictures after the first stand-in. Every
        `pic*`/`picc*` attribute that named a moved picture follows it; one
        that named a stand-in keeps its number; code is not rewritten.
        Returns (moves, warnings): moves is [(old id, new id)] for the
        pictures whose id changed, warnings the code lines that name a moved
        picture and whatever still named a stand-in. Do it only when whatever
        names pictures by number (code, firmware) can follow."""
        free = set(self.free_pictures())
        names = self._entries_of("i")
        if not free:
            return [], []
        kept = [old for old in range(len(names)) if old not in free]
        moves = [(old, new) for new, old in enumerate(kept) if old != new]
        target = dict(moves)
        warnings = ["%s still says %d, which was a free id" % (text, found)
                    for text, found in self._attribute_references(
                        "picture", lambda n: n in free, True)]
        for text, found in self._code_references("picture", lambda n: n in free or n in target):
            warnings.append("%s names picture %d, which %s (code is not rewritten)"
                            % (text, found, "was a free id" if found in free
                               else "is now %d" % target[found]))
        for index in free:
            self._drop_picture_entry(names[index])
        self._replace_kind("i", [names[old] for old in kept])
        self._renumber(_PICTURE_ATTRIBUTE, target)
        return moves, warnings

    def _free_picture(self):
        """The stand-in's two entries in this project's picture coding."""
        from . import pictures
        coding = self.picture_format()
        if coding not in ("raw", "runs"):
            raise HMIFormatError("pictures for this display series can't be written here, so no "
                                 "stand-in can keep the id; remove_picture(id, keep_id=False) "
                                 "deletes it and moves the later ones down")
        return pictures.free_picture(raw=coding == "raw")

    def _drop_picture_entry(self, name):
        self.container.remove(name)
        if self.container.find(name + "s") is not None:
            self.container.remove(name + "s")

    def add_font(self, zi_data):
        """Add a font (the bytes of a .zi file) as the last one; returns its id."""
        self._check_font(zi_data)
        names = self._entries_of("zi")
        name = "%d.zi" % self._free_number("zi")
        self.container.add(name, zi_data)
        self._replace_kind("zi", names + [name])
        return len(names)

    def remove_font(self, id):
        """Delete font `id`; later fonts move down one id and `font`
        attributes above `id` follow. Returns warnings as `remove_picture`."""
        name = self._entry_for("font", id)
        warnings = self._warnings_for_removal("font", id)
        names = self._entries_of("zi")
        self.container.remove(name)
        names.remove(name)
        self._replace_kind("zi", names)
        self._renumber(_FONT_ATTRIBUTE, {old: old - 1 for old in range(id + 1, len(names) + 1)})
        return warnings

    def _renumber(self, pattern, moved):
        """Follow resources that moved ({old id: new id}) in the attributes
        whose name matches `pattern`. All-ones means "none" and stays."""
        for page in self.pages.values():
            for component in page.components:
                for name, value in component.attributes.items():
                    if not pattern.match(name):
                        continue
                    number = int.from_bytes(value, "little")
                    if number in moved and number != (1 << (8 * len(value))) - 1:
                        component.attributes[name] = moved[number].to_bytes(len(value), "little")

    def _attribute_references(self, kind, wanted, in_use_only):
        """[(text, value)] for attributes holding an id for which wanted(id)."""
        pattern = _PICTURE_ATTRIBUTE if kind == "picture" else _FONT_ATTRIBUTE
        out = []
        for page in self.pages.values():
            for component in page.components:
                for name, value in component.attributes.items():
                    if not pattern.match(name):
                        continue
                    number = int.from_bytes(value, "little")
                    if number == (1 << (8 * len(value))) - 1 or not wanted(number):
                        continue
                    if in_use_only and not _in_use(component, name):
                        continue
                    out.append(("%s.%s.%s" % (page.name, component.name, name), number))
        return out

    def _code_references(self, kind, wanted):
        """[(text, id)] for code lines naming an id for which wanted(id)."""
        out = []

        def look(where, number, line):
            for found in _ids_in_code(kind, line):
                if wanted(found):
                    out.append(("%s line %d" % (where, number), found))
                    break
        self._scan_code(look)
        return out

    def _scan_code(self, look):
        """Call look(where, line number, line) for every line of code."""
        def scan(where, lines):
            for number, line in enumerate(lines, 1):
                look(where, number, line)
        for page in self.pages.values():
            for component in page.components:
                for section, lines in component.events.items():
                    scan("%s.%s %s" % (page.name, component.name, section), lines)
        if self.startup_script is not None:
            scan("Program.s", self.startup_script.replace("\r\n", "\n").split("\n"))
        for name, code in self.macros():
            scan("macro %s" % name, code.split("\n"))

    def _name_references(self, name):
        """Code lines in which `name` stands as a word of its own."""
        word = re.compile(r"(?<![A-Za-z0-9_])%s(?![A-Za-z0-9_])" % re.escape(name))
        out = []
        self._scan_code(lambda where, number, line:
                        out.append("%s line %d" % (where, number))
                        if word.search(_bare_code(line)) else None)
        return out

    def references(self, kind, id):
        """Who uses picture or font `id` (`kind` is "picture" or "font"):
        attributes as "page.component.attribute" and code lines as
        "page.component codesup line 3", "Program.s line 2" or
        "macro name line 1".

        With `kind` "page", `id` is a page name and the answer is the code
        lines that name it (`page name`, `name.t0.txt`, `click name,1`, the
        page's own code included): what breaks if the page is renamed or
        deleted, or what a copy of the page still says about the original.

        An attribute counts when the component uses it the way it is set up
        now (a `pic` under `sta` = image, a `picc` under crop image), which is
        the test the editor applies before it lets a picture be deleted. Code
        counts when it names the id as a plain number (`b0.pic=3`, `pic
        0,0,3`); ids computed at run time can't be seen.
        """
        if kind == "page":
            return self._name_references(id)
        if kind not in ("picture", "font"):
            raise ValueError('kind is "picture", "font" or "page"')
        self._entry_for(kind, id)
        return ([text for text, _ in self._attribute_references(kind, lambda n: n == id, True)]
                + [text for text, _ in self._code_references(kind, lambda n: n == id)])

    def _warnings_for_removal(self, kind, id, kept=None):
        """`kept`: nothing else moves, and this is what `id` now is."""
        count = len(self._entries_of("i" if kind == "picture" else "zi"))
        warnings = []
        for text, _ in self._attribute_references(kind, lambda n: n == id, True):
            warnings.append("%s still says %d, which is now %s"
                            % (text, id, kept or ("no %s" % kind if id == count - 1
                                                  else "the %s that followed" % kind)))
        for text, found in self._code_references(kind, (lambda n: n == id) if kept
                                                 else (lambda n: n >= id)):
            warnings.append("%s names %s %d, which %s (code is not rewritten)"
                            % (text, kind, found,
                               "is deleted" if found == id else "is now %d" % (found - 1)))
        return warnings

    # ---- writing -------------------------------------------------------

    def modified_pages(self):
        """Entry names of pages whose content no longer matches the file
        (pages added since it was read included)."""
        return [name for name, page in self.pages.items()
                if page.to_bytes() != self._page_bytes.get(name)]

    def to_bytes(self):
        for name, page in self.pages.items():
            self.container.find(name).data = page.to_bytes()
        return self.container.to_bytes()

    def save(self, path):
        """Write the project to `path`, which must not already exist: this
        library never overwrites a project file."""
        data = self.to_bytes()
        fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o644)
        with os.fdopen(fd, "wb") as f:
            f.write(data)
