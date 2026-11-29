"""
The display's picture encoding (`N.i`) and the picture source (`N.is`).

Everything here was learned by importing chosen files with Nextion Editor
1.68.2 and reading the entries it wrote. For the cases listed under "Identical"
the encoder below gives the same bytes as the editor for the same pixels.

Both entries start with the same 0x18-byte header (integers little-endian):

  0x00  uint8    0x0a
  0x01  uint8    quality: 100, or what "Compressed quality setting" was set to
  0x02  uint8    1 = transparent pixels allowed (the default), 0 = not allowed
  0x03  uint8    kind: 0 = raw RGB565, 3 = Discovery series, 4 = compressed,
                 1 = source file (`N.is`)
  0x04  uint32   0
  0x08  uint32   header size: 0x18, in `N.is` plus the length of the extension
  0x0c  uint16   width, uint16 height
  0x10  uint32   size of what follows the header
  0x14  uint32   kind 4 only: offset of the alpha section, counted from the end
                 of the header; 0 = the picture has no alpha section

`N.is`: the header, the file's extension in lower case ("png", "jpg", "jpeg",
"bmp"), then the imported file unchanged. One exception that is not copied
here: when the file is larger than 4 bytes per pixel (tiny pictures, files
with much metadata) the editor stores its own re-saved PNG instead. The editor
draws pictures from `N.i`; it reads `N.is` only to encode a picture again.

The kind is decided by the display series when a picture is imported.
main.HMI byte 0x0b holds the series as the editor numbers it (SERIES_FORMAT):

  0 Basic (T), 1 Enhanced (K)        kind 0
  3 Intelligent (P), 6 (5th series)  kind 4
  100 Discovery (F)                  kind 3, not decoded or written here

Changing a project's model does not convert its pictures, so a project can
hold pictures of another kind than its series would make. Nothing in a picture
depends on the screen size or the display direction (main.HMI byte 0x0c):
pictures of any size, also larger than the screen, are stored as imported, and
rotating the project changes no picture entry.

Kind 0: width x height uint16 RGB565 pixels, rows top to bottom. There is no
transparency: pixels are blended over white,
c = (c*a + 255*(255-a) + 127) // 255.

Kind 3 (seen only as written for NX3224F024): a 0x14-byte second header
(uint32 1 = coded / 0 = plain RGB565, uint32 length, zeros), then for coded
pictures blocks of 4 control bytes and 8 colours with other rules than kind 4.

Kind 4 continues with a second header of 0x14 bytes:

  0x18  uint32   coding: 1 = run-length (below), 0 = a JPEG file
  0x1c  uint32   width, uint32 height of the coded picture
  0x24  uint32   0, uint32 0

then the colour stream and, if the first header says so, the alpha section.

JPEG coding is what a quality below 100 produces (header byte 1 = the
quality). The JPEG is padded to a multiple of 16 pixels, the second header
holds that padded size, and the alpha section covers the padded area. It is
recognised (picture_info, picture_jpeg) but not decoded or written here.

Colour stream: all pixels, rows top to bottom with no row boundaries, as blocks.
Each block starts with a uint32; its low 4 bits give the type:

  0..13  runs: the uint32 holds eight 4-bit counts, lowest first, followed by
         eight uint16 RGB565 colours; colour k is repeated count k times. A
         count of 0 (with colour 0) pads the last block of the picture. Always
         20 bytes.
  14     one long run: count = value >> 4 (a multiple of 104), followed by the
         same colour eight times. Always 20 bytes.
  15     literal: count = value >> 4, followed by that many uint16 colours.

How the editor chooses at each block start: it splits the coming pixels into
up to eight runs of at most 13 equal pixels, covering K pixels.
  - K <= 10, and there are eight runs or K > 8: a literal of 8 pixels (only 8,
    even if K is 9 or 10). The test is repeated for the next 8 pixels and the
    literal grows by 8 while it holds.
  - else eight runs of 13 of one colour: a long run, extended by 104 while the
    next 104 pixels have that colour.
  - else a runs block.
A picture of 4 pixels or fewer is one literal. The editor itself cannot import
pictures of 1 to 3 pixels ("Index was outside the bounds of the array"), but
it opens, draws and compiles them when they are written this way.

RGB565 is the top bits of each channel (r >> 3, g >> 2, b >> 3), no rounding;
16-bit PNG samples are reduced to their high byte first.

Alpha section: one item per run of pixels with equal 8-bit alpha, at most 255
pixels per item. alpha7 = alpha * 127 // 255 (127 = opaque, 0 = invisible).
  - a single pixel: one byte, 0x80 | alpha7
  - 2..255 pixels: two bytes, alpha7 then the count
The section exists if any pixel has alpha below 253.

Colours of pixels that are not opaque: the editor stores what GDI+ gives it
after two premultiply/un-premultiply round trips, not the file's values. One
round trip, for alpha a in 1..254, is

  p = (c * a + 127) // 255;  c' = min(255, (p * (0xff0000 // a)) >> 16)

and alpha 0 gives black. This applies whenever alpha < 255, also when no alpha
section is written. With "Transparent pixel not allowed" (header byte 2 = 0)
there is one round trip and then the blend over white given under kind 0, and
no alpha section. (Choosing "Transparent pixel allowed" again makes three
round trips instead of two; a fresh import makes two, and so does this module.)

The compiler copies everything after the first header into the .tft
unchanged, so these bytes are what the display reads.

Identical to the editor: kind 4 run-length with and without alpha, kind 4 with
transparency not allowed, kind 0; `N.is` for files of up to 4 bytes per pixel.
Checked on about 120 pictures: gradients, noise, all 65536 (grey level, alpha)
pairs, pictures from 4 pixels to 800x480, the four photographs of the user's
project and the 28 pictures of the Basic-series sample project.

The functions take and return 8-bit RGBA, rows top to bottom, alpha not
premultiplied. Decoding expands RGB565 by repeating the top bits (as the
editor does on its canvas) and alpha7 to the smallest 8-bit alpha that encodes
back to it.
"""
import struct
import zlib
from itertools import groupby

from .container import HMIFormatError
from .resources import FREE_FILE_NAME, with_file_name

HEADER_SIZE = 0x18
KIND_RAW, KIND_SOURCE, KIND_DISCOVERY, KIND_COMPRESSED = 0, 1, 3, 4
# main.HMI byte 0x0b (display series) -> the format the editor writes for it
SERIES_FORMAT = {0: "raw", 1: "raw", 3: "runs", 6: "runs", 100: "discovery"}
CODING_JPEG, CODING_RUNS = 0, 1
MAX_RUN = 13                # pixels per 4-bit count
LONG_RUN = 8 * MAX_RUN      # 104: the unit of a long-run block
ALPHA_OPAQUE_FROM = 253     # no alpha section if every alpha is at least this

_HEADER = struct.Struct("<4B2I2H2I")
_SECOND = struct.Struct("<5I")


# ---- reading ------------------------------------------------------------

def picture_info(i_data):
    """What an `N.i` entry is, without decoding the pixels:
    {"width", "height", "format": "raw" | "runs" | "jpeg" | "discovery",
     "quality", "transparent": transparent pixels allowed,
     "alpha": has an alpha section}. Only "raw" and "runs" can be decoded."""
    if len(i_data) < HEADER_SIZE:
        raise HMIFormatError("picture entry too short")
    (magic, quality, transparent, kind, _zero, header_size, width, height,
     size, alpha_offset) = _HEADER.unpack_from(i_data, 0)
    if magic != 0x0a or header_size != HEADER_SIZE or HEADER_SIZE + size > len(i_data):
        raise HMIFormatError("unexpected picture header")
    info = {"width": width, "height": height, "quality": quality,
            "transparent": bool(transparent), "alpha": False}
    if kind == KIND_RAW:
        info["format"] = "raw"
    elif kind == KIND_COMPRESSED:
        if size < _SECOND.size:
            raise HMIFormatError("picture entry too short")
        coding, width2, height2, _a, _b = _SECOND.unpack_from(i_data, HEADER_SIZE)
        if coding not in (CODING_JPEG, CODING_RUNS) or (
                coding == CODING_RUNS and (width2, height2) != (width, height)):
            raise HMIFormatError("unexpected picture header")
        info["format"] = "runs" if coding == CODING_RUNS else "jpeg"
        info["alpha"] = alpha_offset != 0
    elif kind == KIND_DISCOVERY:
        info["format"] = "discovery"
    else:
        raise HMIFormatError("unknown picture kind %d" % kind)
    return info


def picture_jpeg(i_data):
    """The JPEG file inside a picture whose format is "jpeg" (a picture given a
    quality below 100 in the editor)."""
    if picture_info(i_data)["format"] != "jpeg":
        raise HMIFormatError("not a JPEG-coded picture")
    size, alpha_offset = struct.unpack_from("<2I", i_data, 0x10)
    end = HEADER_SIZE + (alpha_offset or size)
    return bytes(i_data[HEADER_SIZE + _SECOND.size:end])


def decode_picture(i_data):
    """(width, height, RGBA bytes) from an `N.i` entry. Raises HMIFormatError
    for a JPEG-coded picture (see picture_info, picture_jpeg)."""
    info = picture_info(i_data)
    width, height = info["width"], info["height"]
    count = width * height
    size, alpha_offset = struct.unpack_from("<2I", i_data, 0x10)
    end = HEADER_SIZE + size
    if info["format"] == "raw":
        if size < count * 2:
            raise HMIFormatError("raw picture is shorter than its size")
        return width, height, _to_rgba(struct.unpack_from("<%dH" % count, i_data, HEADER_SIZE), None)
    if info["format"] == "jpeg":
        raise HMIFormatError("the picture is stored as JPEG (quality %d); only "
                             "run-length pictures are decoded" % info["quality"])
    if info["format"] != "runs":
        raise HMIFormatError("Discovery-series pictures are not decoded")
    start = HEADER_SIZE + _SECOND.size
    alpha = None
    if alpha_offset:
        colour_end = HEADER_SIZE + alpha_offset
        if not start <= colour_end <= end:
            raise HMIFormatError("alpha section outside the picture")
        alpha = _decode_alpha(i_data, colour_end, end, count)
    else:
        colour_end = end
    return width, height, _to_rgba(_decode_colours(i_data, start, colour_end, count), alpha)


def _decode_colours(data, pos, end, count):
    pixels = []
    while len(pixels) < count:
        if pos + 4 > end:
            raise HMIFormatError("picture data ends early")
        (control,) = struct.unpack_from("<I", data, pos)
        kind = control & 15
        if kind == 15:
            length = control >> 4
            if pos + 4 + 2 * length > end:
                raise HMIFormatError("picture data ends early")
            pixels.extend(struct.unpack_from("<%dH" % length, data, pos + 4))
            pos += 4 + 2 * length
            continue
        if pos + 20 > end:
            raise HMIFormatError("picture data ends early")
        colours = struct.unpack_from("<8H", data, pos + 4)
        pos += 20
        if kind == 14:
            if colours.count(colours[0]) != 8:
                raise HMIFormatError("long run with more than one colour")
            pixels.extend(colours[:1] * (control >> 4))
        else:
            for colour in colours:
                length = control & 15
                if length > MAX_RUN:
                    raise HMIFormatError("unexpected run length")
                pixels.extend((colour,) * length)
                control >>= 4
    if len(pixels) != count or pos != end:
        raise HMIFormatError("picture data doesn't match its size")
    return pixels


def _decode_alpha(data, pos, end, count):
    alpha = bytearray()
    while pos < end:
        value = data[pos]
        if value & 0x80:
            alpha.append(value & 0x7f)
            pos += 1
        else:
            if pos + 1 >= end:
                raise HMIFormatError("alpha data ends early")
            alpha.extend(bytes((value,)) * data[pos + 1])
            pos += 2
    if len(alpha) != count:
        raise HMIFormatError("alpha data doesn't match the picture's size")
    return alpha


_EXPAND5 = bytes((v << 3) | (v >> 2) for v in range(32))
_EXPAND6 = bytes((v << 2) | (v >> 4) for v in range(64))
_EXPAND7 = bytes((v * 255 + 126) // 127 for v in range(128)) + bytes(128)


def _to_rgba(pixels, alpha7):
    """RGBA bytes from RGB565 values and 7-bit alphas (None = all opaque)."""
    out = bytearray(len(pixels) * 4)
    out[0::4] = bytes(_EXPAND5[p >> 11] for p in pixels)
    out[1::4] = bytes(_EXPAND6[(p >> 5) & 63] for p in pixels)
    out[2::4] = bytes(_EXPAND5[p & 31] for p in pixels)
    out[3::4] = b"\xff" * len(pixels) if alpha7 is None else bytes(alpha7).translate(_EXPAND7)
    return bytes(out)


# ---- writing ------------------------------------------------------------

def _round_trip_table(alpha, times):
    """What GDI+ makes of each colour value at this alpha after `times`
    premultiply/un-premultiply round trips."""
    if alpha == 0:
        return bytes(256)
    reciprocal = 0xff0000 // alpha
    table = list(range(256))
    for _ in range(times):
        table = [min(255, (((c * alpha + 127) // 255) * reciprocal) >> 16) for c in table]
    return bytes(table)


def _prepare(width, height, rgba, raw, transparent):
    """(RGB565 values, 8-bit alphas or None) as the editor would store them."""
    count = width * height
    if not (0 < width < 0x10000 and 0 < height < 0x10000):
        raise ValueError("picture size out of range")
    if len(rgba) != count * 4:
        raise ValueError("expected %d RGBA bytes, got %d" % (count * 4, len(rgba)))
    rgba = bytes(rgba)
    channels = [rgba[0::4], rgba[1::4], rgba[2::4]]
    alpha = rgba[3::4]
    keep_alpha = False
    if alpha.count(255) != count:
        keep_alpha = not raw and transparent and min(alpha) < ALPHA_OPAQUE_FROM
        # Non-opaque pixels are few in most pictures; change only those.
        channels = [bytearray(c) for c in channels]
        tables = {}
        for a in set(alpha) - {255}:
            if raw:
                table = bytes(range(256))
            else:
                table = _round_trip_table(a, 2 if transparent else 1)
            if raw or not transparent:
                table = bytes((c * a + 255 * (255 - a) + 127) // 255 for c in table)
            tables[a] = table
        position = -1
        for a, group in groupby(alpha):
            start = position + 1
            position += sum(1 for _ in group)
            if a != 255:
                table = tables[a]
                for channel in channels:
                    channel[start:position + 1] = channel[start:position + 1].translate(table)
    red, green, blue = channels
    pixels = [((r & 0xf8) << 8) | ((g & 0xfc) << 3) | (b >> 3)
              for r, g, b in zip(red, green, blue)]
    return pixels, (alpha if keep_alpha else None)


def _encode_colours(pixels):
    count = len(pixels)
    if count <= 4:
        return struct.pack("<I%dH" % count, (count << 4) | 15, *pixels)
    # run[i]: how many pixels from i on are equal to pixel i
    run = [1] * count
    for i in range(count - 2, -1, -1):
        if pixels[i] == pixels[i + 1]:
            run[i] = run[i + 1] + 1

    def scan(start):
        """Up to eight runs of at most 13 from `start`: (lengths, end)."""
        lengths = []
        position = start
        while len(lengths) < 8 and position < count:
            length = run[position]
            if length > MAX_RUN:
                length = MAX_RUN
            lengths.append(length)
            position += length
        return lengths, position

    def literal(start, lengths, end):
        covered = end - start
        return covered <= 10 and (len(lengths) == 8 or covered > 8)

    out = []
    position = 0
    while position < count:
        lengths, end = scan(position)
        if literal(position, lengths, end):
            stop = position + 8
            while stop < count and literal(stop, *scan(stop)):
                stop += 8
            out.append(struct.pack("<I%dH" % (stop - position), ((stop - position) << 4) | 15,
                                   *pixels[position:stop]))
            position = stop
        elif run[position] >= LONG_RUN:
            length = run[position] - run[position] % LONG_RUN
            out.append(struct.pack("<I8H", (length << 4) | 14, *(pixels[position],) * 8))
            position += length
        else:
            control = 0
            colours = [0] * 8
            for k, length in enumerate(lengths):
                control |= length << (4 * k)
                colours[k] = pixels[position]
                position += length
            out.append(struct.pack("<I8H", control, *colours))
    return b"".join(out)


def _encode_alpha(alpha):
    out = bytearray()
    for value, group in groupby(alpha):
        length = sum(1 for _ in group)
        value = value * 127 // 255
        while length > 255:
            out += bytes((value, 255))
            length -= 255
        if length == 1:
            out.append(0x80 | value)
        elif length:
            out += bytes((value, length))
    return bytes(out)


def encode_picture(width, height, rgba, file_name, file_data, raw=False, transparent=True):
    """The two entries of a picture: (`N.i` bytes, `N.is` bytes).

    `rgba` is width*height*4 bytes with straight (not premultiplied) alpha, or
    None to have a PNG `file_data` decoded here, which gives exactly the
    editor's result (a browser canvas changes the colours of half-transparent
    pixels a little and rounds 16-bit PNGs differently). `file_name` only
    supplies the extension; `file_data` is stored unchanged as the source.

    `raw=True` writes the Basic series' uncompressed format, which has no
    transparency. `transparent=False` is the editor's "Transparent pixel not
    allowed": the picture is blended over white."""
    extension = file_name.rsplit(".", 1)[-1].lower() if "." in file_name else ""
    if not 0 < len(extension) <= 0x10 or not extension.isascii() or not extension.isalnum():
        raise ValueError("%r has no usable file extension" % (file_name,))
    if rgba is None:
        png_width, png_height, rgba = read_png(file_data)
        if (png_width, png_height) != (width, height):
            raise ValueError("the file is %dx%d, not %dx%d" % (png_width, png_height, width, height))
    pixels, alpha = _prepare(width, height, rgba, raw, transparent)
    if raw:
        body = struct.pack("<%dH" % len(pixels), *pixels)
        alpha_offset = 0
    else:
        body = _SECOND.pack(CODING_RUNS, width, height, 0, 0) + _encode_colours(pixels)
        alpha_offset = len(body) if alpha is not None else 0
        if alpha is not None:
            body += _encode_alpha(alpha)
    i_data = _HEADER.pack(0x0a, 100, 1 if transparent else 0, KIND_RAW if raw else KIND_COMPRESSED,
                          0, HEADER_SIZE, width, height, len(body), alpha_offset) + body
    is_data = _HEADER.pack(0x0a, 100, 1, KIND_SOURCE, 0, HEADER_SIZE + len(extension),
                           width, height, len(file_data), 0) + extension.encode("ascii") + bytes(file_data)
    return i_data, is_data


def quantise(width, height, rgba, raw=False, transparent=True):
    """The RGBA picture the display gets: what decode_picture returns for the
    encoding of `rgba`. Colours are cut to 5-6-5 bits and alpha to 7 bits
    (opaque from 253 up when nothing in the picture is more transparent);
    colours of non-opaque pixels shift slightly, as described above."""
    pixels, alpha = _prepare(width, height, rgba, raw, transparent)
    return _to_rgba(pixels, None if alpha is None else bytes(a * 127 // 255 for a in alpha))


# ---- PNG, as much as pictures need ---------------------------------------

_PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"


def read_png(data):
    """(width, height, RGBA bytes) from a PNG file. All colour types and bit
    depths; 16-bit samples keep their high byte, as in the editor. Interlaced
    files are not supported (ValueError)."""
    if data[:8] != _PNG_SIGNATURE:
        raise ValueError("not a PNG file")
    position = 8
    header = palette = transparency = None
    compressed = []
    while position + 8 <= len(data):
        length, kind = struct.unpack_from(">I4s", data, position)
        chunk = data[position + 8:position + 8 + length]
        position += 12 + length
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", chunk)
        elif kind == b"PLTE":
            palette = chunk
        elif kind == b"tRNS":
            transparency = chunk
        elif kind == b"IDAT":
            compressed.append(chunk)
        elif kind == b"IEND":
            break
    if header is None:
        raise ValueError("PNG file without a header")
    width, height, depth, colour_type, _compression, _filter, interlace = header
    if interlace:
        raise ValueError("interlaced PNG files are not supported")
    if colour_type not in (0, 2, 3, 4, 6) or (colour_type == 3 and palette is None):
        raise ValueError("unexpected PNG colour type")
    samples = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[colour_type]
    step = max(1, samples * depth // 8)          # bytes per pixel, for the filters
    stride = (width * samples * depth + 7) // 8
    packed = zlib.decompress(b"".join(compressed))
    if len(packed) < height * (stride + 1):
        raise ValueError("PNG image data is too short")

    out = bytearray(b"\xff" * (width * height * 4))
    previous = bytearray(stride)
    position = 0
    for y in range(height):
        filter_type = packed[position]
        line = bytearray(packed[position + 1:position + 1 + stride])
        position += 1 + stride
        if filter_type == 1:
            for i in range(step, stride):
                line[i] = (line[i] + line[i - step]) & 255
        elif filter_type == 2:
            for i in range(stride):
                line[i] = (line[i] + previous[i]) & 255
        elif filter_type == 3:
            for i in range(stride):
                left = line[i - step] if i >= step else 0
                line[i] = (line[i] + ((left + previous[i]) >> 1)) & 255
        elif filter_type == 4:
            for i in range(stride):
                left = line[i - step] if i >= step else 0
                up = previous[i]
                corner = previous[i - step] if i >= step else 0
                near_left, near_up, near_corner = abs(up - corner), abs(left - corner), abs(left + up - 2 * corner)
                if near_left <= near_up and near_left <= near_corner:
                    predicted = left
                elif near_up <= near_corner:
                    predicted = up
                else:
                    predicted = corner
                line[i] = (line[i] + predicted) & 255
        elif filter_type != 0:
            raise ValueError("unexpected PNG filter")
        previous = line

        key = None          # the one colour a tRNS chunk makes transparent
        if depth == 16:
            if transparency and colour_type in (0, 2):
                key = bytes(transparency[:2 * samples])
                transparent_at = [x for x in range(width)
                                  if line[x * 2 * samples:(x + 1) * 2 * samples] == key]
            line = line[0::2]
        elif depth < 8:
            mask = (1 << depth) - 1
            values = bytearray(width)
            for x in range(width):
                values[x] = (line[x * depth >> 3] >> (8 - depth - (x * depth & 7))) & mask
            if transparency and colour_type == 0:
                key = transparency[1] & mask
                transparent_at = [x for x in range(width) if values[x] == key]
            if colour_type == 0:
                values = bytearray(v * 255 // mask for v in values)
            line = values
        elif transparency and colour_type in (0, 2):
            key = bytes(transparency[1:2 * samples:2])
            transparent_at = [x for x in range(width) if line[x * samples:(x + 1) * samples] == key]

        row = y * width * 4
        end = row + width * 4
        if colour_type == 6:
            out[row:end] = line
        elif colour_type == 2:
            out[row:end:4] = line[0::3]
            out[row + 1:end:4] = line[1::3]
            out[row + 2:end:4] = line[2::3]
        elif colour_type == 0:
            out[row:end:4] = out[row + 1:end:4] = out[row + 2:end:4] = line
        elif colour_type == 4:
            out[row:end:4] = out[row + 1:end:4] = out[row + 2:end:4] = line[0::2]
            out[row + 3:end:4] = line[1::2]
        else:
            entries = len(palette) // 3
            if max(line, default=0) >= entries:
                raise ValueError("PNG palette index out of range")
            out[row:end:4] = line.translate(bytes(palette[0::3]) + bytes(256 - entries))
            out[row + 1:end:4] = line.translate(bytes(palette[1::3]) + bytes(256 - entries))
            out[row + 2:end:4] = line.translate(bytes(palette[2::3]) + bytes(256 - entries))
            if transparency:
                out[row + 3:end:4] = line.translate(
                    bytes(transparency[:256]) + b"\xff" * (256 - len(transparency[:256])))
        if key is not None:
            for x in transparent_at:
                out[row + x * 4 + 3] = 0
    return width, height, bytes(out)


def _png_chunk(kind, body):
    return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))


def write_png(width, height, rgba):
    """An 8-bit RGBA PNG file."""
    if len(rgba) != width * height * 4:
        raise ValueError("expected %d RGBA bytes, got %d" % (width * height * 4, len(rgba)))
    stride = width * 4
    lines = b"".join(b"\0" + bytes(rgba[y * stride:(y + 1) * stride]) for y in range(height))
    return (_PNG_SIGNATURE + _png_chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
            + _png_chunk(b"IDAT", zlib.compress(lines, 6)) + _png_chunk(b"IEND", b""))


# ---- the stand-in for a deleted picture ------------------------------------

def free_picture(raw=False):
    """The two entries (`N.i`, `N.is`) of the stand-in that keeps a deleted
    picture's id taken, so that later pictures stay where they are: one
    transparent pixel (white in the Basic series' `raw` format, which has no
    transparency), with a source file called `_free.png` (resources.py).
    Always the same bytes."""
    lines = b"\0" + b"\0\0\0\0"      # filter type 0, one transparent black pixel
    # A stored (uncompressed) zlib stream, so the bytes don't depend on zlib.
    stream = (b"\x78\x01\x01" + struct.pack("<HH", len(lines), len(lines) ^ 0xFFFF) + lines
              + struct.pack(">I", zlib.adler32(lines)))
    png = (_PNG_SIGNATURE + _png_chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 6, 0, 0, 0))
           + _png_chunk(b"IDAT", stream) + _png_chunk(b"IEND", b""))
    return encode_picture(1, 1, b"\0\0\0\0", FREE_FILE_NAME,
                          with_file_name(png, FREE_FILE_NAME), raw=raw)
