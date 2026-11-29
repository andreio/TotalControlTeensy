#!/usr/bin/env python3
"""Writes firmware.fixture.json: what GET /api/firmware is to answer for the
controller's sources (dev/CONTRACT.md, "Firmware"), worked out here with a few
regular expressions. It stands in for the endpoint in the flow tests; it is
not the server's parser.

    ./make-firmware-fixture.py [SRC_DIR] > firmware.fixture.json
"""
import json, os, re, sys

here = os.path.dirname(os.path.abspath(__file__))
src = sys.argv[1] if len(sys.argv) > 1 else os.path.normpath(os.path.join(here, "../../../../../src"))

def lines(name):
    with open(os.path.join(src, name), encoding="latin-1") as f:
        return f.read().split("\n")

def enum(name, entries_of):
    text = lines("nextion_main.h")
    out, inside = [], False
    for number, line in enumerate(text, 1):
        if re.match(r"\s*enum\s+%s\b" % entries_of, line):
            inside = True
            continue
        if inside and "}" in line:
            break
        m = inside and re.match(r"\s*([A-Za-z_]\w*)\s*=\s*(0x[0-9a-fA-F]+|\d+)", line)
        if m:
            out.append({"name": m.group(1), "value": int(m.group(2), 0), "at": {"file": name, "line": number}})
    return out

pages = enum("nextion_main.h", "NEXTION_PAGE")
touches = enum("nextion_main.h", "NEXTION_BUTTONS")
page_names = {p["name"] for p in pages}

# case NAME: places in the touch switch, and the page names their code tests.
main = lines("nextion_main.cpp")
by_name = {t["name"]: t for t in touches}
for t in touches:
    t["handledAt"], t["pages"] = [], []
current = None
for number, line in enumerate(main, 1):
    m = re.match(r"\s*case\s+([A-Za-z_]\w*)\s*:", line)
    if m:
        current = by_name.get(m.group(1))
        if current is not None:
            current["handledAt"].append({"file": "nextion_main.cpp", "line": number})
        continue
    if current is None:
        continue
    if re.match(r"\s*break\s*;", line) or re.match(r"\S", line):
        current = None
        continue
    for name in re.findall(r"pageNumber\s*==\s*([A-Za-z_]\w*)", line):
        if name in page_names and name not in current["pages"]:
            current["pages"].append(name)

commands = []
for name in sorted(os.listdir(src)):
    if not name.endswith((".cpp", ".h")):
        continue
    for number, line in enumerate(lines(name), 1):
        m = re.search(r'NEXTION_PRINT\(\s*"((?:[^"\\]|\\.)*)"\s*(?:,\s*(.*))?\)\s*;', line)
        if not m:
            continue
        fmt = m.group(1).replace('\\"', '"').replace("\\\\", "\\")
        entry = {"at": {"file": name, "line": number}, "format": fmt, "kind": "other", "args": (m.group(2) or "").strip()}
        if re.match(r"page\s", fmt):
            entry["kind"] = "page"
        else:
            s = re.match(r"([A-Za-z_%][\w%.\[\]]*)\.([A-Za-z_]\w*)=", fmt)
            if s:
                entry.update(kind="set", target=s.group(1), attribute=s.group(2))
        commands.append(entry)

json.dump({"available": True, "root": "src", "pages": pages, "touches": touches, "commands": commands},
          sys.stdout, indent=1)
print()
