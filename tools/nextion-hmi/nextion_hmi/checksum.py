"""
The checksums Nextion Editor stores in a .HMI file.

All use the CRC-32 of an STM32-style hardware CRC unit: polynomial
0x04C11DB7, start value 0xFFFFFFFF, most significant bit first, no final XOR,
fed 32 bits at a time. Results are stored little-endian.

Page checksum (first 4 bytes of each page). The unit is fed one 32-bit word
per *byte* of input, so every byte costs 32 shifts. The input is the page
after its checksum field, followed by ten more header bytes:

    page[4:]  +  page[4:8] (size)  +  page[12:16] (component count)
              +  page[20:22] (locked flag, 0x4f)

A wrong value makes the editor refuse the project with "Version mismatch".

Table checksum (4 bytes after the entry table). The table, count field
included, is fed as little-endian 32-bit words, followed by the word
0x43454441 ("ADEC"). A wrong value gives "Wrong resource file or resource
file has been damaged".

`main.HMI` checksum (first 4 bytes of the project settings). The same
construction as the page checksum with different trailing bytes: the entry
after its checksum field, followed by

    main[0x10:0x14] (display model id)  +  main[4:8] (header size, 0x60)
                                        +  main[0x0a] (format version, 0x21)
                                        +  0x4f

The resource count and the entry's length are not fed again: they only count
through the entry's own bytes. A wrong value makes the editor refuse the
project with "Wrong Hmifile or Hmifile has been damaged."

Which header bytes these are was checked with the editor, by changing one
byte and making the checksum either way. With 0x22 at 0x0a and in the
checksum it gets as far as "Unsupported file version"; with the checksum
still made for 0x21 it says "damaged". With 0x61 at offset 4 and in the
checksum the project opens; made with the 0x60 that main[0x18] also holds it
is "damaged", and changing main[0x18] alone needs no new trailer. The final
0x4f is the value of main[0x0e] (and of byte 0x15 of every page); the editor
rejects any other value there whichever way the checksum is made, so a
constant is as good as the field.

All of this was worked out from files alone, by having the editor save
projects with chosen content and studying how the stored values changed. The
functions reproduce every page, table and main.HMI checksum in the sample
files (editor 1.60 to 1.68), deleted entries included.
"""
import struct

_POLY = 0x04C11DB7


def _table():
    table = []
    for i in range(256):
        value = i << 24
        for _ in range(8):
            value = ((value << 1) ^ _POLY) & 0xFFFFFFFF if value & 0x80000000 else value << 1
        table.append(value)
    return table


_TABLE = _table()

# Feeding a byte as a 32-bit word XORs it into the low 8 bits and then shifts
# 32 times. Shifting 24 times first moves the top 24 bits of the old value out
# and leaves (low byte ^ data) in the top byte, so one step is:
#     crc' = shift24(crc & 0xFFFFFF00)  ^  shift32-of-top-byte(low byte ^ data)
# _HIGH[i] holds the effect of byte i of the old value, _LOW the data path.
def _shift_tables():
    def shift(value, bits):
        for _ in range(bits // 8):
            value = _TABLE[value >> 24] ^ ((value << 8) & 0xFFFFFFFF)
        return value
    high = [[shift(b << (8 * k), 32) for b in range(256)] for k in (1, 2, 3)]
    low = [shift(b, 32) for b in range(256)]
    return high, low


_HIGH, _LOW = _shift_tables()


def crc_bytes_as_words(data, crc=0xFFFFFFFF):
    h1, h2, h3 = _HIGH
    low = _LOW
    for byte in data:
        crc = (low[(crc ^ byte) & 0xFF] ^ h1[(crc >> 8) & 0xFF]
               ^ h2[(crc >> 16) & 0xFF] ^ h3[crc >> 24])
    return crc


def page_checksum(page):
    """The checksum for a page's bytes (its first 4 bytes are ignored)."""
    return crc_bytes_as_words(page[4:8] + page[12:16] + page[20:22],
                              crc_bytes_as_words(page[4:]))


def main_checksum(data):
    """The checksum for a `main.HMI` entry (its first 4 bytes are ignored)."""
    return crc_bytes_as_words(data[0x10:0x14] + data[4:8] + data[0x0a:0x0b] + b"\x4f",
                              crc_bytes_as_words(data[4:]))


def crc_words(data, crc=0xFFFFFFFF):
    """Feed `data` (a multiple of 4 bytes) as little-endian 32-bit words."""
    for (word,) in struct.iter_unpack("<I", data):
        crc ^= word
        for _ in range(4):
            crc = _TABLE[crc >> 24] ^ ((crc << 8) & 0xFFFFFFFF)
    return crc


def table_checksum(table):
    """The checksum for an entry table (count field + entries)."""
    return crc_words(b"ADEC", crc_words(table))
