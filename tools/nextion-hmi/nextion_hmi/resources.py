"""
Pictures and fonts, as far as an editor needs them.

`N.is` (picture source) holds the file the picture was imported from, intact:

  0x08  uint32   header size (0x18 + length of the extension)
  0x0c  uint16   width, uint16 height
  0x10  uint32   size of the file that follows the header
  0x18  char[]   extension ("png")
  then the original file

`N.zi` (font), header fields used here:

  0x07  uint8    height in pixels
  0x11  uint8    length of the two names that follow the header
  0x20  uint32   length of the font name
  0x2c  the font name, then the encoding name ("utf-8", "ascii")

Picture and font ids used by components (`pic`, `picc`, `font`) are positions
in main.HMI's resource list, not the number in the entry name.

File names. The project keeps no name for a picture, and an unknown entry in
the container does not survive a save in Nextion Editor (dev/README.md, "What
the editor keeps"). So the name of the imported file travels inside the stored
source file itself, where that format has a place for it: a PNG gets a `tEXt`
chunk with the keyword `hmi-file-name` right after its header (`with_file_name`,
`file_name_of`). Decoders ignore it, the pixels are untouched, and the editor
keeps `N.is` entries as they are. Other formats (JPEG, BMP, GIF) carry no name.

The name is what marks two special kinds of picture:

  `_free.png`       the stand-in a deleted picture leaves so that the pictures
                    after it keep their ids (see project.py, "Stable picture
                    ids")
  `_gen.<...>.png`  a picture the web pane generated for a block
"""
import struct
import zlib

from .container import HMIFormatError

MEDIA_TYPES = {"png": "image/png", "jpg": "image/jpeg", "jpeg": "image/jpeg",
               "bmp": "image/bmp", "gif": "image/gif"}

PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
NAME_KEYWORD = b"hmi-file-name"      # the PNG tEXt chunk that holds the file name
FREE_FILE_NAME = "_free.png"         # the stand-in for a deleted picture
GENERATED_PREFIX = "_gen."           # pictures the web pane generates for blocks
NAME_LIMIT = 120                     # bytes of file name kept


def picture_source(data):
    """(extension, width, height, original file bytes) from an `N.is` entry."""
    if len(data) < 0x18:
        raise HMIFormatError("picture source entry too short")
    header_size, width, height, size = struct.unpack_from("<IHHI", data, 8)
    if not 0x18 <= header_size <= 0x28 or header_size + size > len(data):
        raise HMIFormatError("unexpected picture source header")
    extension = data[0x18:header_size].decode("ascii", "replace").lower()
    return extension, width, height, data[header_size:header_size + size]


def font_info(data):
    """{"name", "encoding", "height"} from an `N.zi` entry."""
    if len(data) < 0x2c:
        raise HMIFormatError("font entry too short")
    names_length = data[0x11]
    (name_length,) = struct.unpack_from("<I", data, 0x20)
    names = data[0x2c:0x2c + names_length]
    if name_length > len(names):
        raise HMIFormatError("unexpected font header")
    return {"name": names[:name_length].decode("latin-1"),
            "encoding": names[name_length:].decode("latin-1"),
            "height": data[0x07]}


def _png_chunks(data):
    """(kind, start, end) of each chunk of a PNG file, up to and including
    IEND. Stops quietly where the file stops making sense."""
    position = len(PNG_SIGNATURE)
    while position + 12 <= len(data):
        length, kind = struct.unpack_from(">I4s", data, position)
        end = position + 12 + length
        if end > len(data):
            return
        yield kind, position, end
        if kind == b"IEND":
            return
        position = end


def _is_name_chunk(data, kind, start, end):
    return kind == b"tEXt" and data[start + 8:end - 4].split(b"\0", 1)[0] == NAME_KEYWORD


def file_name_of(file_data):
    """The file name a stored source file carries (see the module docstring),
    or None: not a PNG, or one that was not named by `with_file_name`."""
    if file_data[:8] != PNG_SIGNATURE:
        return None
    for kind, start, end in _png_chunks(file_data):
        if _is_name_chunk(file_data, kind, start, end):
            return file_data[start + 8:end - 4].split(b"\0", 1)[1].decode("latin-1")
        if kind == b"IDAT":
            break       # with_file_name puts it before the image data
    return None


def with_file_name(file_data, file_name):
    """`file_data` carrying `file_name` (only its last path component, at most
    NAME_LIMIT Latin-1 bytes), for storing as a picture's source. A PNG gets
    the name chunk, replacing one it already has; any other file, a damaged
    PNG and an empty name come back unchanged."""
    file_data = bytes(file_data)
    name = (file_name or "").replace("\\", "/").rsplit("/", 1)[-1]
    name = "".join(c for c in name if c.isprintable()).encode("latin-1", "replace")[:NAME_LIMIT]
    if file_data[:8] != PNG_SIGNATURE or not name:
        return file_data
    chunks = list(_png_chunks(file_data))
    if not chunks or chunks[0][0] != b"IHDR" or chunks[-1][0] != b"IEND":
        return file_data
    body = b"tEXt" + NAME_KEYWORD + b"\0" + name
    named = struct.pack(">I", len(body) - 4) + body + struct.pack(">I", zlib.crc32(body))
    out = [PNG_SIGNATURE, file_data[chunks[0][1]:chunks[0][2]], named]
    out += [file_data[start:end] for kind, start, end in chunks[1:]
            if not _is_name_chunk(file_data, kind, start, end)]
    return b"".join(out)
