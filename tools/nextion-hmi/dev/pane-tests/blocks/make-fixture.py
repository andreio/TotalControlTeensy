#!/usr/bin/env python3
"""Writes what the block tests read: a project as hmi-server sends it
(the JSON of /api/open) and the catalog (GET /api/catalog), without starting
a server or an editor.

    ./make-fixture.py OUT_DIR [FILE.HMI]

FILE.HMI defaults to the frozen copy of the real project,
~/.local/share/nextion-hmi-dev/samples/total-20261129.HMI, and is only read.
(Not the file the user works on: that one changes under the tests.)
Writes OUT_DIR/real.json and OUT_DIR/catalog.json.
"""
import importlib.machinery
import importlib.util
import json
import os
import sys
import types
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOL = HERE.parent.parent.parent


def load_server():
    loader = importlib.machinery.SourceFileLoader("hmi_server", str(TOOL / "hmi-server"))
    spec = importlib.util.spec_from_loader("hmi_server", loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


def main():
    out = Path(sys.argv[1])
    source = Path(sys.argv[2] if len(sys.argv) > 2 else "~/.local/share/nextion-hmi-dev/samples/total-20261129.HMI").expanduser()
    out.mkdir(parents=True, exist_ok=True)
    server = load_server()
    project = server.Project.load(str(source))
    session = types.SimpleNamespace(id="fixture", name=source.name, version=1)
    (out / "real.json").write_text(json.dumps(server.project_json(session, project)))
    (out / "catalog.json").write_text(json.dumps(server.catalog_json()))


if __name__ == "__main__":
    main()
