#!/usr/bin/env python3
"""
New projects and device changes, judged by Nextion Editor: every file made
here must open and compile there.

  export NEXTION_COMPILE_HOME=~/.local/share/nextion-compile-mine
  dev/pane-tests/newproject/compile.py [--work DIR] [--real FILE.HMI] [--quick]

1. A spread of new projects: for every series its first model at 0 and 90
   degrees and its last model at 180 and 270, some of the other encodings, and
   other models in utf-8. Each is checked against the file Nextion Editor made
   for the same choices (tests/newproject_hashes.json: the same bytes) and
   compiled: 0 errors.
2. Per series, a new project at 90 degrees with the starter font and a text
   component from the catalog. It must compile in the Intelligent series, for
   which the catalog was harvested; for the other series the result is only
   reported.
3. Device changes on a copy of a real project (default: the development
   sample): each direction, another model, another encoding, all at once, and
   there and back. Each must compile with 0 errors. A change of series is
   compiled too and its errors shown: the editor converts nothing either.

Compiles take a few seconds each in a running editor; the whole run a few
minutes. Nothing is uploaded and the real project is only read.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOL = HERE.parent.parent.parent
sys.path.insert(0, str(TOOL))

from nextion_hmi import Project, catalog, device, newproject  # noqa: E402

HASHES = {(row[0], row[1], row[2], row[3], row[4]): row[5]
          for row in json.loads((TOOL / "tests" / "newproject_hashes.json").read_text())["projects"]}
failed = 0


def check(what, ok, detail=""):
    global failed
    if not ok:
        failed += 1
    print("%s %s%s" % ("ok  " if ok else "FAIL", what, "" if ok or not detail else "  " + str(detail)), flush=True)
    return ok


def compile_file(path):
    """(the compiler's summary line, the whole output)."""
    result = subprocess.run([sys.executable, str(TOOL / "nextion-compile"), str(path),
                             str(path.with_suffix(".tft"))], capture_output=True, text=True)
    output = result.stdout + result.stderr
    summary = re.search(r"Compile[^\n]*\d+ Errors?, *\d+ Warnings?[^\n]*", output)
    path.with_suffix(".tft").unlink(missing_ok=True)
    return (summary.group(0) if summary else output.strip().splitlines()[-1] if output.strip() else "no output"), output


def clean(summary):
    return bool(re.search(r"Compile Successful.* 0 Errors", summary))


def spread(quick):
    wanted = []
    for series in device.series():
        first, last = series["models"][0]["name"], series["models"][-1]["name"]
        wanted += [(first, 0, None), (first, 90, None), (last, 180, None), (last, 270, None)]
    basic = device.series()[0]["models"][0]["name"]
    wanted += [(basic, 0, name) for name in ("ascii", "utf-8", "gb2312", "shift-jis", "windows-1256")]
    # Other models with another encoding and direction, as the harvest made them.
    wanted += [(model, direction, encoding) for (model, direction, encoding, a, b) in HASHES
               if encoding == "utf-8" and model != basic]
    return wanted[::5] if quick else wanted


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--work", default=os.path.join(os.environ.get("TMPDIR", "/tmp"), "newproject-compile"))
    parser.add_argument("--real", default=os.path.expanduser("~/.local/share/nextion-hmi-dev/samples/total.HMI"),
                        help="the project whose device settings are changed (only read)")
    parser.add_argument("--quick", action="store_true", help="a fifth of the new projects, and fewer changes")
    args = parser.parse_args()
    if not os.environ.get("NEXTION_COMPILE_HOME"):
        sys.exit("set NEXTION_COMPILE_HOME to an editor environment of your own (see dev/README.md)")
    work = Path(args.work).expanduser()
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)

    # ---- 1. new projects ----
    for model, direction, encoding in spread(args.quick):
        tag = "%s-%d-%s" % (model, direction, encoding or "default")
        project = newproject.new_project(model, direction=direction, encoding=encoding)
        path = work / (tag + ".HMI")
        project.save(path)
        same = hashlib.sha256(path.read_bytes()).hexdigest() == HASHES.get((model, direction, encoding, False, False))
        summary, _ = compile_file(path)
        check("%-34s the editor's own bytes: %s; %s" % (tag, "yes" if same else "NO", summary), same and clean(summary))
        path.unlink()

    # ---- 2. the starter font and the catalog's components, per series ----
    for series in device.series():
        model = series["models"][0]
        project = newproject.new_project(model["name"], direction=90, starter_font=True)
        page = project.page(0)
        text = catalog.new_component(116, "t0")
        text.move(x=4, y=4)
        page.add_component(text)
        path = work / ("text-%s.HMI" % model["name"])
        project.save(path)
        summary, output = compile_file(path)
        ok = clean(summary)
        errors = [line for line in output.splitlines() if line.startswith("Error:") and "Compile failed" not in line]
        if series["name"] == "Intelligent":
            check("%s, 90, the starter font and a text: %s" % (model["name"], summary), ok, errors[:3])
        else:
            print("%s %s (%s), 90, the starter font and a text from the Intelligent catalog: %s %s"
                  % ("ok  " if ok else "note", model["name"], series["name"], summary, errors[:3]), flush=True)

    # ---- 3. device changes on a real project ----
    real = Path(args.real).expanduser()
    changes = [("direction 90", {"direction": 90}), ("direction 180", {"direction": 180}),
               ("direction 270", {"direction": 270}),
               ("another model of the series", {"model": "NX8048P070_011"}),
               ("encoding iso-8859-1", {"encoding": "iso-8859-1"}),
               ("model, direction and encoding at once", {"model": "NX1060P101_011", "direction": 270, "encoding": "ascii"})]
    if args.quick:
        changes = changes[:1] + changes[-1:]
    for name, wanted in changes:
        project = Project.load(real)
        if project.device()["series"] != "Intelligent" and "model" in wanted:
            continue
        answer = project.set_device(**wanted)
        path = work / ("device-%s.HMI" % re.sub(r"\W+", "-", name))
        project.save(path)
        summary, output = compile_file(path)
        check("%s: %s" % (name, summary), clean(summary), "; ".join(answer["changes"][:2]))
        path.unlink()
    # There and back again is the project it was.
    project = Project.load(real)
    before = project.to_bytes()
    settings = project.device()
    project.set_device(direction=(settings["direction"] + 90) % 360)
    project.set_device(direction=settings["direction"])
    check("turned and turned back, the project is byte for byte what it was", project.to_bytes() == before)
    # Another series: nothing is converted, and the compiler says what the series lacks.
    project = Project.load(real)
    target = "NX4827T043_011" if project.device()["series"] != "Basic" else "NX4827P043_011"
    project.set_device(model=target)
    path = work / "device-series.HMI"
    project.save(path)
    summary, output = compile_file(path)
    errors = [line for line in output.splitlines() if line.startswith("Error:")]
    print("note the project moved to %s: %s %s" % (target, summary, errors[:3]), flush=True)

    print("ok   new projects and device changes compile" if failed == 0 else "FAIL %d failed" % failed)
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
