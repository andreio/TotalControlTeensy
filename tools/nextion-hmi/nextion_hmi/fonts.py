"""
The display's bitmap fonts (`N.zi` entries), decoded far enough to draw text
the way the display does.

Only the format written by current editors is handled: first byte 0x04, file
version 5 or 6 (all samples are 6). Everything is little-endian.

Header, 0x2c bytes:

  0x00  uint8    0x04 (then ff 00 0a, constant in every sample)
  0x04  uint8    encoding id: 0x01 ascii, 0x03 iso-8859-1, 0x18 utf-8
  0x05  uint8    0 in the small utf-8 fonts, 2 in the 54880-glyph one, 1 or 0 in
                 single-byte fonts; perhaps the size of a code (see the notes
                 on drawing), not used here
  0x06  uint8    0 in every sample (elsewhere described as a fixed character width)
  0x07  uint8    height of every glyph in pixels (the line height)
  0x08  4 bytes  code range of the encoding (00 00 20 7e ascii, ff ff 00 ff utf-8)
  0x0c  uint32   number of glyphs
  0x10  uint8    file version (6)
  0x11  uint8    length of the two names that follow the header
  0x14  uint32   bytes after the header (names + table + glyph data)
  0x18  uint32   header size (0x2c)
  0x1c  4 bytes  ff 00 01 01, constant
  0x20  uint32   length of the font name
  0x24  uint32   glyph count again; 0x10000 in the 54880-glyph font
  0x2c  the font name, then the encoding name ("utf-8", "ascii", "iso-8859-1")

The glyph table follows the names: one 10-byte record per glyph, sorted by
code, so a font need not cover a contiguous range.

  0     uint16   code: the character's value in the font's encoding. For
                 utf-8 fonts that is the Unicode code point (not UTF-8 bytes),
                 which limits a font to U+0000..U+FFFF.
  2     uint8    advance: how far the pen moves
  3     uint8    left overhang: columns of the bitmap that lie left of the pen
  4     uint8    right overhang: columns that lie beyond pen + advance
  5     uint24   offset of the glyph data, from the start of the table
  8     uint16   length of the glyph data

A glyph's bitmap is (left + advance + right) x height pixels. Its data is one
mode byte, then codes that fill the bitmap in reading order (rows top to
bottom, each left to right; runs continue from one row into the next) and
end exactly at the last pixel. A pixel is clear (level 0), solid (level 7) or
one of six levels between; a level is 3 bits of coverage, level / 7.

Mode 0x03, anti-aliased:

  000nnnnn   n clear
  001nnnnn   n solid
  010nnnnn   n clear, 1 solid
  011nnnnn   n clear, 2 solid
  10nnnaaa   n clear, 1 pixel of level a
  11aaabbb   2 pixels, levels a and b

Mode 0x01, black and white (the editor's generator uses it for glyphs that
need no in-between level, such as the space):

  000nnnnn   n clear
  001nnnnn   n solid
  010nnnnn   n clear, 1 solid
  011nnnnn   n clear, 2 solid
  100nnnnn   n clear, 3 solid
  101nnnnn   n clear, 4 solid
  11nnnsss   n clear, s solid

Glyph U+0000 of the 54880-glyph sample is damaged in the file itself (3 bytes
of data that overlap the next glyph); nothing draws it.

Drawing text. Everything below was checked pixel for pixel against the
bitmaps Nextion Editor 1.68.2 draws for text and button components (about
90 cases over 10 fonts); `Font.layout` and `Font.render` implement it.

- The text is characters of the font's encoding, not bytes: a `txt` drawn
  with a utf-8 font is decoded as UTF-8, one drawn with a single-byte font
  (ascii, iso-8859-1) has one character per byte, even in a project whose
  other fonts are utf-8.
- A character's glyph is drawn with its top at the top of the line and its
  left edge at pen - left overhang; then the pen moves by advance + spax.
  Overhangs don't move the pen, so neighbours overlap there; where they do,
  each glyph is blended over what is already drawn (ordinary alpha blending,
  coverage = level / 7, in 8-bit colour).
- A utf-8 font is searched for the low 16 bits of the code point, or only
  the low 8 bits if none of its codes is above 0xFF: such a font draws
  U+0141 as "A" and U+4E2D as "-". (Inferred from the samples, where the
  small fonts' header byte 0x05 is 0 and the big font's is 2; that byte may
  be what really decides.)
- A character that still isn't found (including a lone CR or LF) draws
  nothing and moves the pen by the advance of the first glyph in the table
  + spax. That is the space in the small samples; in the big one it is the
  damaged U+0000, 1 pixel. Whether a visible first glyph would be drawn
  can't be told from the samples.
- Every bitmap is the full line height and holds its shape at the right
  height already, so there is no baseline to align: a line of text is
  exactly `height` pixels tall, and lines are height + spay apart.
- CR LF starts a new line, whatever `isbr` says. With `isbr` set, a new line
  also starts before any character whose advance would pass the right edge
  (pen + advance > width; words are not kept together, spaces count).
- A line's width is the pen's travel without the last spax. The text block
  is as wide as its widest line and n * height + (n - 1) * spay tall. The
  block as a whole is placed in the text area by `xcen` and `ycen`
  (0 start, 1 centre, 2 end; centre is floor((area - block) / 2)), but never
  left of or above the area's start: a block that is too big starts at the
  start and is cut at the far edge. Every line starts at the block's left
  edge, so shorter lines are not centred individually.
- Pixels outside the text area are not drawn (glyphs are cut, not dropped).
- The text area is the component's rectangle, less a border. On text
  components that is `borderw` on each side for style 1 (border), 1 pixel
  for the 3D styles 2 and 3 and nothing for style 0. (Buttons: only style 1
  with borderw 1 was seen; it takes 1 pixel.)

Not handled (HMIFormatError): older files whose first byte isn't 0x04, glyph
modes other than 1 and 3, and multi-byte encodings other than utf-8 (no
sample; their codes are not Unicode).

The header and record layout were first described by Hein-Andre Gronnestad's
nextion-font-editor notes (the "character length/rotation" bytes there are
the overhangs). No code is taken from it.
"""
import codecs
import struct
import zlib
from collections import namedtuple

from .container import HMIFormatError

HEADER_SIZE = 0x2C
RECORD = struct.Struct("<HBBBHBH")      # code, advance, left, right, offset low 16, offset high 8, length

#: Code points `Font.atlas()` includes when none are named: Basic Latin to Latin Extended-B.
DEFAULT_ATLAS_RANGE = range(0x20, 0x250)

Glyph = namedtuple("Glyph", "code advance left right width")
Glyph.__doc__ = """Metrics of one glyph. `code` is the Unicode code point, `advance` the pen
movement, `left`/`right` the overhangs, `width` the bitmap's width
(left + advance + right). The bitmap's height is the font's."""

#: Coverage (0..255) for the eight levels a pixel can have.
LEVELS = bytes(round(level * 255 / 7) for level in range(8))


def _code_tables():
    """For each mode, the pixels every code byte stands for, as coverage bytes."""
    clear, solid = b"\x00", b"\xff"
    shared = [clear * (b & 31) if b < 0x20 else
              solid * (b & 31) if b < 0x40 else
              clear * (b & 31) + solid * (1 + (b >> 5 & 1))
              for b in range(0x80)]
    grey = shared + [clear * (b >> 3 & 7) + LEVELS[b & 7:(b & 7) + 1] if b < 0xC0 else
                     bytes((LEVELS[b >> 3 & 7], LEVELS[b & 7]))
                     for b in range(0x80, 0x100)]
    mono = shared + [clear * (b & 31) + solid * (3 + (b >> 5 & 1)) if b < 0xC0 else
                     clear * (b >> 3 & 7) + solid * (b & 7)
                     for b in range(0x80, 0x100)]
    return {1: mono, 3: grey}


_CODES = _code_tables()


class Font:
    """A decoded `.zi` font. Make one with `load_font`."""

    def __init__(self, data):
        data = bytes(data)
        if len(data) < HEADER_SIZE:
            raise HMIFormatError("font entry too short")
        if data[0] != 0x04:
            raise HMIFormatError("unsupported font format (first byte 0x%02x, expected 0x04)" % data[0])
        version = data[0x10]
        if version not in (5, 6):
            raise HMIFormatError("unsupported font file version %d" % version)
        count, = struct.unpack_from("<I", data, 0x0C)
        body_size, header_size = struct.unpack_from("<II", data, 0x14)
        name_length, = struct.unpack_from("<I", data, 0x20)
        names_length = data[0x11]
        table = HEADER_SIZE + names_length
        if (header_size != HEADER_SIZE or name_length > names_length
                or HEADER_SIZE + body_size > len(data)
                or table + count * RECORD.size > len(data)):
            raise HMIFormatError("unexpected font header")
        names = data[HEADER_SIZE:table]
        self.name = names[:name_length].decode("latin-1")
        self.encoding = names[name_length:].decode("latin-1").strip().lower()
        self.height = data[0x07]
        self.version = version
        if not self.height:
            raise HMIFormatError("font has no height")
        self._data = data
        self._records = {}       # Unicode code point -> (advance, left, right, start, length)
        #: How far the pen moves for a character the font has no glyph for.
        self.missing_advance = 0
        #: Bits of a code point that take part in finding its glyph.
        self.code_mask = 0x1FFFFF
        to_unicode = self._decoder()
        end = len(data) - table
        if count:
            self.missing_advance = data[table + 2]      # the first glyph's advance
        for code, advance, left, right, low, high, length in RECORD.iter_unpack(
                data[table:table + count * RECORD.size]):
            offset = low | high << 16
            if length < 1 or offset + length > end:
                raise HMIFormatError("glyph 0x%04x of the font lies outside the entry" % code)
            code = to_unicode(code)
            if code is not None:
                self._records.setdefault(code, (advance, left, right, table + offset, length))
        if self.encoding == "utf-8":
            self.code_mask = 0xFFFF if max(self._records, default=0) > 0xFF else 0xFF

    def _decoder(self):
        """A function from a glyph record's code to a Unicode code point
        (None for codes the encoding doesn't define)."""
        if self.encoding in ("utf-8", "ascii", "iso-8859-1"):
            return lambda code: code
        try:
            codec = codecs.lookup(self.encoding)
        except LookupError:
            raise HMIFormatError("unsupported font encoding %r" % self.encoding) from None

        def to_unicode(code):
            if code > 0xFF:
                raise HMIFormatError("multi-byte font encoding %r isn't supported" % self.encoding)
            try:
                return ord(codec.decode(bytes((code,)))[0])
            except (UnicodeDecodeError, TypeError):
                return None
        return to_unicode

    # ---- glyphs --------------------------------------------------------

    def __len__(self):
        return len(self._records)

    def __contains__(self, code_point):
        return code_point in self._records

    def code_points(self):
        """The Unicode code points the font has glyphs for, ascending."""
        return sorted(self._records)

    def metrics(self, code_point):
        """The `Glyph` for a code point; KeyError if the font lacks it."""
        advance, left, right, _, _ = self._records[code_point]
        return Glyph(code_point, advance, left, right, left + advance + right)

    def glyph(self, code_point):
        """(width, height, coverage) of one glyph: `coverage` is width x
        height bytes in reading order, 0 = clear to 255 = solid. KeyError if
        the font lacks the code point, HMIFormatError if its data is damaged."""
        advance, left, right, start, length = self._records[code_point]
        width = left + advance + right
        codes = _CODES.get(self._data[start])
        if codes is None:
            raise HMIFormatError("glyph U+%04X has unsupported mode 0x%02x"
                                 % (code_point, self._data[start]))
        pixels = b"".join(map(codes.__getitem__, self._data[start + 1:start + length]))
        if len(pixels) != width * self.height:
            raise HMIFormatError("glyph U+%04X decodes to %d pixels, expected %d x %d"
                                 % (code_point, len(pixels), width, self.height))
        return width, self.height, pixels

    # ---- text ----------------------------------------------------------

    def find(self, character):
        """The code point of the glyph the display draws for a character
        (see the module notes on utf-8 fonts), or None if it draws none."""
        code_point = ord(character) & self.code_mask
        return code_point if code_point in self._records else None

    def lines(self, text, width=None, spax=0):
        """Break text into lines as the display does: at every CR LF, and, if
        `width` is given (the component has `isbr` set), before a character
        that wouldn't fit. Returns [(characters, line width)]."""
        lines = []
        line = []
        pen = 0

        def end_line():
            lines.append(("".join(line), max(pen - spax, 0) if line else 0))

        position = 0
        while position < len(text):
            character = text[position]
            position += 1
            if character == "\r" and text[position:position + 1] == "\n":
                position += 1
                end_line()
                line, pen = [], 0
                continue
            record = self._records.get(ord(character) & self.code_mask)
            advance = record[0] if record else self.missing_advance
            if width is not None and line and pen + advance > width:
                end_line()
                line, pen = [], 0
            line.append(character)
            pen += advance + spax
        end_line()
        return lines

    def layout(self, text, width, height, xcen=0, ycen=0, spax=0, spay=0, isbr=0):
        """Where each glyph of a component's text goes. `width` x `height` is
        the text area; the other arguments are the component's attributes of
        the same names. Returns [(code point, x, y)]: the glyph drawn for
        each character (see `find`) and the top left corner of its bitmap
        relative to the area's top left corner. Characters without a glyph
        only leave a gap. Bitmaps can reach outside the area; the caller
        clips to it."""
        lines = self.lines(text, width if isbr else None, spax)
        block_width = max(line_width for _, line_width in lines)
        block_height = len(lines) * self.height + (len(lines) - 1) * spay
        left = max(0, (0, (width - block_width) // 2, width - block_width)[xcen])
        y = max(0, (0, (height - block_height) // 2, height - block_height)[ycen])
        placed = []
        for characters, _ in lines:
            pen = left
            for character in characters:
                code_point = ord(character) & self.code_mask
                record = self._records.get(code_point)
                if record is None:
                    pen += self.missing_advance + spax
                else:
                    placed.append((code_point, pen - record[1], y))
                    pen += record[0] + spax
            y += self.height + spay
        return placed

    def render(self, text, width, height, xcen=0, ycen=0, spax=0, spay=0, isbr=0):
        """The coverage of a component's text: `width` x `height` bytes in
        reading order, 0 = background to 255 = text colour. Arguments as for
        `layout`. This is what Nextion Editor draws, pixel for pixel."""
        rows = [bytearray(width) for _ in range(height)]
        for code_point, x, y in self.layout(text, width, height, xcen, ycen, spax, spay, isbr):
            try:
                glyph_width, glyph_height, pixels = self.glyph(code_point)
            except HMIFormatError:
                continue         # damaged in the file: the editor draws nothing either
            first = max(0, -x)
            last = min(glyph_width, width - x)
            if last <= first:
                continue
            for line in range(max(0, -y), min(glyph_height, height - y)):
                row = rows[y + line]
                for column in range(first, last):
                    coverage = pixels[line * glyph_width + column]
                    if coverage:
                        under = row[x + column]
                        row[x + column] = (under * (255 - coverage) + 255 * coverage + 127) // 255
        return b"".join(rows)

    # ---- atlas ---------------------------------------------------------

    def atlas(self, code_points=None, max_width=2048):
        """One picture holding many glyphs, for a canvas to cut from.

        Returns (png, glyphs). `png` is an 8-bit grey + alpha PNG: every pixel
        is white and its alpha is the glyph's coverage. `glyphs` maps each
        code point to {"x", "y", "w", "h", "advance", "left"}: the glyph's
        rectangle in the picture, how far the pen moves after it, and how
        many of its columns lie left of the pen (draw the rectangle at
        pen - left).

        `code_points` chooses the glyphs (any iterable of ints; ones the font
        lacks are ignored). The default is DEFAULT_ATLAS_RANGE, U+0020 to
        U+024F, because a font can hold tens of thousands of glyphs. Glyphs
        whose data is damaged are left out. Cells are one clear pixel apart.
        To lay text out with the result, a canvas also needs `height`,
        `missing_advance` and `code_mask`.
        """
        wanted = DEFAULT_ATLAS_RANGE if code_points is None else code_points
        cells = []
        for code_point in sorted(set(wanted)):
            if code_point in self._records:
                try:
                    cells.append((code_point, self.glyph(code_point)))
                except HMIFormatError:
                    pass
        area = sum((width + 1) * (self.height + 1) for _, (width, _, _) in cells)
        widest = max([width for _, (width, _, _) in cells], default=0)
        target = max(widest + 1, min(max_width, int(area ** 0.5) + 1))
        glyphs = {}
        rows = []                # one bytearray of alpha per pixel row
        x = target               # forces a new band for the first glyph
        y = -self.height - 1
        for code_point, (width, height, pixels) in cells:
            if x + width > target:
                x = 0
                y += height + 1
                rows.extend(bytearray(target) for _ in range(height + 1))
            if width:
                for line in range(height):
                    rows[y + line][x:x + width] = pixels[line * width:(line + 1) * width]
            advance, left, _, _, _ = self._records[code_point]
            glyphs[code_point] = {"x": x, "y": y, "w": width, "h": height,
                                  "advance": advance, "left": left}
            x += width + 1
        if not rows:
            rows = [bytearray(1)]
            target = 1
        return _png_white_alpha(target, rows), glyphs


def load_font(zi_data):
    """A `Font` from the bytes of an `N.zi` entry (or a `.zi` file).
    Raises HMIFormatError if the format isn't one this module decodes.

    In a project for a turned display (direction 90, 180, 270) the fonts
    hold turned bitmaps (byte 3 is 0x0b, 0x0c, 0x0d instead of 0x0a; see
    device.py). They are turned upright first, so the glyphs come out the
    way the text reads."""
    from .device import upright_font
    return Font(upright_font(zi_data))


def _png_white_alpha(width, alpha_rows):
    """A grey + alpha PNG, white everywhere, with the given rows of alpha."""
    raw = bytearray()
    for alpha in alpha_rows:
        line = bytearray(b"\xff" * (2 * width))
        line[1::2] = alpha
        raw.append(0)
        raw += line

    def chunk(kind, body):
        return (struct.pack(">I", len(body)) + kind + body
                + struct.pack(">I", zlib.crc32(kind + body)))

    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", width, len(alpha_rows), 8, 4, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(bytes(raw), 6))
            + chunk(b"IEND", b""))
