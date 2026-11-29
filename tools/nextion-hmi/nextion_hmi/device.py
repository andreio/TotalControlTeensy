"""
The device settings of a project: display model, display direction and
character encoding. What Nextion Editor offers for them, where a project
keeps them, and what changing one does to the rest of the project.

Everything here was read from Nextion Editor 1.68.2 by `dev/harvest_models.py`
(the table in `catalog_data/models.json`) and by changing one setting at a
time in the editor's Device dialog and comparing the files (the effects).

Where the settings are
----------------------
main.HMI (see project.py for the whole header):

  0x0b  uint8   series: 0 Basic, 1 Enhanced, 3 Intelligent, 6 Edge,
                100 Discovery. It is the number in the Name of the series'
                tile in the dialog.
  0x0c  uint8   direction: 0, 1 (90), 2 (180), 3 (270)
  0x0d  uint8   character encoding, by a code of the editor's own (1 ascii,
                2 gb2312, 3 iso-8859-1, ... 0x18 utf-8; the table has all 24)
  0x10  uint32  model id. No formula: the table holds the id the editor wrote
                for each model. The id does not depend on the direction.

Three more places follow the settings:

  * Every page's own component (the first one) holds the screen size in `w`
    and `h` (`endx`, `endy`): the model's resolution, turned for 90 and 270.
  * Page header byte 0x2b (the fourth byte of what page.py calls `reserved`)
    is the encoding the page's event code is written in, by the same code as
    main.HMI 0x0d; 0 in pages last saved by editors before 1.68.2. The editor
    reads a page's code in the encoding its header names (the project's if 0)
    and writes it in the project's when it saves the page.
  * Every font (`N.zi`) and every picture (`N.i`) says which direction it is
    stored for: 0x0a + direction, in byte 3 of a font and byte 0 of a picture.
    A font for 90, 180 or 270 holds each glyph's bitmap turned clockwise by
    that angle (for 90 and 270 it is then `height` pixels wide), coded as
    before; the glyph records keep the upright advance and overhangs.

What the Device dialog does to an open project
----------------------------------------------
  model      main.HMI 0x10 and 0x0b, nothing else. No component is moved,
             scaled or cut off, and nothing is converted for another series:
             what the new series lacks is reported by the compiler ("...
             Out of range"). Each page's own size changes when the editor
             next saves that page.
  direction  main.HMI 0x0c, and every font is turned (`rotate_font`: byte for
             byte what the editor writes, checked on 72 fonts over the three
             turns and back, among them a font of 54880 glyphs and fonts of
             random bitmaps). Pages as for the model: only their own size,
             when next saved. Turning back gives the original fonts.
  encoding   main.HMI 0x0d, and the code of every event and Program.s (not
             the macros, which keep their bytes) is rewritten from the old
             encoding into the new one. A character the new one lacks becomes
             "?" or, in most encodings, a plain look-alike ("z" for
             "\u017e"); `catalog_data/encodings.json` has what the editor
             writes for every character up to U+FFFF in each encoding. Text
             held in attributes (`txt`, `path`, ...) keeps its bytes. Every
             page is saved with the new encoding in its header.
  When the screen size changes and the project has keyboard pages, the editor
  says "Please reset system page to avoid on-screen keyboard layout error".

`change` does the same, with these differences: every page's own size is set
at once (the pane and `hmi` go by it), and the encoding byte of a page header
is only changed where a page already has one.

What the editor does when it opens a project
--------------------------------------------
Fonts and pictures stored for another direction, and pictures stored in
another series' coding, are converted when the editor opens the project, and
written straight into the file. So a picture or font added here in the
upright form to a turned project is right after the editor's next open (and
in every compile, which opens a copy). `change` therefore leaves pictures
alone, as the dialog does.

When two copies of the entry table differ (container.py), the editor goes by
the second one, at 0x80000: a file copied while the editor still had it open
showed the old model.
"""
import functools
import json
import struct
from pathlib import Path

from .checksum import main_checksum
from .container import HMIFormatError

DATA = Path(__file__).resolve().parent / "catalog_data"

SERIES_AT, DIRECTION_AT, ENCODING_AT, MODEL_AT = 0x0B, 0x0C, 0x0D, 0x10
DIRECTIONS = (0, 90, 180, 270)
UPRIGHT = 0x0A        # byte 3 of a font, byte 0 of a picture: 0x0a + direction
PAGE_TYPE = 121
# Python's name for each of the editor's encodings, for reading text. Writing
# goes through `encoding_tables()`, which has, per encoding, the Python codec
# closest to what the editor writes and every character where the editor
# writes something else.
CODECS = {
    "ascii": "ascii", "iso-8859-1": "latin-1", "gb2312": "gbk", "ks_c_5601-1987": "cp949",
    "big5": "cp950", "windows-1255": "cp1255", "windows-1256": "cp1256", "windows-1257": "cp1257",
    "windows-1258": "cp1258", "windows-874": "cp874", "koi8-r": "koi8-r", "shift-jis": "cp932",
    "iso-8859-2": "iso8859-2", "iso-8859-3": "iso8859-3", "iso-8859-4": "iso8859-4",
    "iso-8859-5": "iso8859-5", "iso-8859-6": "iso8859-6", "iso-8859-7": "iso8859-7",
    "iso-8859-8": "iso8859-8", "iso-8859-9": "iso8859-9", "iso-8859-11": "iso8859-11",
    "iso-8859-13": "iso8859-13", "iso-8859-15": "iso8859-15", "utf-8": "utf-8",
}
# The library, the server and the pane keep text as one character per byte
# (Latin-1). That is exactly right in these encodings; in the others only
# ASCII characters are what they look like.
BYTE_ENCODINGS = ("ascii", "iso-8859-1")


# ---- the table ----------------------------------------------------------------

@functools.lru_cache(maxsize=None)
def table():
    """`catalog_data/models.json` as harvested: {"source", "series",
    "directions", "encodings", "defaults", "flags", "new"}."""
    with open(DATA / "models.json", encoding="utf-8") as f:
        return json.load(f)


def series():
    """The series in the dialog's order: [{"code", "name", "note",
    "models": [...]}]; each model as in `models()`."""
    return [{"code": s["code"], "name": s["name"], "note": s["note"],
             "models": [_model(s, m) for m in s["models"]]} for s in table()["series"]]


def _model(s, m):
    return {"name": m["name"], "id": m["id"], "series": s["name"], "seriesCode": s["code"],
            "inch": m["inch"], "width": m["width"], "height": m["height"],
            "flash": m["flash"], "ram": m["ram"], "frequency": m["frequency"]}


def models():
    """Every model the editor offers: [{"name" (the part number), "id"
    (main.HMI 0x10), "series", "seriesCode", "inch" (the diagonal, as text),
    "width", "height" (the resolution at direction 0), "flash", "ram" (bytes),
    "frequency"}]."""
    return [m for s in series() for m in s["models"]]


def model_by_id(model_id):
    """The model with this id, or None."""
    for model in models():
        if model["id"] == model_id:
            return model
    return None


def find_model(key):
    """A model by part number or id. The part number may lack its suffix
    ("NX4827P043" for "NX4827P043_011") and its case doesn't matter.
    KeyError, with the near misses, if it names none or several."""
    if isinstance(key, dict) and "id" in key:
        key = key["id"]
    if isinstance(key, int) and not isinstance(key, bool):
        model = model_by_id(key)
        if model is None:
            raise KeyError("no display model has the id 0x%08x" % key)
        return model
    wanted = str(key).strip().upper()
    every = models()
    exact = [m for m in every if m["name"].upper() == wanted]
    found = exact or [m for m in every if wanted and m["name"].upper().split("_")[0] == wanted]
    if len(found) == 1:
        return found[0]
    near = [m["name"] for m in every if wanted and wanted in m["name"].upper()]
    raise KeyError("no display model is called %r%s (`hmi models` lists them)"
                   % (key, "; did you mean %s?" % ", ".join(near) if near else ""))


def model_label(model):
    """'NX4827P043_011 (Intelligent 4.3", 480x272)'"""
    return '%s (%s %s", %dx%d)' % (model["name"], model["series"], model["inch"],
                                   model["width"], model["height"])


def model_names():
    """{model id: label} for every model: what project.MODELS is made of."""
    return {m["id"]: model_label(m) for m in models()}


def encodings():
    """The encodings in the dialog's order: [{"name", "code" (main.HMI 0x0d),
    "codec" (Python's name for it, for reading), "bytes" (True where one
    byte is one character and Latin-1 text is exact)}]."""
    return [{"name": e["name"], "code": e["code"], "codec": CODECS.get(e["name"]),
             "bytes": e["name"] in BYTE_ENCODINGS} for e in table()["encodings"]]


def default_encoding():
    """The encoding the editor preselects for a new project."""
    return table()["defaults"]["encoding"]


def encoding_code(name):
    """The code of an encoding by the editor's name for it (case ignored);
    ValueError if the editor offers none of that name."""
    wanted = str(name).strip().lower()
    for encoding in table()["encodings"]:
        if encoding["name"] == wanted:
            return encoding["code"]
    raise ValueError("the editor has no character encoding called %r (it has: %s)"
                     % (name, ", ".join(e["name"] for e in table()["encodings"])))


def encoding_name(code):
    """The editor's name for an encoding code, or None."""
    for encoding in table()["encodings"]:
        if encoding["code"] == code:
            return encoding["name"]
    return None


def direction_index(direction):
    """0..3 for 0, 90, 180, 270; ValueError otherwise."""
    if isinstance(direction, bool) or direction not in DIRECTIONS:
        raise ValueError("the display direction is 0, 90, 180 or 270, not %r" % (direction,))
    return DIRECTIONS.index(direction)


def screen_size(model, direction=0):
    """(width, height) of the screen: the model's resolution, turned for 90
    and 270."""
    size = (model["width"], model["height"])
    return size[::-1] if direction_index(direction) % 2 else size


# ---- fonts for a turned display -------------------------------------------------
# The glyph coding is described in fonts.py. A glyph is one mode byte and then
# codes; the editor re-codes a turned bitmap with the encoders below, which
# were found by comparing: its output for 222,484 glyphs of the sample fonts
# in the four directions, and for fonts of random bitmaps made for the purpose.

def _decode_tables():
    grey, mono = [], []
    for b in range(0x100):
        if b < 0x80:
            shared = (bytes(b & 31) if b < 0x20 else b"\x07" * (b & 31) if b < 0x40
                      else bytes(b & 31) + b"\x07" * (1 + (b >> 5 & 1)))
            grey.append(shared)
            mono.append(shared)
        else:
            grey.append(bytes(b >> 3 & 7) + bytes((b & 7,)) if b < 0xC0
                        else bytes((b >> 3 & 7, b & 7)))
            mono.append(bytes(b & 31) + b"\x07" * (3 + (b >> 5 & 1)) if b < 0xC0
                        else bytes(b >> 3 & 7) + b"\x07" * (b & 7))
    return {1: mono, 3: grey}


_LEVELS = _decode_tables()     # mode -> the pixels (levels 0..7) each code stands for


def _encode_grey(pixels):
    """Mode 3, the editor's way. In reading order: a run of clear pixels takes
    the single grey pixel after it along if the run is at most 7 long and the
    grey one is not followed by its like (10nnnaaa), or the one or two solid
    pixels after it if that is all of them (010nnnnn, 011nnnnn); else it goes
    alone, 31 at a time. A solid run goes alone, except a single solid pixel
    before a grey one, which pairs with it. A grey pixel pairs with whatever
    follows (11aaabbb); the very last pixel alone is 10000aaa."""
    out = bytearray()
    i, n = 0, len(pixels)
    while i < n:
        value = pixels[i]
        run = 1
        while i + run < n and pixels[i + run] == value:
            run += 1
        if value == 0:
            after = pixels[i + run] if i + run < n else None
            if after == 7:
                solid = 1
                while i + run + solid < n and pixels[i + run + solid] == 7:
                    solid += 1
                if run <= 31 and solid <= 2:
                    out.append((0x40 if solid == 1 else 0x60) | run)
                    i += run + solid
                    continue
            elif after is not None and run <= 7 and not (
                    i + run + 1 < n and pixels[i + run + 1] == after):
                out.append(0x80 | run << 3 | after)
                i += run + 1
                continue
            count = min(run, 31)
            out.append(count)
            i += count
        elif value == 7:
            if run == 1 and i + 1 < n and pixels[i + 1] != 0:
                out.append(0xF8 | pixels[i + 1])
                i += 2
            else:
                count = min(run, 31)
                out.append(0x20 | count)
                i += count
        elif i + 1 < n:
            out.append(0xC0 | value << 3 | pixels[i + 1])
            i += 2
        else:
            out.append(0x80 | value)
            i += 1
    return bytes(out)


def _encode_mono(pixels):
    """Mode 1, the editor's way: a run of at most 31 clear pixels takes the
    whole solid run after it along if that is 1 to 4 long (010nnnnn, 011nnnnn,
    100nnnnn, 101nnnnn), or 5 to 7 long after at most 7 clear ones (11nnnsss);
    everything else is plain runs, 31 at a time."""
    out = bytearray()
    i, n = 0, len(pixels)
    while i < n:
        value = pixels[i]
        run = 1
        while i + run < n and pixels[i + run] == value:
            run += 1
        if value == 0:
            if run <= 31 and i + run < n:
                solid = 1
                while i + run + solid < n and pixels[i + run + solid] == 7:
                    solid += 1
                if solid <= 4:
                    out.append((0x40, 0x60, 0x80, 0xA0)[solid - 1] | run)
                    i += run + solid
                    continue
                if solid <= 7 and run <= 7:
                    out.append(0xC0 | run << 3 | solid)
                    i += run + solid
                    continue
            count = min(run, 31)
            out.append(count)
            i += count
        else:
            count = min(run, 31)
            out.append(0x20 | count)
            i += count
    return bytes(out)


_ENCODERS = {1: _encode_mono, 3: _encode_grey}


def _turn(pixels, width, height, turns):
    """A width x height bitmap in reading order, turned clockwise by `turns`
    quarter turns (the result of an odd number is height wide)."""
    if turns == 0:
        return pixels
    if turns == 2:
        return pixels[::-1]
    rows = [pixels[y * width:(y + 1) * width] for y in range(height)]
    if turns == 1:
        rows.reverse()                       # column x, read bottom to top, is the new row x
        return b"".join(bytes(row[x] for row in rows) for x in range(width))
    return b"".join(bytes(row[x] for row in rows) for x in range(width - 1, -1, -1))


def font_direction(zi_data):
    """The direction (0, 90, 180, 270) a font's bitmaps are stored for."""
    if len(zi_data) < 0x2C or zi_data[0] != 0x04 or not 0 <= zi_data[3] - UPRIGHT < 4:
        raise HMIFormatError("that isn't a font this library knows the direction of")
    return DIRECTIONS[zi_data[3] - UPRIGHT]


def rotate_font(zi_data, direction):
    """The font (an `N.zi` entry) stored for `direction` (0, 90, 180, 270):
    what the editor's Device dialog makes of it. Glyphs keep their coding
    mode. Two details of the editor's writer are followed: the glyph data
    starts at the next multiple of 8 after the glyph table (counted from the
    table's start), and the glyph with code 0 is not written again (its
    record keeps its length and points at the table's end, as in the editor's
    own big fonts). HMIFormatError for a font whose glyphs can't be decoded."""
    zi_data = bytes(zi_data)
    turns = (direction_index(direction) - direction_index(font_direction(zi_data))) % 4
    if turns == 0:
        return zi_data
    sideways = (zi_data[3] - UPRIGHT) % 2 == 1
    height = zi_data[7]
    count, = struct.unpack_from("<I", zi_data, 0x0C)
    table_at = 0x2C + zi_data[0x11]
    table_size = count * 10
    if table_at + table_size > len(zi_data):
        raise HMIFormatError("the font's glyph table runs past its end")
    records = bytearray()
    body = bytearray(-table_size % 8)
    for code, advance, left, right, low, high, length in struct.iter_unpack(
            "<HBBBHBH", zi_data[table_at:table_at + table_size]):
        if code == 0:
            records += struct.pack("<HBBB", code, advance, left, right) \
                + table_size.to_bytes(3, "little") + struct.pack("<H", length)
            continue
        start = table_at + (low | high << 16)
        if length < 1 or start + length > len(zi_data):
            raise HMIFormatError("glyph 0x%04x of the font lies outside the entry" % code)
        mode = zi_data[start]
        levels = _LEVELS.get(mode)
        if levels is None:
            raise HMIFormatError("glyph 0x%04x has the unknown mode 0x%02x" % (code, mode))
        width = left + advance + right
        pixels = b"".join(map(levels.__getitem__, zi_data[start + 1:start + length]))
        if len(pixels) != width * height:
            raise HMIFormatError("glyph 0x%04x decodes to %d pixels, expected %d x %d"
                                 % (code, len(pixels), width, height))
        stored = (height, width) if sideways else (width, height)
        data = bytes((mode,)) + _ENCODERS[mode](_turn(pixels, stored[0], stored[1], turns))
        if len(data) > 0xFFFF:
            raise HMIFormatError("glyph 0x%04x is too big once turned" % code)
        offset = table_size + len(body)
        records += struct.pack("<HBBB", code, advance, left, right) \
            + offset.to_bytes(3, "little") + struct.pack("<H", len(data))
        body += data
    out = bytearray(zi_data[:table_at]) + records + body
    out[3] = UPRIGHT + direction_index(direction)
    struct.pack_into("<I", out, 0x14, len(out) - 0x2C)
    return bytes(out)


def upright_font(zi_data):
    """The font as stored for direction 0, which is the form fonts.py decodes.
    Data that isn't a turned font is returned as it is."""
    try:
        if font_direction(zi_data) == 0:
            return zi_data
    except HMIFormatError:
        return zi_data
    return _upright(bytes(zi_data))


@functools.lru_cache(maxsize=12)
def _upright(zi_data):
    # Kept: a server asks for the same font again after every save, and a
    # font of tens of thousands of glyphs takes seconds to turn.
    return rotate_font(zi_data, 0)


# ---- reading and changing a project's settings ------------------------------------

def _settings(project):
    entry = project.container.find("main.HMI")
    if entry is None or len(entry.data) < 0x60:
        raise HMIFormatError("no usable main.HMI entry")
    return entry


def read(project):
    """The project's device settings: {"model" (as in `models()`, or None for
    an id the table lacks), "modelId", "series", "seriesCode", "direction" (0,
    90, 180, 270), "encoding" (the editor's name, or None for an unknown
    code), "encodingCode", "width", "height" (the screen in that direction;
    None for an unknown model)}."""
    data = _settings(project).data
    model_id, = struct.unpack_from("<I", data, MODEL_AT)
    model = model_by_id(model_id)
    direction = DIRECTIONS[data[DIRECTION_AT]] if data[DIRECTION_AT] < 4 else None
    names = {s["code"]: s["name"] for s in table()["series"]}
    size = screen_size(model, direction) if model and direction is not None else (None, None)
    return {"model": model, "modelId": model_id, "series": names.get(data[SERIES_AT]),
            "seriesCode": data[SERIES_AT], "direction": direction,
            "encoding": encoding_name(data[ENCODING_AT]), "encodingCode": data[ENCODING_AT],
            "width": size[0], "height": size[1]}


@functools.lru_cache(maxsize=None)
def encoding_tables():
    """`catalog_data/encodings.json`: what the editor writes for every
    character of the Basic Multilingual Plane in each encoding, as the Python
    codec closest to it plus the characters where it differs (harvested by
    `dev/harvest_models.py --tables`). None without the file."""
    try:
        with open(DATA / "encodings.json", encoding="utf-8") as f:
            return json.load(f)
    except OSError:
        return None


@functools.lru_cache(maxsize=None)
def _writer(name):
    """(Python codec, {character: bytes the editor writes instead})."""
    tables = encoding_tables()
    if tables is None or name not in tables["encodings"]:
        return CODECS[name], {}
    entry = tables["encodings"][name]
    instead = {}
    for first, count, start, step in entry["runs"]:
        value = int.from_bytes(bytes.fromhex(start), "big")
        for index in range(count):
            instead[chr(first + index)] = (value + step * index).to_bytes(len(start) // 2, "big")
    return entry["codec"], instead


def transcode(text, old, new):
    """Code held as one character per byte (the library's way), rewritten
    from the encoding `old` into `new` (the editor's names) as the editor
    rewrites it. Returns (text, lost): `lost` counts the characters that
    `new` can't write and that became "?" or, where the editor has one, a
    plain look-alike ("z" for "\u017e").

    Writing follows the editor for every character up to U+FFFF (see
    `encoding_tables`); a character beyond becomes "??" outside utf-8, as in
    the editor. Reading `old` uses Python's table of that name, which is the
    editor's for utf-8, ascii and iso-8859-1 and was not compared for the
    others."""
    if text.isascii() or old == new:
        return text, 0
    for name in (old, new):
        if name not in CODECS:
            raise ValueError("this library has no table for the encoding %r" % (name,))
    raw = text.encode("latin-1")
    if old == "ascii":
        decoded = "".join(chr(byte) if byte < 0x80 else "?" for byte in raw)
    else:
        decoded = raw.decode(CODECS[old], "replace")
    if new == "utf-8":
        return decoded.encode("utf-8").decode("latin-1"), decoded.count("\ufffd")
    codec, instead = _writer(new)
    out = bytearray()
    lost = 0
    for character in decoded:
        if character < "\x80":
            out += character.encode("ascii")
            continue
        if character > "\uffff":
            written = b"??"
        elif character in instead:
            written = instead[character]
        else:
            try:
                written = character.encode(codec)
            except UnicodeEncodeError:
                written = b"?"
        lost += written.isascii()
        out += written
    return out.decode("latin-1"), lost


def _own(page):
    return page.components[0] if page.components and page.components[0].type == PAGE_TYPE else None


def _outside(project, width, height):
    """{"page.component": wholly} for the components that don't lie wholly on
    a width x height screen; `wholly` is True for one that is off it entirely."""
    out = {}
    for page in project.pages.values():
        for component in page.components[1:]:
            if not all(name in component.attributes for name in ("x", "y", "w", "h")):
                continue
            x, y, w, h = (component.get(name) for name in ("x", "y", "w", "h"))
            if x < 0 or y < 0 or x + w > width or y + h > height:
                out["%s.%s" % (page.name, component.name)] = (
                    x >= width or y >= height or x + w <= 0 or y + h <= 0)
    return out


def _listed(names, limit=8):
    names = list(names)
    more = len(names) - limit
    return ", ".join(names[:limit]) + (" and %d more" % more if more > 0 else "")


def _count(number, word, plural=None):
    return "%d %s" % (number, word if number == 1 else plural or word + "s")


def change(project, model=None, direction=None, encoding=None, apply=True):
    """Change the display model, direction and/or character encoding of an
    open project the way the editor's Device dialog does (module docstring).
    `model` is a part number, an id or a model dict; `direction` 0, 90, 180
    or 270; `encoding` one of the editor's names. None leaves a setting.

    Returns {"changes": [...], "warnings": [...], "device": {...}}: sentences
    on what was changed, sentences on what the change leaves for the user to
    put right, and the settings afterwards (as `read`). With `apply` False
    nothing is changed and the answer says what would be (fonts are then not
    turned, so a font that can't be is only found when applying).

    ValueError for a model, direction or encoding the editor doesn't offer,
    and where the change needs the project's present model or encoding and
    the table doesn't know it."""
    entry = _settings(project)
    before = read(project)
    after = dict(before)
    if model is not None:
        found = find_model(model)
        after.update(model=found, modelId=found["id"], series=found["series"],
                     seriesCode=found["seriesCode"])
    if direction is not None:
        after["direction"] = DIRECTIONS[direction_index(direction)]
    if encoding is not None:
        after["encodingCode"] = encoding_code(encoding)
        after["encoding"] = encoding_name(after["encodingCode"])
    model_changes = after["modelId"] != before["modelId"]
    direction_changes = after["direction"] != before["direction"]
    encoding_changes = after["encodingCode"] != before["encodingCode"]
    changes, warnings = [], []
    pages = list(project.pages.values())

    # ---- model and direction: the screen ----
    if model_changes or direction_changes:
        if after["direction"] is None:
            raise ValueError("the project's display direction (%d) is not one the editor "
                             "offers; choose one" % entry.data[DIRECTION_AT])
        if after["model"] is None:
            raise ValueError("this project's display model (id 0x%08x) is not in the table, so "
                             "the screen size in another direction can't be told; choose a "
                             "model too" % before["modelId"])
        size = screen_size(after["model"], after["direction"])
        after["width"], after["height"] = size
    if model_changes:
        changes.append("Display model: %s instead of %s."
                       % (model_label(after["model"]), model_label(before["model"]) if before["model"]
                          else "an unknown model (id 0x%08x)" % before["modelId"]))
        if before["seriesCode"] != after["seriesCode"]:
            warnings.append(
                "The project moves from the %s series to the %s series. Nothing is converted "
                "(Nextion Editor converts nothing either): components and attributes the %s "
                "series doesn't have stay in the pages, and the compiler names them. Pictures "
                "are stored again in the new series' coding when Nextion Editor next opens the "
                "project." % (before["series"] or "unknown", after["series"], after["series"]))
    if direction_changes:
        changes.append("Display direction: %d\u00b0 instead of %s\u00b0."
                       % (after["direction"], "?" if before["direction"] is None else before["direction"]))
        fonts = [project.container.find(name) for kind, name in project.resources() if kind == "zi"]
        fonts = [font for font in fonts if font is not None]
        left = []
        if apply:
            for font in fonts:
                try:
                    font.data = rotate_font(font.data, after["direction"])
                except HMIFormatError:
                    left.append(font.name)
        if len(fonts) > len(left):
            changes.append("%s stored again for %d\u00b0, as the display needs %s."
                           % (_count(len(fonts) - len(left), "font"), after["direction"],
                              "it" if len(fonts) - len(left) == 1 else "them"))
        if left:
            warnings.append("%s (%s) could not be turned here; Nextion Editor does it when it "
                            "next opens the project." % (_count(len(left), "font"), _listed(left)))
        if any(kind == "i" for kind, _ in project.resources()):
            changes.append("Pictures are stored for the new direction when Nextion Editor next "
                           "opens the project, and in every compile. Nothing to do.")
    if model_changes or direction_changes:
        stored = [(own.get("w"), own.get("h")) for own in map(_own, pages) if own is not None]
        old_size = stored[0] if stored else size
        if any(page_size != size for page_size in stored):
            changes.append("Screen: %d \u00d7 %d pixels instead of %d \u00d7 %d. Every page is "
                           "that size now; no component is moved or resized."
                           % (size + tuple(old_size)))
            was = _outside(project, *old_size)
            now = {name: wholly for name, wholly in _outside(project, *size).items()
                   if was.get(name) != wholly}
            gone = [name for name, wholly in now.items() if wholly]
            partly = [name for name, wholly in now.items() if not wholly]
            if gone:
                warnings.append("%s off the screen now: %s."
                                % (_count(len(gone), "component is", "components are"), _listed(gone)))
            if partly:
                warnings.append("%s over the edge of the screen now: %s."
                                % (_count(len(partly), "component reaches", "components reach"),
                                   _listed(partly)))
            keyboards = [page.name for page in pages if getattr(page, "unknown17", 0)]
            if keyboards:
                one = len(keyboards) == 1
                warnings.append(
                    "The keyboard page%s %s %s laid out for %d \u00d7 %d. Delete %s and add %s "
                    "again (Nextion Editor says: \"Please reset system page to avoid on-screen "
                    "keyboard layout error\")."
                    % ("" if one else "s", _listed(keyboards), "was" if one else "were",
                       old_size[0], old_size[1], "it" if one else "them", "it" if one else "them"))
            if apply:
                for page in pages:
                    own = _own(page)
                    if own is not None:
                        own.move(x=0, y=0, w=size[0], h=size[1])

    # ---- the encoding ----
    if encoding_changes:
        if before["encoding"] is None:
            raise ValueError("the project's character encoding (code %d) is not one the editor "
                             "offers, so its code can't be rewritten" % before["encodingCode"])
        new = after["encoding"]
        changes.append("Character encoding: %s instead of %s." % (new, before["encoding"]))
        lost_in = []
        rewritten = [0]

        def convert(text, source, where):
            new_text, lost = transcode(text, source, new)
            rewritten[0] += new_text != text
            if lost:
                lost_in.append(where)
            return new_text

        for page in pages:
            source = encoding_name(page.reserved[3]) or before["encoding"]
            for component in page.components:
                for section, lines in component.events.items():
                    new_lines = [convert(line, source, "%s.%s %s line %d"
                                         % (page.name, component.name, section, number))
                                 for number, line in enumerate(lines, 1)]
                    if apply:
                        component.events[section] = new_lines
            if apply and page.reserved[3]:
                page.reserved = page.reserved[:3] + bytes((after["encodingCode"],)) + page.reserved[4:]
        program = project.container.find("Program.s")
        if program is not None:
            new_lines = [convert(line, before["encoding"], "Program.s line %d" % number)
                         for number, line in enumerate(program.data.decode("latin-1").split("\n"), 1)]
            if apply:
                program.data = "\n".join(new_lines).encode("latin-1")
        if rewritten[0]:
            changes.append("%s of code with characters beyond ASCII rewritten in %s."
                           % (_count(rewritten[0], "line"), new))
        if lost_in:
            warnings.append("Characters that %s can't write became \"?\" or a plain look-alike "
                            "letter, as Nextion Editor writes them, in: %s." % (new, _listed(lost_in)))
        texts = ["%s.%s.%s" % (page.name, component.name, name)
                 for page in pages for component in page.components
                 for name, value in component.attributes.items()
                 if name != "objname" and component.is_text(name) and not value.isascii()]
        if texts:
            warnings.append("Text kept in attributes is not converted (Nextion Editor leaves it "
                            "too): %s still hold%s %s bytes. Type the text again."
                            % (_listed(texts), "s" if len(texts) == 1 else "", before["encoding"]))
        macros = project.container.find("comcode.sn")
        if macros is not None and not macros.data.isascii():
            warnings.append("The macros hold characters beyond ASCII. Macros keep their bytes "
                            "(Nextion Editor leaves them too); type those characters again.")
        other = sorted({font["encoding"] for font in project.fonts()
                        if font["encoding"] and font["encoding"] not in (new, "ascii")})
        if other and new != "ascii":
            warnings.append("The project's fonts are made for %s. A font reads the bytes of a "
                            "text in its own encoding, whatever the project says; text beyond "
                            "ASCII needs a font made for %s." % (_listed(other), new))

    if apply and (model_changes or direction_changes or encoding_changes):
        data = bytearray(entry.data)
        struct.pack_into("<I", data, MODEL_AT, after["modelId"])
        data[SERIES_AT] = after["seriesCode"]
        data[DIRECTION_AT] = direction_index(after["direction"]) if after["direction"] is not None \
            else data[DIRECTION_AT]
        data[ENCODING_AT] = after["encodingCode"]
        struct.pack_into("<I", data, 0, main_checksum(data))
        entry.data = bytes(data)
    return {"changes": changes, "warnings": warnings, "device": after}
