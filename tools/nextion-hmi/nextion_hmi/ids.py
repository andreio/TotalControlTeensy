"""
The ids a display project gives its pages, components and pictures, for the
firmware that talks to the display.

On the display an id is a position: page ids are the order of the pages, and a
component's id is its place in its page (the page itself is component 0). The
compiler numbers components by that order and ignores the stored `id`
attribute. Touch events arrive as (page id, component id), so firmware
hard-codes these numbers, and a project change that moves one silently breaks
it. This module lists the ids, turns them into C enums, and compares two
versions of a project:

  id_map(project)            pages in id order, each with its components
  diff(old, new)             what was added or removed, and which ids moved
  c_enums(map, ...)          C source to paste into firmware
  table(map)                 the same as readable text

Pictures are the same story: a picture's id is its position in the project's
picture list, and code and firmware write it as a plain number (`r3.picc=3`).

  picture_map(project)       the pictures in id order
  diff_pictures(old, new)    which were added, removed, replaced or moved
  c_picture_enum(map)        C source;  picture_table(map)  readable text

A picture has no name of its own to match two versions by, so `diff_pictures`
goes by content: the same picture bytes at another id is a picture that
moved. Where the file name is known (resources.py) it is shown.

`hmi ids` is the command line for all of it. Keeping ids in place when a
component is removed is `Page.remove_component` (see page.py); for pictures it
is `Project.remove_picture` (see project.py).
"""
import hashlib
import re

from .page import is_placeholder


def id_map(project):
    """[{"id", "name", "entry", "components": [{"id", "name", "type",
    "type_name", "visual", "placeholder"}]}]: the pages in id order, each with
    its components in id order (the first is the page's own component).

    An id is the position, which is what the display goes by. `visual` is
    False for components with no place on screen (timer, variable);
    `placeholder` marks a Variable named `_free<N>` that only keeps an id
    free. Pages that main.HMI doesn't list have no id and are left out."""
    try:
        order = project.page_order()
    except Exception:
        order = list(project.pages)
    pages = []
    for page_id, entry in enumerate(order):
        page = project.pages.get(entry)
        if page is None:
            continue
        pages.append({
            "id": page_id,
            "name": page.name,
            "entry": entry,
            "components": [{
                "id": index,
                "name": page.name if index == 0 else component.name,
                "type": component.type,
                "type_name": component.type_name,
                "visual": "x" in component.attributes,
                "placeholder": index > 0 and is_placeholder(component),
            } for index, component in enumerate(page.components)],
        })
    return pages


def diff(old, new):
    """Compare two id maps (or two Projects). Pages are matched by name,
    components by name within their page; placeholders are nobody.

    Returns [{"page", "component", "from", "to"}] in the order of `old`, then
    what is new: `component` is None for a page's own id; `from` is None for
    something added, `to` is None for something removed, and both are set
    (and differ) for an id that moved. The components of a page that was
    added or removed as a whole are not listed one by one."""
    old = old if isinstance(old, list) else id_map(old)
    new = new if isinstance(new, list) else id_map(new)

    def by_name(items):
        found = {}
        for item in items:
            if not item.get("placeholder"):
                found.setdefault(item["name"], item)
        return found

    changes = []
    old_pages, new_pages = by_name(old), by_name(new)
    for name, page in old_pages.items():
        other = new_pages.get(name)
        if other is None:
            changes.append({"page": name, "component": None, "from": page["id"], "to": None})
            continue
        if other["id"] != page["id"]:
            changes.append({"page": name, "component": None, "from": page["id"], "to": other["id"]})
        was, now = by_name(page["components"][1:]), by_name(other["components"][1:])
        for component, item in was.items():
            to = now[component]["id"] if component in now else None
            if to != item["id"]:
                changes.append({"page": name, "component": component, "from": item["id"], "to": to})
        for component, item in now.items():
            if component not in was:
                changes.append({"page": name, "component": component, "from": None, "to": item["id"]})
    for name, page in new_pages.items():
        if name not in old_pages:
            changes.append({"page": name, "component": None, "from": None, "to": page["id"]})
    return changes


def moved(changes):
    """The entries of a `diff` or `diff_pictures` in which an existing id
    changed."""
    return [c for c in changes if c["from"] is not None and c["to"] is not None
            and c["from"] != c["to"]]


# ---- pictures -----------------------------------------------------------------

def picture_map(project):
    """[{"id", "name", "entry", "width", "height", "free", "hash"}]: the
    pictures in id order. `name` is the file the picture was imported from,
    where the project says (else None); `free` marks the stand-in that keeps a
    deleted picture's id taken; `hash` identifies the picture as the display
    gets it (the `N.i` entry), to recognise it in another version."""
    out = []
    for picture in project.pictures():
        entry = project.container.find(picture["entry"])
        out.append({
            "id": picture["id"],
            "name": picture["file_name"],
            "entry": picture["entry"],
            "width": picture["width"],
            "height": picture["height"],
            "free": picture["free"],
            "hash": hashlib.sha1(entry.data).hexdigest()[:16] if entry is not None else None,
        })
    return out


def picture_label(picture):
    """How a picture is called in text: its file name, or its size."""
    if picture.get("name"):
        return picture["name"]
    if picture.get("width") and picture.get("height"):
        return "%dx%d" % (picture["width"], picture["height"])
    return "unnamed"


def diff_pictures(old, new):
    """Compare two picture maps (or two Projects). Stand-ins are nobody.

    Returns [{"picture", "from", "to"}] in the order of `old`, then what is
    new. `picture` is a label (file name or size). `from` is None for one
    added, `to` is None for one removed; both set and different is a picture
    that moved to another id; both set and equal, with "replaced": True, is an
    id whose picture has other content now (nothing moved).

    A picture is the same picture when its bytes are the same. One that is
    still at its id is matched there first, so a second copy elsewhere is
    "added", not "moved"."""
    old = old if not hasattr(old, "pictures") else picture_map(old)
    new = new if not hasattr(new, "pictures") else picture_map(new)
    was = {p["id"]: p for p in old if not p["free"]}
    now = {p["id"]: p for p in new if not p["free"]}
    same = {i for i in was if i in now and was[i]["hash"] == now[i]["hash"]}
    unmatched = {}
    for i, picture in now.items():
        if i not in same:
            unmatched.setdefault(picture["hash"], []).append(i)
    changes = []
    taken = set(same)
    for i, picture in was.items():
        if i in same:
            continue
        found = unmatched.get(picture["hash"])
        if found:
            to = found.pop(0)
            taken.add(to)
            changes.append({"picture": picture_label(picture), "from": i, "to": to})
    gone = {c["from"] for c in changes}
    for i, picture in was.items():
        if i in same or i in gone:
            continue
        if i in now and i not in taken:
            taken.add(i)
            changes.append({"picture": picture_label(now[i]), "from": i, "to": i, "replaced": True})
        else:
            changes.append({"picture": picture_label(picture), "from": i, "to": None})
    changes.sort(key=lambda change: change["from"])
    changes.extend({"picture": picture_label(picture), "from": None, "to": i}
                   for i, picture in now.items() if i not in taken)
    return changes


def picture_table(pictures):
    """A picture map as readable text."""
    free = sum(1 for p in pictures if p["free"])
    lines = ["pictures  (%d%s)" % (len(pictures) - free,
                                  ", %d free id%s" % (free, "" if free == 1 else "s") if free else "")]
    sizes = ["%sx%s" % (p["width"] or "?", p["height"] or "?") for p in pictures]
    width = max([4] + [len(size) for size in sizes])
    lines.append("  %3s  %-*s  %s" % ("id", width, "size", "file"))
    for picture, size in zip(pictures, sizes):
        lines.append(("  %3d  %-*s  %s" % (picture["id"], width, "" if picture["free"] else size,
                                         "(free id)" if picture["free"] else picture["name"] or "")
                      ).rstrip())
    return "\n".join(lines) + "\n"


def c_picture_name(picture):
    """The enumerator for a picture: PIC_ and its file name without the
    extension (and, for a generated `_gen.<what>.<hash>.png`, without the
    hash, which changes whenever the picture is drawn again), or PIC_<id>."""
    name = picture.get("name") or ""
    stem = name.rsplit(".", 1)[0] if "." in name else name
    if stem.startswith("_gen.") and "." in stem[5:]:
        stem = stem.rsplit(".", 1)[0]
    stem = c_name(stem).strip("_") if stem else ""
    return "PIC_%s" % (stem or picture["id"])


def c_picture_enum(pictures, seen=None):
    """A C enum of the picture ids; stand-ins are left out."""
    items = [(c_picture_name(p), p["id"]) for p in pictures if not p["free"]]
    if not items:
        return "// The project has no pictures.\n"
    return ("// Pictures (the numbers pic and picc attributes take)\n"
            + _enum("NEXTION_PICTURE", items, set() if seen is None else seen))


def diff_text(changes, new=None, new_pictures=None):
    """A `diff` (and `diff_pictures`) as lines of text. With the new id map, a
    removed component whose id is held by a placeholder is said to be kept
    free; with the new picture map, so is a removed picture."""
    free = {}
    for page in new or []:
        free[page["name"]] = {c["id"] for c in page["components"] if c["placeholder"]}
    free_pictures = {p["id"] for p in new_pictures or [] if p["free"]}
    lines = []
    for change in changes:
        if "picture" in change:
            what = "picture %s" % change["picture"]
            kept = change["from"] in free_pictures
        else:
            what = ("page %s" % change["page"] if change["component"] is None
                    else "%s.%s" % (change["page"], change["component"]))
            kept = change["component"] is not None and change["from"] in free.get(change["page"], ())
        if change["from"] is None:
            lines.append("added    %-30s id %d" % (what, change["to"]))
        elif change["to"] is None:
            lines.append("removed  %-30s was id %d%s" % (what, change["from"],
                                                        " (kept free)" if kept else ""))
        elif change["from"] == change["to"]:
            lines.append("replaced %-30s id %d has another picture now" % (what, change["to"]))
        else:
            lines.append("CHANGED  %-30s id %d -> %d" % (what, change["from"], change["to"]))
    return lines


def table(pages):
    """An id map as readable text."""
    lines = []
    for page in pages:
        if lines:
            lines.append("")
        free = sum(1 for c in page["components"] if c["placeholder"])
        lines.append("page %d: %s  (%s, %d components%s)"
                     % (page["id"], page["name"], page["entry"], len(page["components"]) - 1 - free,
                        ", %d free id%s" % (free, "" if free == 1 else "s") if free else ""))
        width = max([4] + [len(c["name"]) for c in page["components"]])
        lines.append("  %3s  %-*s  %s" % ("id", width, "name", "type"))
        for c in page["components"]:
            lines.append("  %3d  %-*s  %s" % (c["id"], width, c["name"],
                                            "(free id)" if c["placeholder"] else c["type_name"]))
    return "\n".join(lines) + "\n"


# ---- C ----------------------------------------------------------------------

def c_name(name):
    """A component or page name as an upper-case C identifier: bankUp ->
    BANK_UP, tap_timer -> TAP_TIMER, loop0 -> LOOP0. Anything that isn't a
    letter, digit or underscore becomes an underscore."""
    name = re.sub(r"([a-z0-9])([A-Z])", r"\1_\2", name)
    name = re.sub(r"([A-Z]+)([A-Z][a-z])", r"\1_\2", name)
    name = re.sub(r"[^A-Za-z0-9_]", "_", name).upper()
    if not name or name[0].isdigit():
        name = "_" + name
    return name


def _enum(type_name, items, seen):
    """`items`: [(identifier, value)]. One already in `seen` (enumerators of
    all enums share a namespace) is told apart by appending its value."""
    lines = []
    for identifier, value in items:
        if identifier in seen:
            identifier = "%s_%d" % (identifier, value)
        seen.add(identifier)
        lines.append("  %s = %d" % (identifier, value))
    return "enum %s {\n%s\n};\n" % (type_name, ",\n".join(lines))


def c_enums(pages, page_ids=True, include_nonvisual=False, prefix=None, source=None,
            pictures=None):
    """C enums for an id map (or the part of one to print): `NEXTION_PAGE`
    with the page ids (unless `page_ids` is False), then one enum per page
    with its component ids, then `NEXTION_PICTURE` if a picture map is given.

    Left out: placeholders, the page's own component (id 0), and, unless
    `include_nonvisual`, timers and variables, which never send touch events.

    `prefix`: True puts the page's name before each component name
    (MAIN_EDIT); False doesn't (EDIT). C enumerators share one namespace, so
    two pages with a component of the same name need the prefix; the default
    (None) uses it when more than one page is printed. `source` is named in
    the comment at the top."""
    if prefix is None:
        prefix = len(pages) > 1
    out = ["// Nextion display ids%s. Generated by `hmi ids --format c`; do not edit by hand.\n"
           "// An id is a position: of the page among the pages, of the component in its page.\n"
           % (" of %s" % source if source else "")]
    seen = set()
    if page_ids:
        out.append(_enum("NEXTION_PAGE", [
            (name if name.endswith("PAGE") else name + "_PAGE", page["id"])
            for page in pages for name in [c_name(page["name"])]], seen))
    for page in pages:
        name = c_name(page["name"])
        items = [((name + "_" if prefix else "") + c_name(c["name"]), c["id"])
                 for c in page["components"][1:]
                 if not c["placeholder"] and (include_nonvisual or c["visual"])]
        heading = "// Page %s (id %d)" % (page["name"], page["id"])
        if not items:
            out.append(heading + " has no components to list.\n")
            continue
        out.append("%s\n%s" % (heading, _enum("NEXTION_%s_IDS" % name, items, seen)))
    if pictures is not None:
        out.append(c_picture_enum(pictures, seen))
    return "\n".join(out)
