#!/usr/bin/env python3
"""
Collect reference .zi fonts into a folder: every font of the given .HMI
projects (default: the development samples) and the catalog's keyboard fonts.

  dev/pane-tests/fonts/reference_fonts.py OUTDIR [PROJECT.HMI ...]

Projects are only read. Fonts with the same bytes are written once.
"""
import glob
import hashlib
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
sys.path.insert(0, ROOT)
from nextion_hmi import Project  # noqa: E402


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    projects = sys.argv[2:] or sorted(glob.glob(os.path.expanduser("~/.local/share/nextion-hmi-dev/samples/*.HMI")))
    seen = set()

    def keep(label, data):
        digest = hashlib.sha1(data).hexdigest()[:8]
        if digest in seen:
            return
        seen.add(digest)
        with open(os.path.join(out, "%s-%s.zi" % (label, digest)), "wb") as file:
            file.write(data)

    for path in projects:
        project = Project.load(path)
        stem = os.path.splitext(os.path.basename(path))[0]
        for entry in project.container.live_entries():
            if entry.name.endswith(".zi"):
                keep("%s-%s" % (stem, entry.name[:-3]), entry.data)
    for path in sorted(glob.glob(os.path.join(ROOT, "nextion_hmi", "catalog_data", "fonts", "*.zi"))):
        with open(path, "rb") as file:
            keep("catalog-" + os.path.basename(path)[:-3].split("-")[0], file.read())
    print("%d fonts in %s" % (len(seen), out))


if __name__ == "__main__":
    main()
