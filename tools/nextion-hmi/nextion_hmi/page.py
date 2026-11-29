"""
Pages (`N.pa` entries): a header, a component table, and the components.

  0x00  uint32   checksum of the page (see checksum.py); recomputed on write
  0x04  uint32   size of the whole page entry
  0x08  uint32   header size (0x38)
  0x0c  uint32   component count
  0x10  uint32   password
  0x14  uint8    locked
  0x15  uint8    unknown (0x4f)
  0x16  uint8    file format version (0x21)
  0x17  uint8    unknown (1 on the editor's keyboard page, else 0)
  0x18  char[16] page name
  0x28  uint8[16] reserved; byte 1 is the editor version that saved the page
  0x38  count x { uint32 offset (from 0x38), uint32 size, uint32 0 }
        then the components, back to back, in table order

A component is a list of records, each `uint32 length` + bytes:

  "att-N"            then N attribute records: name[16] (NUL-padded) + value
  "codesdown-N" ...  then N records, one line of event code each
  ""                 an empty record ends the component

Attribute values are little-endian integers of 1, 2 or 4 bytes, or text with
no terminator. The first component of a page is the page itself (type 121).

Which attributes are text depends on the component, not only on the name:
`dir` is a number on a scrolling text and a folder path on a file browser.
The file itself tells them apart: every text attribute NAME except `objname`
comes with its maximum length in `NAME_maxl` (`txt`) or `NAME_m` (`path`,
`dir`, `filter`, `format`, `txt`, `vvs2`). `Component.is_text` applies that
rule; it matches what Nextion Editor's attribute pane shows as text for all 30
component types of the Intelligent series (see catalog.py).

Signedness also depends on the component: the editor treats 4-byte values
such as `val`, `tim` or `qty` as signed, 2-byte `val`/`maxval`/`minval` (the
slider) as unsigned, and the gauge's 2-byte `up`/`down` as signed.
`Component.is_signed` knows this.

Header byte 0x17 is the keyboard number of a system keyboard page (1 keybdA,
2 keybdB, 3 keybdC, 4 keybdAP) and 0 on ordinary pages. A component's `key`
attribute holds that number (255 = no keyboard), not a page id. The editor
also sets `locked` on the keyboard pages it adds.

Ids. On the display a component is known by its id, and the id is its
position in the page (the page itself is 0): the compiler numbers components
by their order and ignores the stored `id` attribute. Firmware that talks to
the display hard-codes these numbers, so removing a component must not move
the ones after it. `Page.remove_component` therefore leaves a placeholder in
its place: a Variable (type 52) named `_free<id>`, which costs the display one
number and is never drawn. `Page.add_component` appends (a new highest id) or
takes such a free id, and `Page.compact` drops the placeholders and says
which ids moved. The web pane does the same (`dev/CONTRACT.md`, "Stable ids").

The header layout and record structure follow MMMZZZZ/Nextion2Text (MPL-2.0),
https://github.com/MMMZZZZ/Nextion2Text, which reads this format.
"""
import re
import struct

from .checksum import page_checksum
from .code import split_code
from .container import HMIFormatError

HEADER_SIZE = 0x38
TEXT_ENCODING = "latin-1"  # maps every byte, so text survives a round trip

# Attributes that are text on every component that has them. Prefer
# `Component.is_text(name)`: `dir`, `format` and `vvs2` are text on some
# components and numbers on others, so they can't be listed here.
TEXT_ATTRIBUTES = {"objname", "txt", "path", "filter"}

# Attribute names that can hold signed integers. Prefer
# `Component.is_signed(name)`, which also looks at the stored width; this set
# is kept for callers that only know the name.
SIGNED_ATTRIBUTES = {"x", "y", "movex", "movey", "endx", "endy", "val"}

# What `is_signed` goes by. The editor accepts and shows negative numbers for
# these (found by typing -1 into its attribute pane): coordinates always, the
# 4-byte numbers below, and the gauge's 2-byte `up`/`down`.
_SIGNED_ANY_WIDTH = {"x", "y", "movex", "movey", "endx", "endy"}
_SIGNED_4_BYTES = {"val", "lenth", "maxval", "qty", "tim", "stim", "buffsize",
                   "val_x", "val_y", "maxval_x", "maxval_y"}
_SIGNED_2_BYTES = {"up", "down"}

# The attribute holding a text attribute's maximum length: NAME + suffix.
_LENGTH_SUFFIXES = ("_maxl", "_m")

COMPONENT_TYPES = {
    121: "page", 116: "text", 55: "scrolling text", 54: "number", 59: "xfloat",
    98: "button", 53: "dual-state button", 106: "progress bar", 112: "picture",
    113: "crop", 109: "hotspot", 122: "gauge", 0: "waveform", 1: "slider",
    51: "timer", 52: "variable", 56: "checkbox", 57: "radio", 58: "qr code",
    67: "switch", 61: "combo box", 68: "text select", 62: "sltext", 4: "audio",
    60: "external picture", 2: "gmov", 3: "video", 66: "data record",
    63: "file stream", 65: "file browser", 5: "touchcap",
}

VARIABLE_TYPE = 52
_PLACEHOLDER_NAME = re.compile(r"_free[0-9]+\Z")


def placeholder_name(id):
    """What the placeholder that keeps `id` free is called."""
    return "_free%d" % id


def is_placeholder(component):
    """Whether `component` only keeps an id free: a Variable called `_free`
    plus digits (see the module docstring)."""
    return (component.type == VARIABLE_TYPE
            and _PLACEHOLDER_NAME.match(component.name) is not None)


EVENT_NAMES = {
    "codesload": "preinitialize",
    "codesloadend": "postinitialize",
    "codesdown": "touch press",
    "codesup": "touch release",
    "codesunload": "page exit",
    "codestimer": "timer",
    "codesslide": "touch move",
    "codesplayend": "play complete",
}


def _read_records(raw):
    records = []
    position = 0
    while position < len(raw):
        if position + 4 > len(raw):
            raise HMIFormatError("truncated record")
        (length,) = struct.unpack_from("<I", raw, position)
        position += 4
        if position + length > len(raw):
            raise HMIFormatError("record runs past the end of its component")
        records.append(raw[position:position + length])
        position += length
    return records


def _record(data):
    return struct.pack("<I", len(data)) + data


class Component:
    """One component: ordered attributes and ordered event code blocks.

    `attributes` maps name -> raw value bytes; `events` maps the section name
    (`codesdown`, `codesup`, ...) -> list of code lines (str). Use the typed
    helpers below instead of writing raw bytes where one fits.
    """

    def __init__(self, attributes, events):
        self.attributes = attributes
        self.events = events

    @classmethod
    def from_bytes(cls, raw):
        records = _read_records(raw)
        if not records or records[-1] != b"":
            raise HMIFormatError("component doesn't end with an empty record")
        records.pop()

        attributes = None
        events = {}
        i = 0
        while i < len(records):
            section, dash, count = records[i].rpartition(b"-")
            if not dash or not count.isdigit():
                raise HMIFormatError("expected a section header, got %r" % records[i][:32])
            count = int(count)
            body = records[i + 1:i + 1 + count]
            if len(body) != count:
                raise HMIFormatError("section %r is cut short" % section)
            section = section.decode("ascii")
            if section == "att":
                if attributes is not None or i != 0:
                    raise HMIFormatError("misplaced attribute section")
                attributes = {}
                for rec in body:
                    if len(rec) < 16:
                        raise HMIFormatError("attribute record shorter than its name field")
                    name = rec[:16].rstrip(b"\0").decode("ascii")
                    if name in attributes or name.encode("ascii").ljust(16, b"\0") != rec[:16]:
                        raise HMIFormatError("unusual attribute name %r" % rec[:16])
                    attributes[name] = rec[16:]
            else:
                if section in events:
                    raise HMIFormatError("duplicate section %r" % section)
                events[section] = [line.decode(TEXT_ENCODING) for line in body]
            i += 1 + count
        if attributes is None:
            raise HMIFormatError("component has no attributes")
        return cls(attributes, events)

    def to_bytes(self):
        out = [_record(b"att-%d" % len(self.attributes))]
        for name, value in self.attributes.items():
            out.append(_record(name.encode("ascii").ljust(16, b"\0") + value))
        for section, lines in self.events.items():
            out.append(_record(b"%s-%d" % (section.encode("ascii"), len(lines))))
            out.extend(_record(line.encode(TEXT_ENCODING)) for line in lines)
        out.append(_record(b""))
        return b"".join(out)

    # ---- reading -------------------------------------------------------

    def is_text(self, name):
        """Whether attribute `name` holds text on this component (see the
        module docstring for the rule)."""
        return name in TEXT_ATTRIBUTES or any(
            name + suffix in self.attributes for suffix in _LENGTH_SUFFIXES)

    def is_signed(self, name):
        """Whether integer attribute `name` is signed on this component."""
        if name in _SIGNED_ANY_WIDTH:
            return True
        width = len(self.attributes[name])
        return (width == 4 and name in _SIGNED_4_BYTES) or (width == 2 and name in _SIGNED_2_BYTES)

    def limits(self, name):
        """(lowest, highest) value integer attribute `name` can store."""
        bits = 8 * len(self.attributes[name])
        if self.is_signed(name):
            return -(1 << (bits - 1)), (1 << (bits - 1)) - 1
        return 0, (1 << bits) - 1

    def max_length(self, name):
        """The longest text attribute `name` may hold in bytes, or None if
        the component doesn't say."""
        for suffix in _LENGTH_SUFFIXES:
            if name + suffix in self.attributes:
                return int.from_bytes(self.attributes[name + suffix], "little")
        return None

    def get(self, name):
        """The attribute as str (text attributes) or int."""
        value = self.attributes[name]
        if self.is_text(name):
            return value.decode(TEXT_ENCODING)
        return int.from_bytes(value, "little", signed=self.is_signed(name))

    @property
    def name(self):
        return self.get("objname")

    @property
    def id(self):
        return self.get("id")

    @property
    def type(self):
        return self.get("type")

    @property
    def type_name(self):
        return COMPONENT_TYPES.get(self.type, "type %d" % self.type)

    def event_code(self, section):
        return "\n".join(self.events[section])

    # ---- editing -------------------------------------------------------

    def set(self, name, value):
        """Set an existing attribute. Integers keep their stored width; text
        is checked against its maximum length (`txt_maxl`, `path_m`, ...)."""
        if name not in self.attributes:
            raise KeyError("%s has no attribute %r" % (self.name, name))
        if self.is_text(name):
            if not isinstance(value, str):
                raise TypeError("%s is a text attribute" % name)
            data = value.encode(TEXT_ENCODING)
            if name == "objname" and not (0 < len(data) <= 14):
                raise ValueError("objname must be 1 to 14 characters")
            limit = self.max_length(name)
            if limit is not None and len(data) > limit:
                suffix = next(s for s in _LENGTH_SUFFIXES if name + s in self.attributes)
                raise ValueError("%r is longer than %s.%s%s (%d)"
                                 % (value, self.name, name, suffix, limit))
            self.attributes[name] = data
            return
        if isinstance(value, bool) or not isinstance(value, int):
            raise TypeError("%s is an integer attribute" % name)
        width = len(self.attributes[name])
        signed = self.is_signed(name)
        if not signed and value == -1:
            # Colours and picture ids use all-ones for "none"; accept -1 for it.
            value = (1 << (8 * width)) - 1
        try:
            self.attributes[name] = value.to_bytes(width, "little", signed=signed)
        except OverflowError:
            raise ValueError("%d doesn't fit %s.%s (%d byte%s)"
                             % (value, self.name, name, width, "" if width == 1 else "s")) from None

    def move(self, x=None, y=None, w=None, h=None):
        """Change position and/or size, keeping `endx`/`endy` consistent."""
        for attr, value in (("x", x), ("y", y), ("w", w), ("h", h)):
            if value is not None:
                self.set(attr, value)
        self.set("endx", self.get("x") + self.get("w") - 1)
        self.set("endy", self.get("y") + self.get("h") - 1)

    def set_event_code(self, section, code):
        """Replace an event's code. `section` is e.g. `codesup`; the component
        must already have that event. Blank lines are dropped, as the editor
        does."""
        if section not in self.events:
            raise KeyError("%s has no event %r (it has: %s)"
                           % (self.name, section, ", ".join(self.events)))
        self.events[section] = split_code(code)

    def clone(self):
        """An independent copy: changing one doesn't change the other."""
        return Component(dict(self.attributes),
                         {section: list(lines) for section, lines in self.events.items()})

    def __repr__(self):
        return "<%s %r id=%d>" % (self.type_name, self.name, self.id)


class Page:
    def __init__(self, checksum, password, locked, unknown15, version, unknown17,
                 raw_name, reserved, components):
        self.checksum = checksum
        self.password = password
        self.locked = locked
        self.unknown15 = unknown15
        self.version = version
        self.unknown17 = unknown17
        self.raw_name = raw_name
        self.reserved = reserved
        self.components = components

    @classmethod
    def from_bytes(cls, raw):
        if len(raw) < HEADER_SIZE:
            raise HMIFormatError("page shorter than its header")
        (checksum, size, header_size, count, password, locked, unknown15, version,
         unknown17, raw_name, reserved) = struct.unpack_from("<IIIIIBBBB16s16s", raw, 0)
        if size != len(raw) or header_size != HEADER_SIZE:
            raise HMIFormatError("unexpected page header")
        position = HEADER_SIZE + count * 12
        if position > len(raw):
            raise HMIFormatError("component table runs past the page")
        components = []
        for i in range(count):
            offset, length, zero = struct.unpack_from("<III", raw, HEADER_SIZE + i * 12)
            if HEADER_SIZE + offset != position or zero != 0:
                raise HMIFormatError("unexpected component table entry %d" % i)
            components.append(Component.from_bytes(raw[position:position + length]))
            position += length
        if position != len(raw):
            raise HMIFormatError("unexpected bytes after the last component")
        page = cls(checksum, password, locked, unknown15, version, unknown17,
                   raw_name, reserved, components)
        if page.to_bytes() != raw:
            raise HMIFormatError("page doesn't survive a read/write round trip")
        return page

    def to_bytes(self):
        blobs = [c.to_bytes() for c in self.components]
        table = []
        offset = len(blobs) * 12
        for blob in blobs:
            table.append(struct.pack("<III", offset, len(blob), 0))
            offset += len(blob)
        header = struct.pack("<IIIIIBBBB16s16s", 0, HEADER_SIZE + offset,
                             HEADER_SIZE, len(blobs), self.password, self.locked,
                             self.unknown15, self.version, self.unknown17,
                             self.raw_name, self.reserved)
        data = header + b"".join(table) + b"".join(blobs)
        self.checksum = page_checksum(data)
        return struct.pack("<I", self.checksum) + data[4:]

    @property
    def name(self):
        return self.raw_name.split(b"\0", 1)[0].decode(TEXT_ENCODING)

    @name.setter
    def name(self, name):
        """Rename the page: the header and the page component's `objname`."""
        data = name.encode(TEXT_ENCODING)
        if not 0 < len(data) <= 14:
            raise ValueError("a page name must be 1 to 14 characters")
        self.raw_name = data.ljust(16, b"\0")
        if self.components:
            self.components[0].set("objname", name)

    def component(self, name):
        for c in self.components:
            if c.name == name:
                return c
        raise KeyError("page %s has no component %r" % (self.name, name))

    def renumber(self):
        """Make every component's `id` its index in `components`, which is
        what the editor requires; call it after adding, removing or
        reordering components. Placeholders are renamed after the id they
        now keep free. Ids used elsewhere (event code such as `b[3]`, a
        touch capture's `val`) are not followed."""
        if len(self.components) > 256:
            raise ValueError("page %s has %d components; ids only go up to 255"
                             % (self.name, len(self.components)))
        stale = [(index, component) for index, component in enumerate(self.components)
                 if index > 0 and is_placeholder(component)
                 and component.name != placeholder_name(index)]
        if stale:
            moving = {id(component) for _, component in stale}
            staying = {c.name for c in self.components if id(c) not in moving}
            for index, _ in stale:
                if placeholder_name(index) in staying:
                    raise ValueError("page %s: the name %s is taken by a component that "
                                     "isn't the placeholder for that id"
                                     % (self.name, placeholder_name(index)))
        for index, component in enumerate(self.components):
            component.set("id", index)
        for index, component in stale:
            component.set("objname", placeholder_name(index))

    # ---- stable ids ----------------------------------------------------

    def free_ids(self):
        """The ids kept free by placeholders, lowest first."""
        return [index for index, component in enumerate(self.components)
                if index > 0 and is_placeholder(component)]

    def _index_of(self, component):
        if isinstance(component, str):
            component = self.component(component)
        for index, candidate in enumerate(self.components):
            if candidate is component:
                return index
        raise KeyError("page %s doesn't hold that component" % self.name)

    def _id_changes(self, before):
        """[(name, old id, new id)] for the components whose position isn't
        the one in `before` ({id(component): old index}); placeholders are
        nobody and are left out."""
        return [(component.name, before[id(component)], index)
                for index, component in enumerate(self.components)
                if id(component) in before and before[id(component)] != index
                and not is_placeholder(component)]

    def remove_component(self, component, keep_id=True):
        """Remove a component (the object, or its name).

        With `keep_id` (the default) every other component keeps its id: a
        placeholder takes the removed one's place, unless it was the last
        component of the page, where nothing comes after it to keep in place;
        placeholders left at the very end go with it. With `keep_id=False`
        it is taken out and the components after it move down one id.

        Returns the id changes as [(name, old id, new id)]: always empty with
        `keep_id`. Code that names the removed component is not touched and
        no longer compiles. The page's own component can't be removed."""
        index = self._index_of(component)
        if index == 0:
            raise ValueError("the page's own component can't be removed")
        before = {id(c): i for i, c in enumerate(self.components)}
        if keep_id:
            from .catalog import new_component  # catalog imports this module
            placeholder = new_component(VARIABLE_TYPE, placeholder_name(index))
            if "txt" in placeholder.attributes and placeholder.is_text("txt"):
                placeholder.set("txt", "")
            self.components[index] = placeholder
            while len(self.components) > 1 and is_placeholder(self.components[-1]):
                self.components.pop()
        else:
            del self.components[index]
        self.renumber()
        return self._id_changes(before)

    def add_component(self, component, reuse_free=None):
        """Add a component (one this page doesn't hold yet, for example from
        `catalog.new_component` or `Component.clone`) and return its id.

        By default it goes to the end of the page: the highest id, drawn on
        top. `reuse_free` puts it in a free id instead, given as the id or as
        its placeholder's name ("_free5"); the placeholder is dropped and no
        other component moves either way.

        ValueError: the name is already used on this page, the page is full
        (ids go up to 255), or `reuse_free` isn't a free id of this page."""
        if any(component is other for other in self.components):
            raise ValueError("page %s already holds that component" % self.name)
        name = component.name
        if any(other.name == name for other in self.components):
            raise ValueError("page %s already has something called %r" % (self.name, name))
        if reuse_free is None:
            if len(self.components) >= 256:
                raise ValueError("page %s is full; ids only go up to 255" % self.name)
            self.components.append(component)
            index = len(self.components) - 1
        else:
            free = self.free_ids()
            index = next((i for i in free if reuse_free == i
                          or reuse_free == self.components[i].name), None)
            if isinstance(reuse_free, bool) or index is None:
                raise ValueError("page %s has no free id %r (free: %s)"
                                 % (self.name, reuse_free,
                                    ", ".join(str(i) for i in free) or "none"))
            self.components[index] = component
        component.set("id", index)
        return index

    def compact(self):
        """Drop every placeholder, so that the ids run without gaps again.
        This moves the components after the first placeholder; returns those
        changes as [(name, old id, new id)]. Do it only when whatever talks
        to the display can follow."""
        before = {id(c): i for i, c in enumerate(self.components)}
        self.components = [component for index, component in enumerate(self.components)
                           if index == 0 or not is_placeholder(component)]
        self.renumber()
        return self._id_changes(before)

    def __repr__(self):
        return "<Page %r, %d components>" % (self.name, len(self.components))
