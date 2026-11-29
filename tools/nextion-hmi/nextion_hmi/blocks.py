"""
The web pane's block markers, read back from a project.

A block (a button, a toggle, a tile, ...) is knowledge the pane keeps on top
of ordinary components. It is stored as comment lines in event code, so it
travels in the .HMI, shows in Nextion Editor as comments and costs nothing on
the display (dev/CONTRACT.md, "Blocks and flow"):

  //@block NAME KIND {json}   in a page's first event: one block of that page
  //@theme {json}             in Program.s: project-wide settings (and other
                              //@word lines of that shape, with or without
                              names before the {json})
  //@+ more                   continues the marker line before it; the text
                              after "//@+ " is appended as it stands
  //@gen NAME ... //@/gen     code the pane generated for a block
  //@shared NAME ... //@end   linked code (README, "Linked code")

To the compiler, to `hmi check` and to the rest of this library all of these
are comments. This module only lists the `//@block` lines per page and the
project-level markers of Program.s, for `hmi blocks`; what a block means and
whether its components still match is the pane's business
(`src/editor/displayEditor/blocks/` in the totalcontrol repository).
"""
import json
import re

_MARKER = re.compile(r"\s*//@(\S+)(?:\s(.*))?\Z", re.S)
_CONTINUES = re.compile(r"\s*//@\+ ?(.*)\Z", re.S)
# Markers that are not descriptions: they bracket code.
BRACKETS = ("shared", "end", "gen", "/gen")


def markers(lines):
    """[(line number from 1, word, text)] for the `//@word text` lines among
    `lines`, each with its `//@+ ` continuation lines joined on."""
    found = []
    open_marker = None
    for number, line in enumerate(lines, 1):
        more = _CONTINUES.match(line)
        if more:
            if open_marker is not None:
                open_marker[2] += more.group(1) or ""
            continue
        marker = _MARKER.match(line)
        open_marker = [number, marker.group(1), marker.group(2) or ""] if marker else None
        if marker:
            found.append(open_marker)
    return [tuple(marker) for marker in found]


def _parts(text):
    """(words, data, error) of a marker's text: the words before its JSON
    object, and the object (None if there is none, or, with `error` set, if
    it doesn't parse)."""
    head, brace, rest = text.partition("{")
    words = head.split()
    if not brace:
        return words, None, None
    try:
        data = json.loads(brace + rest)
    except ValueError as e:
        return words, None, "not valid JSON: %s" % e
    return words, data, None


def page_blocks(page):
    """The `//@block` markers in a page's event code:
    [{"name", "kind", "data", "error", "component", "event", "line"}].
    `data` is the marker's JSON object (None with `error` set if it doesn't
    parse, None without if there is none). Every event of the page is looked
    at, not only the first."""
    out = []
    for component in page.components:
        for section, lines in component.events.items():
            for number, word, text in markers(lines):
                if word != "block":
                    continue
                words, data, error = _parts(text)
                if len(words) != 2:
                    error = "expected //@block NAME KIND {json}"
                out.append({"name": words[0] if words else "", "kind": words[1] if len(words) > 1 else "",
                            "data": data, "error": error,
                            "component": component.name, "event": section, "line": number})
    return out


def project_markers(program):
    """The project-level markers of Program.s (`//@theme {json}` and others of
    that shape): [{"marker", "words", "data", "error", "line"}]; `words` are
    what stands between the marker and its JSON object, usually nothing."""
    out = []
    for number, word, text in markers((program or "").replace("\r\n", "\n").split("\n")):
        if word in BRACKETS:
            continue
        words, data, error = _parts(text)
        out.append({"marker": word, "words": words, "data": data, "error": error, "line": number})
    return out


def project_blocks(project):
    """{"pages": [{"id", "name", "blocks": [...]}], "project": [...]}: every
    page with its `page_blocks`, and the `project_markers` of Program.s."""
    pages = [{"id": index, "name": page.name, "blocks": page_blocks(page)}
             for index, page in enumerate(project.pages.values())]
    return {"pages": pages, "project": project_markers(project.startup_script)}


def text(listing):
    """`project_blocks` as readable text."""
    lines = []

    def described(item):
        if item["error"]:
            return "!! %s" % item["error"]
        return "" if item["data"] is None else json.dumps(item["data"], separators=(",", ":"),
                                                          ensure_ascii=False)
    for page in listing["pages"]:
        if not page["blocks"]:
            continue
        lines.append("page %d: %s  (%d block%s)" % (page["id"], page["name"], len(page["blocks"]),
                                                    "" if len(page["blocks"]) == 1 else "s"))
        width = max(len(block["name"]) for block in page["blocks"])
        kinds = max(len(block["kind"]) for block in page["blocks"])
        for block in page["blocks"]:
            lines.append(("  %-*s  %-*s  %s" % (width, block["name"], kinds, block["kind"],
                                               described(block))).rstrip())
        lines.append("")
    if listing["project"]:
        lines.append("Program.s")
        for marker in listing["project"]:
            lines.append(("  %s  %s" % (" ".join([marker["marker"]] + marker["words"]),
                                       described(marker))).rstrip())
        lines.append("")
    if not lines:
        return "no block markers\n"
    return "\n".join(lines[:-1]) + "\n"
