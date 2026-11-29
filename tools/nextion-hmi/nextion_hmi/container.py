"""
The .HMI container: a small FAT-like archive.

Layout (all integers little-endian), as observed in files saved by Nextion
Editor 1.60-1.68:

  0x000000  uint32 entry count
  0x000004  count x 28-byte entries:
              name[16]   NUL-padded; first byte 0x00 on deleted entries
              uint32     offset of the data from the start of the file
              uint32     size of the data
              uint8      deleted flag (1 = deleted)
              uint8[3]   unknown; looks like uninitialised padding
            4 bytes follow the last entry: the table's checksum (see
            checksum.py).
  0x080000  a second copy of the table (including the tail). The editor
            saves in steps and this copy can be one step behind the first, so
            it is a journal rather than a mirror; it is usually identical.
  DATA      the entries' data, back to back, in table order, with no gaps.
            Deleted entries keep their bytes. DATA starts at 0x700000 in
            current files and at 0x100000 in older ones; the file ends with
            the last entry.

Everything between the tables and DATA is zero except for leftovers of longer,
older tables and two markers in current files (ff ff ff ff at 0x380000 and
"ver21234" just before DATA). Those bytes are kept as read.

Entry names: `Program.s` (startup script), `comcode.sn`, `main.HMI` (project
settings), `N.pa` (pages), `N.zi` (fonts), `N.i` (pictures), `N.is` (picture
sources). The editor gives a new page, picture or font the lowest number no
live entry of that kind uses, so numbers of deleted ones come back.

Adding and removing. The editor deletes an entry by zeroing the first byte of
its name and setting the flag, and later puts new entries into such slots when
the data fits. This library does neither: `add` appends a new entry (table
and data), `remove` takes the entry and its data out of the file. The editor
accepts both, as it accepts any table whose offsets are consistent.
"""
import struct

from .checksum import table_checksum

ENTRY_SIZE = 28
BACKUP_TABLE_OFFSET = 0x80000


class HMIFormatError(ValueError):
    """The file doesn't have the layout this library understands."""


class Entry:
    """One table entry and its data."""

    __slots__ = ("raw_name", "deleted", "pad", "data")

    def __init__(self, raw_name, deleted, pad, data):
        self.raw_name = raw_name  # 16 bytes exactly as stored
        self.deleted = deleted    # the flag byte: 0 or 1
        self.pad = pad            # 3 unknown bytes
        self.data = data

    @property
    def name(self):
        """The entry's name, or None for a deleted entry (its name is garbage)."""
        if self.deleted or self.raw_name[0] == 0:
            return None
        return self.raw_name.split(b"\0", 1)[0].decode("latin-1")

    def __repr__(self):
        return "<Entry %s %d bytes>" % (self.name or "(deleted)", len(self.data))


class Container:
    """A parsed .HMI file. `to_bytes()` rebuilds the file from `entries`."""

    def __init__(self, entries, header, data_start):
        self.entries = entries
        self._header = header          # the bytes before DATA, as read
        self.data_start = data_start
        self._original_table = self._table_bytes()

    @classmethod
    def from_bytes(cls, raw):
        if len(raw) < 4:
            raise HMIFormatError("file too short")
        (count,) = struct.unpack_from("<I", raw, 0)
        table_end = 4 + count * ENTRY_SIZE
        if count == 0 or table_end + 4 > len(raw):
            raise HMIFormatError("bad entry count %d" % count)

        fields = []
        for i in range(count):
            fields.append(struct.unpack_from("<16sIIB3s", raw, 4 + i * ENTRY_SIZE))
        data_start = fields[0][1]
        if data_start < BACKUP_TABLE_OFFSET + table_end + 4 or data_start > len(raw):
            raise HMIFormatError("unexpected data start 0x%x" % data_start)

        entries = []
        position = data_start
        for raw_name, offset, size, deleted, pad in fields:
            if offset != position:
                raise HMIFormatError("entry data is not contiguous at 0x%x" % offset)
            if offset + size > len(raw):
                raise HMIFormatError("entry runs past the end of the file")
            entries.append(Entry(raw_name, deleted, pad, raw[offset:offset + size]))
            position = offset + size
        if position != len(raw):
            raise HMIFormatError("%d unexpected bytes after the last entry" % (len(raw) - position))

        container = cls(entries, raw[:data_start], data_start)
        if container._table_bytes() != raw[:table_end + 4]:
            raise HMIFormatError("the entry table's checksum is wrong")
        return container

    @classmethod
    def load(cls, path):
        with open(path, "rb") as f:
            return cls.from_bytes(f.read())

    def _table_bytes(self):
        out = [struct.pack("<I", len(self.entries))]
        offset = self.data_start
        for e in self.entries:
            out.append(struct.pack("<16sIIB3s", e.raw_name, offset, len(e.data), e.deleted, e.pad))
            offset += len(e.data)
        table = b"".join(out)
        return table + struct.pack("<I", table_checksum(table))

    def to_bytes(self):
        table = self._table_bytes()
        if BACKUP_TABLE_OFFSET + len(table) > self.data_start:
            raise HMIFormatError("too many entries for the header area")
        header = bytearray(self._header)
        if table != self._original_table:
            # A shorter table than the one read: blank what is left of the old
            # one rather than leave half an entry behind the new checksum.
            padded = table.ljust(len(self._original_table), b"\0")
            header[:len(padded)] = padded
            header[BACKUP_TABLE_OFFSET:BACKUP_TABLE_OFFSET + len(padded)] = padded
        return bytes(header) + b"".join(e.data for e in self.entries)

    def find(self, name):
        """The live entry called `name`, or None."""
        for e in self.entries:
            if e.name == name:
                return e
        return None

    def live_entries(self):
        return [e for e in self.entries if e.name is not None]

    def add(self, name, data):
        """Append a new entry called `name` and return it."""
        raw_name = name.encode("ascii")
        if not 0 < len(raw_name) < 16 or b"\0" in raw_name:
            raise ValueError("entry names are 1 to 15 ASCII characters: %r" % (name,))
        if self.find(name) is not None:
            raise ValueError("there already is an entry called %s" % name)
        if BACKUP_TABLE_OFFSET + 4 + (len(self.entries) + 1) * ENTRY_SIZE + 4 > self.data_start:
            raise HMIFormatError("too many entries for the header area")
        entry = Entry(raw_name.ljust(16, b"\0"), 0, b"\0\0\0", bytes(data))
        self.entries.append(entry)
        return entry

    def remove(self, name):
        """Take the live entry called `name` out of the file, data included."""
        entry = self.find(name)
        if entry is None:
            raise KeyError("no entry called %s" % name)
        if len(self.entries) == 1:
            raise ValueError("a file can't be left without entries")
        # By identity: entries have no equality of their own, but be explicit.
        self.entries = [e for e in self.entries if e is not entry]
        return entry
