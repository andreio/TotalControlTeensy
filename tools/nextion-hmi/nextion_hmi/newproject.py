"""
A new project, as Nextion Editor's File > New makes one.

What the editor writes (1.68.2; every model, direction and encoding it offers
was tried by `dev/harvest_models.py`, 139 projects):

  * Three entries, in this order: `Program.s` (the editor's default startup
    script, the same for every choice), `0.pa` (one empty page called
    `page0`) and `main.HMI`. No fonts, no pictures, and no `comcode.sn`: the
    macro entry appears when the editor first saves the project.
  * `main.HMI` is the 0x60-byte header and one resource record ("pa",
    "0.pa"). The choices set the series (0x0b), the direction (0x0c), the
    encoding (0x0d) and the model id (0x10); the two "Ignore ... resources at
    compile time" boxes, the only ones of the dialog's Project tab that can
    be ticked for a new project, set 0x27 (pictures) and 0x26 (libraries).
    Every other byte is the same in all of them (see device.py, project.py).
  * The page is the same for every model and series but for three things: its
    own component's size (`w`, `h`, `endx`, `endy`: the screen in the chosen
    direction), and header byte 0x2b, the encoding.
  * The container: the data starts at 0x700000, the entry table is written
    twice (0x0 and 0x80000), `ff ff ff ff` stands at 0x380000 and "ver21234"
    just before the data. The three bytes after each entry's deleted flag
    (unidentified, see container.py) were the same in every project made:
    `02 00 00`, `bf 22 00`, `00 00 00`.

`new_project` writes exactly that: for the same choices its file is byte for
byte the editor's (tests/test_newproject.py holds the hashes of editor-made
files). The editor's dialog has no default direction (it asks for one); here
it is 0.

Beyond the editor: `starter_font=True` adds the small ASCII font the editor
itself brings along with its keyboard pages (16 pixels high, 95 characters),
stored for the project's direction. The editor's new project has no font at
all, and a text component then doesn't compile ("Invalid Font ID").
"""
import struct

from . import device
from .checksum import main_checksum, table_checksum
from .container import BACKUP_TABLE_OFFSET, ENTRY_SIZE, Container
from .page import Page
from .project import SETTINGS_HEADER_SIZE, Project

MARKER_AT, MARKER = 0x380000, b"\xff\xff\xff\xff"
VERSION_MARK = b"ver21234"
STARTER_FONT = "fonts/16ascii-ascii-68f148b6.zi"


def _container(entries, data_start, pads):
    """The bytes of a new file holding `entries` ([(name, data)])."""
    table = [struct.pack("<I", len(entries))]
    offset = data_start
    for (name, data), pad in zip(entries, pads):
        table.append(struct.pack("<16sIIB3s", name.encode("ascii"), offset, len(data), 0, pad))
        offset += len(data)
    table = b"".join(table)
    table += struct.pack("<I", table_checksum(table))
    header = bytearray(data_start)
    header[:len(table)] = table
    header[BACKUP_TABLE_OFFSET:BACKUP_TABLE_OFFSET + len(table)] = table
    header[MARKER_AT:MARKER_AT + len(MARKER)] = MARKER
    header[data_start - len(VERSION_MARK):] = VERSION_MARK
    assert len(table) == 4 + len(entries) * ENTRY_SIZE + 4
    return bytes(header) + b"".join(data for _, data in entries)


def starter_font_data():
    """The font `new_project(starter_font=True)` adds, as a `.zi` file for
    direction 0."""
    return (device.DATA / STARTER_FONT).read_bytes()


def new_project(model, direction=0, encoding=None, starter_font=False,
                ignore_pictures=False, ignore_libraries=False):
    """A new project for the display `model` (a part number such as
    "NX4827P043_011", a model id, or a dict from `device.models()`), shown in
    `direction` (0, 90, 180 or 270), with text in `encoding` (one of the
    editor's names; None is the editor's own default, iso-8859-1).

    It holds what the editor's File > New writes: one empty page `page0` of
    the screen's size and the editor's default startup script. Save it with
    `Project.save(path)`. KeyError for an unknown model, ValueError for a
    direction or encoding the editor doesn't offer.

    `starter_font` adds one small ASCII font, so that text can be shown
    before a font of your own is made (see the module docstring).
    `ignore_pictures` and `ignore_libraries` are the dialog's two "Ignore ...
    resources at compile time" boxes."""
    table = device.table()
    new = table["new"]
    found = device.find_model(model)
    turn = device.direction_index(direction)
    code = device.encoding_code(encoding or device.default_encoding())
    width, height = device.screen_size(found, direction)

    page = Page.from_bytes((device.DATA / new["page"]).read_bytes())
    page.components[0].move(x=0, y=0, w=width, h=height)
    page.reserved = page.reserved[:3] + bytes((code,)) + page.reserved[4:]

    main = bytearray(bytes.fromhex(new["main"]))
    main[device.SERIES_AT] = found["seriesCode"]
    main[device.DIRECTION_AT] = turn
    main[device.ENCODING_AT] = code
    struct.pack_into("<I", main, device.MODEL_AT, found["id"])
    for flag, wanted in (("ignorePictures", ignore_pictures), ("ignoreLibraries", ignore_libraries)):
        main[table["flags"][flag]["offset"]] = 1 if wanted else 0
    struct.pack_into("<I", main, 0x1C, 1)
    assert len(main) == SETTINGS_HEADER_SIZE
    main += struct.pack("<8s8s", b"pa", b"0.pa")
    struct.pack_into("<I", main, 0, main_checksum(main))

    data = {"Program.s": (device.DATA / new["program"]).read_bytes(),
            "0.pa": page.to_bytes(), "main.HMI": bytes(main)}
    pads = [bytes.fromhex(pad) for pad in new["entryPads"][0].split("/")]
    raw = _container([(name, data[name]) for name in new["entries"]], new["dataStart"], pads)
    project = Project(Container.from_bytes(raw))
    if starter_font:
        project.add_font(device.rotate_font(starter_font_data(), direction))
    return project
