"""
Command line for the .HMI library.

  hmi info FILE.HMI                 what's in the file
  hmi dump FILE.HMI [-o DIR]        pages as text (one file per page with -o)
  hmi verify FILE.HMI [...]         check that read-then-write is byte-identical
  hmi check  FILE.HMI               find code mistakes without compiling, and
                                    components too small for Nextion Editor
  hmi ids FILE.HMI [--format table|c|json] [--page NAME] [--all]
                                    page, component and picture ids, as a
                                    table, as C enums for firmware, or as JSON
  hmi ids OLD.HMI --diff NEW.HMI    ids that moved, and what was added or
                                    removed; exit status 1 if any id moved
  hmi ids FILE.HMI --firmware [DIR] what the firmware sources expect and the
                                    project doesn't have; exit status 1 if any
  hmi firmware [DIR] [--format json]
                                    what the firmware sources say about the
                                    display: page ids, touch ids, commands
  hmi blocks FILE.HMI [--format json]
                                    the web pane's block markers, per page
  hmi set FILE.HMI -o NEW.HMI PAGE.COMPONENT.ATTR=VALUE [...]
                                    write an edited copy
  hmi models [WORDS] [--format json]
                                    the display models Nextion Editor offers
                                    (all, or those matching: 4827, 7.0, 800x480)
  hmi new OUT.HMI --model NX4827P043_011 [--direction 0|90|180|270]
          [--encoding NAME] [--starter-font]
                                    a new project, as the editor's File > New
                                    makes one
  hmi device FILE.HMI [-o NEW.HMI --model M --direction D --encoding E]
                                    the project's display model, direction and
                                    encoding; with -o, a copy with them changed
                                    the way the editor's Device dialog does it

`set` examples:
  main.loop0.txt=ABC           text
  main.loop0.x=10              x, y, w, h also update endx/endy
  main.loop0.pco=0xF800        integers in decimal or hex
  main.edit.codesup=@up.txt    event code from a file
  macro.blink_all=@blink.txt   create or replace the macro blink_all

`set` never writes over an existing file.

`ids`: an id is a position (of the page among the pages, of the component in
its page, of the picture among the pictures), and firmware hard-codes it.
`--format c` leaves out the page's own component, free ids and, without --all,
components that are never touched (timers, variables). With one page (--page)
names are plain (EDIT) and pictures are left out; with several each name gets
its page's in front (MAIN_EDIT), because C enumerators share one namespace;
--prefix page|none overrides that. `--diff` matches pages and components by
name and pictures by content.

`firmware`, `ids --firmware`: DIR is the folder with the controller's C/C++
sources; without it, the folder named by NEXTION_FIRMWARE_SRC, else `src/` of
the repository this tool is in. The sources are only read.

`new`, `device`: the encodings are the editor's names (`hmi models --encodings`
lists them; the editor's own default is iso-8859-1). `new --starter-font` adds
the small ASCII font the editor brings with its keyboard pages; without a font
a project can't show text. `device` says what each change does and what it
leaves for you (components off the new screen, text that isn't converted).
"""
import argparse
import json
import os
import sys

from . import Container, HMIFormatError, Project, blocks, firmware, ids
from .page import EVENT_NAMES, TEXT_ATTRIBUTES


def page_text(project, entry_name, page_id):
    page = project.pages[entry_name]
    lines = ["Page %s: %s  (%s, %d components)"
             % ("?" if page_id is None else page_id, page.name, entry_name, len(page.components))]
    for c in page.components:
        lines.append("")
        lines.append("  %s  [%s, id %d]" % (c.name, c.type_name, c.id))
        for name in c.attributes:
            if name in ("objname", "type", "id"):
                continue
            value = c.get(name)
            lines.append("    %s = %s" % (name, repr(value) if isinstance(value, str) else value))
        for section, code in c.events.items():
            if not code:
                continue
            lines.append("    %s (%s):" % (EVENT_NAMES.get(section, section), section))
            lines.extend("        " + line for line in code)
    return "\n".join(lines) + "\n"


def ordered_pages(project):
    """[(page id or None, entry name)] for every parsed page."""
    try:
        order = project.page_order()
    except HMIFormatError:
        order = []
    out = [(i, name) for i, name in enumerate(order) if name in project.pages]
    out += [(None, name) for name in project.pages if name not in order]
    return out


def cmd_info(args):
    project = Project.load(args.file)
    container = project.container
    print("%s: %d bytes, data from 0x%x" % (args.file, len(container.to_bytes()), container.data_start))
    print("model: %s, saved by editor 1.%d" % (project.model_name, project.editor_version))
    print("\nentries:")
    for e in container.entries:
        print("  %-12s %9d bytes" % (e.name or "(deleted)", len(e.data)))
    print("\npages:")
    for page_id, name in ordered_pages(project):
        page = project.pages[name]
        kinds = {}
        for c in page.components[1:]:
            kinds[c.type_name] = kinds.get(c.type_name, 0) + 1
        summary = ", ".join("%d %s" % (n, k) for k, n in sorted(kinds.items()))
        print("  %s  %-14s %-6s %s" % ("?" if page_id is None else page_id, page.name, name, summary))
    for name, reason in project.unparsed_pages.items():
        print("  !  %s could not be parsed: %s" % (name, reason))
    return 0


def cmd_dump(args):
    project = Project.load(args.file)
    if args.output:
        os.makedirs(args.output, exist_ok=True)
        if project.startup_script is not None:
            with open(os.path.join(args.output, "Program.s.txt"), "w", encoding="utf-8", newline="") as f:
                f.write(project.startup_script)
    macros = "".join("macro %s\n%s\n" % (name, "".join("    %s\n" % line for line in code.split("\n") if line))
                     for name, code in project.macros())
    if args.output:
        with open(os.path.join(args.output, "Macros.txt"), "w", encoding="utf-8") as f:
            f.write(macros)
    elif macros:
        sys.stdout.write(macros + "\n")
    for page_id, name in ordered_pages(project):
        text = page_text(project, name, page_id)
        if args.output:
            path = os.path.join(args.output, "%s.txt" % project.pages[name].name)
            with open(path, "w", encoding="utf-8") as f:
                f.write(text)
        else:
            sys.stdout.write(text + "\n")
    return 0


def cmd_verify(args):
    status = 0
    for path in args.files:
        with open(path, "rb") as f:
            raw = f.read()
        try:
            project = Project(Container.from_bytes(raw))
        except HMIFormatError as e:
            print("%s: FAILED to parse: %s" % (path, e))
            status = 1
            continue
        identical = project.to_bytes() == raw
        components = sum(len(p.components) for p in project.pages.values())
        print("%s: %s; %d pages and %d components parsed%s"
              % (path, "byte-identical" if identical else "DIFFERS after read/write",
                 len(project.pages), components,
                 "".join("; %s not parsed (%s)" % item for item in project.unparsed_pages.items())))
        if not identical or project.unparsed_pages:
            status = 1
    return status


def cmd_check(args):
    project = Project.load(args.file)
    problems = project.check()
    for where, number, message in problems:
        print("%s, line %d: %s" % (where, number, message))
    # Not code, but as fatal: the editor does not open the project at all.
    sizes = project.size_problems()
    for where, message in sizes:
        print("%s: %s" % (where, message))
    if not problems and not sizes:
        print("no problems found")
    return 1 if problems or sizes else 0


def cmd_ids(args):
    project = Project.load(args.file)
    pages = project.id_map()
    # Pictures belong to the project, not to a page: --page leaves them out.
    pictures = ids.picture_map(project) if args.page is None else None

    def chosen(pages, where):
        if args.page is None:
            return pages
        found = [page for page in pages if page["name"] == args.page]
        if not found:
            raise KeyError("no page %r in %s" % (args.page, where))
        return found

    try:
        if args.diff and args.firmware is not None:
            print("error: --diff and --firmware are two different comparisons", file=sys.stderr)
            return 2
        if args.diff:
            if args.format == "c":
                print("error: --diff has no C format", file=sys.stderr)
                return 2
            other = Project.load(args.diff)
            new = other.id_map()
            new_pictures = ids.picture_map(other)
            changes = ids.diff(pages, new)
            if args.page is not None:
                if not any(page["name"] == args.page for page in pages + new):
                    raise KeyError("no page %r in either file" % args.page)
                changes = [c for c in changes if c["page"] == args.page]
            else:
                changes += ids.diff_pictures(pictures, new_pictures)
            moved = ids.moved(changes)
            if args.format == "json":
                print(json.dumps(changes, indent=1))
            else:
                for line in ids.diff_text(changes, new, new_pictures):
                    print(line)
                if not changes:
                    print("no page, component or picture was added, removed or moved")
                elif moved:
                    print("%d id%s changed: firmware that uses %s must follow"
                          % (len(moved), "" if len(moved) == 1 else "s",
                             "it" if len(moved) == 1 else "them"))
                else:
                    print("no existing id changed")
            return 1 if moved else 0
        pages = chosen(pages, args.file)
    except KeyError as e:
        print("error: %s" % e.args[0], file=sys.stderr)
        return 2
    if args.firmware is not None:
        return firmware_check(args, pages, pictures)
    if args.format == "json":
        print(json.dumps({"pages": pages} if pictures is None
                         else {"pages": pages, "pictures": pictures}, indent=1))
    elif args.format == "c":
        prefix = {"auto": None, "page": True, "none": False}[args.prefix]
        sys.stdout.write(ids.c_enums(pages, page_ids=args.page is None, include_nonvisual=args.all,
                                     prefix=prefix, source=os.path.basename(args.file),
                                     pictures=pictures))
    else:
        sys.stdout.write(ids.table(pages))
        if pictures is not None:
            sys.stdout.write("\n" + ids.picture_table(pictures))
    return 0


def firmware_check(args, pages, pictures):
    """`hmi ids FILE --firmware [DIR]`."""
    if args.format == "c":
        print("error: --firmware has no C format", file=sys.stderr)
        return 2
    info = firmware.read_firmware(args.firmware or None)
    if not info["available"]:
        print("error: no firmware sources in %s" % info["root"], file=sys.stderr)
        return 2
    problems = firmware.compare(info, pages, pictures)
    if args.format == "json":
        print(json.dumps(problems, indent=1))
        return 1 if problems else 0
    for problem in problems:
        print("%s:%d: %s" % (problem["at"]["file"], problem["at"]["line"], problem["message"]))
    names = {page["id"]: page["name"] for page in pages}
    checked = ["%s = %d (%s)" % (entry["name"], entry["value"], names[entry["value"]])
               for entry in info["pages"] if entry["value"] in names]
    print("%s: %d page id%s, %d touch id%s and %d command%s in %s"
          % ("no mismatch" if not problems else
             "%d mismatch%s" % (len(problems), "" if len(problems) == 1 else "es"),
             len(info["pages"]), "" if len(info["pages"]) == 1 else "s",
             len(info["touches"]), "" if len(info["touches"]) == 1 else "s",
             len(info["commands"]), "" if len(info["commands"]) == 1 else "s", info["root"]))
    if checked:
        print("pages by id: %s" % ", ".join(checked))
    return 1 if problems else 0


def cmd_firmware(args):
    info = firmware.read_firmware(args.dir)
    if args.format == "json":
        print(json.dumps(info, indent=1))
    else:
        sys.stdout.write(firmware.text(info))
    return 0 if info["available"] else 1


def cmd_blocks(args):
    listing = blocks.project_blocks(Project.load(args.file))
    if args.format == "json":
        print(json.dumps(listing, indent=1))
    else:
        sys.stdout.write(blocks.text(listing))
    return 0


def read_value(value):
    if value.startswith("@"):
        with open(value[1:], encoding="latin-1", newline="") as f:
            return f.read()
    return value


def apply_assignment(project, assignment):
    target, equals, value = assignment.partition("=")
    parts = target.split(".")
    if equals and len(parts) == 2 and parts[0] == "macro":
        macros = project.macros()
        names = [name for name, _ in macros]
        code = read_value(value)
        if parts[1] in names:
            macros[names.index(parts[1])] = (parts[1], code)
        else:
            macros.append((parts[1], code))
        project.set_macros(macros)
        return
    if not equals or len(parts) != 3:
        raise ValueError("expected PAGE.COMPONENT.ATTR=VALUE, got %r" % assignment)
    page_key, component_name, attr = parts
    page = project.page(int(page_key) if page_key.isdigit() else page_key)
    component = page.component(component_name)
    if attr.startswith("codes"):
        component.set_event_code(attr, read_value(value))
    elif attr in TEXT_ATTRIBUTES:
        component.set(attr, value)
    elif attr in ("x", "y", "w", "h"):
        component.move(**{attr: int(value, 0)})
    else:
        component.set(attr, int(value, 0))


def cmd_set(args):
    project = Project.load(args.file)
    before = project.to_bytes()
    try:
        for assignment in args.assignments:
            apply_assignment(project, assignment)
    except (KeyError, ValueError, TypeError, OSError) as e:
        print("error: %s" % (e.args[0] if isinstance(e, KeyError) else e), file=sys.stderr)
        return 1
    changed = project.modified_pages()
    if project.to_bytes() != before and not changed:
        changed = ["macros"]
    if not changed:
        print("nothing changed; not writing %s" % args.output, file=sys.stderr)
        return 1
    for where, message in project.size_problems():
        print("warning: %s is %s" % (where, message), file=sys.stderr)
    try:
        project.save(args.output)
    except FileExistsError:
        print("error: %s already exists" % args.output, file=sys.stderr)
        return 1
    print("wrote %s (changed: %s)" % (args.output, ", ".join(changed)))
    return 0


def cmd_models(args):
    from . import device
    if args.encodings:
        for encoding in device.encodings():
            print("%-16s code 0x%02x%s" % (encoding["name"], encoding["code"],
                                           "  (the editor's default)"
                                           if encoding["name"] == device.default_encoding() else ""))
        return 0
    words = [w.lower().replace("\u00d7", "x").replace("_", "") for w in args.words]
    found = []
    for model in device.models():
        text = ("%s %s %dx%d %dx%d %s" % (model["name"], model["inch"], model["width"], model["height"],
                                          model["height"], model["width"], model["series"])
                ).lower().replace("_", "")
        if all(word in text for word in words):
            found.append(model)
    if args.format == "json":
        print(json.dumps(found, indent=1))
        return 0 if found else 1
    series = None
    for model in found:
        if model["series"] != series:
            series = model["series"]
            print("%s%s (series %d)" % ("" if model is found[0] else "\n", series, model["seriesCode"]))
        print("  %-16s %4s\"  %4d x %-4d  flash %-5s RAM %-7d %-5s id 0x%08x"
              % (model["name"], model["inch"], model["width"], model["height"], model["flash"],
                 model["ram"], model["frequency"], model["id"]))
    if not found:
        print("no display model matches %s" % " ".join(args.words), file=sys.stderr)
        return 1
    return 0


def device_text(settings):
    model = settings["model"]
    return "%s, %s at %s\u00b0, text in %s" % (
        device_label(model) if model else "unknown model 0x%08x" % settings["modelId"],
        "%d x %d" % (settings["width"], settings["height"]) if settings["width"] else "screen size unknown",
        "?" if settings["direction"] is None else settings["direction"],
        settings["encoding"] or "an unknown encoding (code %d)" % settings["encodingCode"])


def device_label(model):
    from . import device
    return device.model_label(model)


def cmd_new(args):
    from . import newproject
    try:
        project = newproject.new_project(args.model, direction=args.direction, encoding=args.encoding,
                                         starter_font=args.starter_font)
        project.save(args.output)
    except FileExistsError:
        print("error: %s already exists" % args.output, file=sys.stderr)
        return 1
    except (KeyError, ValueError) as e:
        print("error: %s" % (e.args[0] if isinstance(e, KeyError) else e), file=sys.stderr)
        return 1
    print("wrote %s: %s" % (args.output, device_text(project.device())))
    return 0


def cmd_device(args):
    project = Project.load(args.file)
    wanted = {name: getattr(args, name) for name in ("model", "direction", "encoding")
              if getattr(args, name) is not None}
    if not wanted:
        print(device_text(project.device()))
        return 0
    if not args.output:
        print("error: give -o NEW.HMI for the changed copy", file=sys.stderr)
        return 2
    try:
        answer = project.set_device(**wanted)
    except (KeyError, ValueError) as e:
        print("error: %s" % (e.args[0] if isinstance(e, KeyError) else e), file=sys.stderr)
        return 1
    if not answer["changes"]:
        print("nothing changed; not writing %s" % args.output, file=sys.stderr)
        return 1
    for line in answer["changes"]:
        print(line)
    for line in answer["warnings"]:
        print("warning: %s" % line, file=sys.stderr)
    try:
        project.save(args.output)
    except FileExistsError:
        print("error: %s already exists" % args.output, file=sys.stderr)
        return 1
    print("wrote %s: %s" % (args.output, device_text(project.device())))
    return 0


def main(argv=None):
    parser = argparse.ArgumentParser(prog="hmi", description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("info", help="list entries and pages")
    p.add_argument("file")
    p.set_defaults(func=cmd_info)

    p = sub.add_parser("dump", help="print pages as text")
    p.add_argument("file")
    p.add_argument("-o", "--output", metavar="DIR", help="write one text file per page here")
    p.set_defaults(func=cmd_dump)

    p = sub.add_parser("verify", help="check the read/write round trip")
    p.add_argument("files", nargs="+")
    p.set_defaults(func=cmd_verify)

    p = sub.add_parser("check", help="find code mistakes the compiler would reject, and "
                                           "components Nextion Editor refuses to load")
    p.add_argument("file")
    p.set_defaults(func=cmd_check)

    p = sub.add_parser("ids", help="page, component and picture ids; compare two files, "
                                   "or a file and the firmware")
    p.add_argument("file")
    p.add_argument("--format", choices=("table", "c", "json"), default="table")
    p.add_argument("--page", metavar="NAME", help="only this page")
    p.add_argument("--all", action="store_true",
                   help="in C, also list components that are never touched (timers, variables)")
    p.add_argument("--prefix", choices=("auto", "page", "none"), default="auto",
                   help="in C, put the page name before component names "
                        "(auto: when more than one page is printed)")
    p.add_argument("--diff", metavar="NEW.HMI",
                   help="compare with this newer file instead of listing")
    p.add_argument("--firmware", metavar="DIR", nargs="?", const="",
                   help="compare with the firmware sources in DIR instead of listing "
                        "(default: NEXTION_FIRMWARE_SRC, else src/ of this repository)")
    p.set_defaults(func=cmd_ids)

    p = sub.add_parser("firmware", help="what the firmware sources expect of the display")
    p.add_argument("dir", nargs="?", metavar="DIR",
                   help="the folder with the sources (default: NEXTION_FIRMWARE_SRC, "
                        "else src/ of this repository)")
    p.add_argument("--format", choices=("text", "json"), default="text")
    p.set_defaults(func=cmd_firmware)

    p = sub.add_parser("blocks", help="the web pane's block markers")
    p.add_argument("file")
    p.add_argument("--format", choices=("text", "json"), default="text")
    p.set_defaults(func=cmd_blocks)

    p = sub.add_parser("set", help="write an edited copy")
    p.add_argument("file")
    p.add_argument("-o", "--output", required=True, metavar="NEW.HMI")
    p.add_argument("assignments", nargs="+", metavar="PAGE.COMPONENT.ATTR=VALUE | macro.NAME=CODE")
    p.set_defaults(func=cmd_set)

    p = sub.add_parser("models", help="the display models Nextion Editor offers")
    p.add_argument("words", nargs="*", metavar="WORDS",
                   help="only models matching every word: part of a part number, a size, a resolution")
    p.add_argument("--format", choices=("text", "json"), default="text")
    p.add_argument("--encodings", action="store_true", help="list the character encodings instead")
    p.set_defaults(func=cmd_models)

    p = sub.add_parser("new", help="create a project, as the editor's File > New does")
    p.add_argument("output", metavar="OUT.HMI")
    p.add_argument("--model", required=True, help="a part number from `hmi models`, e.g. NX4827P043_011")
    p.add_argument("--direction", type=int, choices=(0, 90, 180, 270), default=0)
    p.add_argument("--encoding", help="one of `hmi models --encodings` (default: iso-8859-1)")
    p.add_argument("--starter-font", action="store_true",
                   help="add the editor's small ASCII font, so that text can be shown")
    p.set_defaults(func=cmd_new)

    p = sub.add_parser("device", help="show or change the display model, direction and encoding")
    p.add_argument("file")
    p.add_argument("-o", "--output", metavar="NEW.HMI", help="write the changed copy here")
    p.add_argument("--model", help="a part number from `hmi models`")
    p.add_argument("--direction", type=int, choices=(0, 90, 180, 270))
    p.add_argument("--encoding", help="one of `hmi models --encodings`")
    p.set_defaults(func=cmd_device)

    args = parser.parse_args(argv)
    try:
        return args.func(args)
    except (HMIFormatError, OSError) as e:
        print("error: %s" % e, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
