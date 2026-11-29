"""
What the controller's firmware expects of the display, read from its C/C++
sources. Read only: nothing here writes to the firmware.

The firmware knows the display by numbers and names it hard-codes: page ids
and component ids in enums (a touch arrives as page id, component id), and
component names, attributes and picture ids inside the commands it sends
(`r%d.picc=%d`). `read_firmware` collects them so that the editor can show
them and `compare` can say where project and firmware no longer agree.

  read_firmware(root=None)   -> the dict below, from a folder of sources
  parse_sources(sources)     -> the same from {file name: text}
  compare(info, pages, pictures) -> [{"at", "message"}]: what doesn't match
  text(info)                 -> a readable listing (`hmi firmware`)

  {"available": bool, "root": str,
   "pages":    [{"name", "value", "enum", "at": {"file", "line"}}],
   "touches":  [{"name", "value", "enum", "at", "handledAt": [at], "pages": [name]}],
   "commands": [{"at", "format", "kind", "target", "attribute", "args", "values"}]}

This is not a C parser. It looks for a few shapes and leaves out what it does
not recognise, so sources that look different from today's give a shorter
answer, never an error:

  * Comments are dropped; `#define NAME 123` constants are known.
  * Enums: `enum NAME { A = 3, B, C = A + 2 }`, also `enum class`, a base
    type, and `typedef enum { ... } NAME;`. An entry whose value can't be
    worked out is left out, and so are the unnumbered entries after it.
  * The page enum is the one whose name contains PAGE; the touch enums are
    those whose name contains BUTTON, COMPONENT or TOUCHES or ends in _IDS
    (what `hmi ids --format c` writes). If some of them have NEXTION, DISPLAY,
    HMI or SCREEN in the name, only those count.
  * A touch is handled where `case NAME:` stands (cases that fall through to
    the next share its body), and where `x == NAME` is tested. It is limited
    to the pages that are compared with `==` there (`pageNumber == MAIN_PAGE`)
    or whose `case` encloses it; a `!=` or an `else` beside the comparison
    makes it "any page" again. One unrestricted handler makes the touch
    unrestricted. An enum `NEXTION_<X>_IDS` beside a page entry `<X>_PAGE` is
    limited to that page.
  * A command is a call whose first argument is a string constant and whose
    callee is the display: a name with "nextion" in it (`NEXTION_PRINT`,
    `NEXTION.printf`), `nexSerial`-style names, `sendCommand`, a macro whose
    definition prints to such an object, or what such a name is `#define`d as
    (`Serial2.print` after `#define NEXTION Serial2`). Names with "debug" or
    "log" in them are skipped.
  * `kind` is "page" for `page ...`, "set" for `name.attribute=...` (with
    `target` and `attribute`; the target keeps its `%d`), else "other".
    `values` are the numbers the command can put after the `=` or after
    `page`, where they can be read off the call: a number in the format, or
    for a `%d` the matching argument when it is a number, a known constant,
    or `condition ? a : b` of those. Empty when it can't be told.
"""
import ast
import bisect
import os
import re
from pathlib import Path

SOURCE_SUFFIXES = (".h", ".hpp", ".hh", ".c", ".cc", ".cpp", ".cxx", ".ino")
MAX_FILES = 300             # more than this, or more text, is not a controller's own sources
MAX_FILE_SIZE = 400_000
MAX_TOTAL_SIZE = 4_000_000

_DISPLAY_WORDS = re.compile(r"nextion|display|hmi|screen", re.I)
_PAGE_ENUM = re.compile(r"page", re.I)
_TOUCH_ENUM = re.compile(r"button|component|touches|_ids?\Z", re.I)
_DISPLAY_NAME = re.compile(r"nextion|\Anex(?=[A-Z_])", re.I)
_SEND_FUNCTION = re.compile(r"nextion|\Anex(?=[A-Z_])|send_?(?:command|cmd)\Z", re.I)
_NOT_A_COMMAND = re.compile(r"debug|log|trace|assert", re.I)
_PRINT_METHODS = ("print", "printf", "println", "write")
_PICTURE_ATTRIBUTE = re.compile(r"[bp]?picc?\d*\Z")
_FORMAT_SPEC = re.compile(r"%(?:%|[-+ #0]*(?:\d+|\*)?(?:\.(?:\d+|\*))?(?:hh|h|ll|l|L|z|j|t)?[A-Za-z])")
_NAME_PART = r"(?:[A-Za-z0-9_]|%[-0-9.]*[a-zA-Z])+"
_SET = re.compile(r"(%s(?:\.%s)*)\.([A-Za-z_]\w*)\s*=(?!=)\s*(.*)\Z" % (_NAME_PART, _NAME_PART), re.S)
_PAGE = re.compile(r"page\s+(\S.*)\Z", re.S)


def default_root():
    """Where the firmware sources are unless told otherwise: the folder named
    by NEXTION_FIRMWARE_SRC, else `src/` of the repository this tool is in."""
    named = os.environ.get("NEXTION_FIRMWARE_SRC")
    if named:
        return Path(named).expanduser()
    return Path(__file__).resolve().parents[3] / "src"


def read_firmware(root=None):
    """The firmware's view of the display (module docstring), from the
    sources under `root` (default: `default_root()`). A folder that isn't
    there or holds no sources gives `available: False` and empty lists."""
    root = Path(root).expanduser() if root else default_root()
    found = []
    try:
        for path in sorted(p for p in root.rglob("*") if p.suffix.lower() in SOURCE_SUFFIXES):
            status = path.stat()
            if path.is_file() and status.st_size <= MAX_FILE_SIZE:
                found.append((path, status.st_mtime_ns, status.st_size))
            if len(found) >= MAX_FILES:
                break
    except OSError:
        pass
    signature = tuple((str(path), changed, size) for path, changed, size in found)
    cached = _CACHE.get(str(root))
    if cached is not None and cached[0] == signature:
        return cached[1]
    sources = {}
    total = 0
    for path, _, size in found:
        total += size
        if total > MAX_TOTAL_SIZE:
            break
        try:
            sources[path.relative_to(root).as_posix()] = path.read_text("utf-8", "replace")
        except OSError:
            pass
    info = parse_sources(sources)
    info["root"] = str(root)
    _CACHE.clear()
    _CACHE[str(root)] = (signature, info)
    return info


_CACHE = {}     # root -> (what the files looked like, the answer): reading again is cheap


# ---- text preparation ---------------------------------------------------------

def _strip(text):
    """(code, bare): `text` with comments blanked, and the same with the
    insides of string and character constants blanked too. Both keep every
    character's position and every line break."""
    code = list(text)
    bare = list(text)
    i, size = 0, len(text)
    while i < size:
        char = text[i]
        if text.startswith("//", i):
            end = i
            while end < size and text[end] != "\n":
                # A backslash at the end of the line continues the comment.
                end += 2 if text[end] == "\\" and end + 1 < size else 1
            end = min(end, size)
            for k in range(i, end):
                if text[k] != "\n":
                    code[k] = bare[k] = " "
            i = end
        elif text.startswith("/*", i):
            end = text.find("*/", i + 2)
            end = size if end < 0 else end + 2
            for k in range(i, end):
                if text[k] != "\n":
                    code[k] = bare[k] = " "
            i = end
        elif char in "\"'":
            end = i + 1
            while end < size and text[end] != char and text[end] != "\n":
                end += 2 if text[end] == "\\" else 1
            end = min(end, size)
            for k in range(i + 1, end):
                bare[k] = " "
            i = end + 1
        else:
            i += 1
    return "".join(code), "".join(bare)


_DIRECTIVE = re.compile(r"^[ \t]*#(?:[^\n\\]|\\[^\n]|\\\n)*", re.M)
_DEFINE = re.compile(r"[ \t]*#[ \t]*define[ \t]+([A-Za-z_]\w*)(\([^)\n]*\))?((?:.|\n)*)\Z")


class _Source:
    def __init__(self, name, text):
        self.name = name
        text = text.replace("\r\n", "\n").replace("\r", "\n")
        self.code, bare = _strip(text)
        self.defines = []           # (name, parameters or None, body)
        pieces = []
        position = 0
        for match in _DIRECTIVE.finditer(bare):
            define = _DEFINE.match(self.code[match.start():match.end()])
            if define:
                self.defines.append((define.group(1), define.group(2),
                                     define.group(3).replace("\\\n", " ").strip()))
            pieces.append(bare[position:match.start()])
            pieces.append(re.sub(r"[^\n]", " ", match.group(0)))
            position = match.end()
        pieces.append(bare[position:])
        self.bare = "".join(pieces)  # no comments, no text constants, no directives
        self._lines = [0] + [m.end() for m in re.finditer("\n", text)]

    def at(self, offset):
        return {"file": self.name, "line": bisect.bisect_right(self._lines, offset)}


# ---- numbers ----------------------------------------------------------------

_NUMBER = re.compile(r"\b(0[xX][0-9a-fA-F]+|0[bB][01]+|\d+)[uUlL]*\b")
_CHAR = re.compile(r"'(\\.|[^\\'])'")
_ESCAPES = {"n": "\n", "r": "\r", "t": "\t", "0": "\0", "a": "\a", "b": "\b", "f": "\f", "v": "\v"}


def _evaluate(expression, known):
    """The integer a constant C expression stands for, or None. `known` maps
    names (earlier enum entries, #define constants) to numbers."""
    def character(match):
        text = match.group(1)
        return str(ord(_ESCAPES.get(text[1], text[1]) if text[0] == "\\" else text))

    def number(match):
        digits = match.group(1)
        if len(digits) > 1 and digits[0] == "0" and digits[1] in "01234567":
            return "0o" + digits[1:]
        return digits

    expression = re.sub(r"\(\s*(?:unsigned\s+|signed\s+)?(?:u?int\d*_t|int|long|short|char|byte)\s*\)",
                        "", expression)
    expression = _NUMBER.sub(number, _CHAR.sub(character, expression))

    def name(match):
        word = match.group(0)
        if word.startswith(("0x", "0X", "0b", "0B", "0o")) or word.isdigit():
            return word
        value = known.get(word.rsplit("::", 1)[-1])
        return str(value) if value is not None else "?"

    expression = re.sub(r"[A-Za-z_][\w:]*|0[xXbBo][0-9a-fA-F]+|\d+", name, expression).strip()
    if not expression or len(expression) > 200 or re.search(r"[^0-9a-fA-FxXoObB+\-*/%<>|&^~() \t\n]", expression):
        return None
    try:
        tree = ast.parse(expression.replace("/", "//"), mode="eval")
    except (SyntaxError, ValueError, MemoryError, RecursionError):
        return None

    def walk(node):
        if isinstance(node, ast.Expression):
            return walk(node.body)
        if isinstance(node, ast.Constant) and isinstance(node.value, int):
            return node.value
        if isinstance(node, ast.UnaryOp) and isinstance(node.op, (ast.USub, ast.UAdd, ast.Invert)):
            value = walk(node.operand)
            return {ast.USub: -value, ast.UAdd: value, ast.Invert: ~value}[type(node.op)]
        if isinstance(node, ast.BinOp):
            left, right = walk(node.left), walk(node.right)
            kind = type(node.op)
            if kind in (ast.FloorDiv, ast.Mod) and right == 0:
                raise ValueError
            if kind in (ast.LShift, ast.RShift) and not 0 <= right <= 64:
                raise ValueError
            return {ast.Add: lambda: left + right, ast.Sub: lambda: left - right,
                    ast.Mult: lambda: left * right, ast.FloorDiv: lambda: left // right,
                    ast.Mod: lambda: left % right, ast.LShift: lambda: left << right,
                    ast.RShift: lambda: left >> right, ast.BitOr: lambda: left | right,
                    ast.BitAnd: lambda: left & right, ast.BitXor: lambda: left ^ right}[kind]()
        raise ValueError

    try:
        value = walk(tree)
    except (ValueError, KeyError, RecursionError):
        return None
    return value if abs(value) < 1 << 64 else None


# ---- enums --------------------------------------------------------------------

_ENUM = re.compile(r"\benum\b\s*(?:class\b|struct\b)?\s*([A-Za-z_]\w*)?\s*(?::[\w\s:]+?)?\s*"
                   r"\{([^{}]*)\}\s*([A-Za-z_]\w*)?")


def _enums(source, known):
    """[(enum name, [(entry name, value, offset)])]; `known` gains the entries."""
    out = []
    for match in _ENUM.finditer(source.bare):
        name = match.group(1) or match.group(3) or ""
        entries = []
        following = 0
        position = match.start(2)
        for part in match.group(2).split(","):
            start = position + len(part) - len(part.lstrip())
            position += len(part) + 1
            entry, equals, expression = part.strip().partition("=")
            entry = entry.strip()
            if not re.fullmatch(r"[A-Za-z_]\w*", entry):
                continue
            # Text constants are blanked in `bare`; character constants matter here.
            value = (_evaluate(source.code[start:start + len(part.lstrip())].partition("=")[2], known)
                     if equals else following)
            if value is None:
                following = None
                continue
            following = value + 1
            known[entry] = value
            entries.append((entry, value, start))
        if entries:
            out.append((name, entries))
    return out


def _pick(enums, pattern, exclude=()):
    found = [e for e in enums if pattern.search(e[1]) and e not in exclude]
    display = [e for e in found if _DISPLAY_WORDS.search(e[1])]
    return display or found


# ---- who handles which touch -----------------------------------------------

_STRUCTURE = re.compile(r"[{}]|\bcase\b\s*([A-Za-z_][\w:]*)\s*:(?!:)|\bdefault\b\s*:")


_AFTER = {op: re.compile(r"%s\s*(?:\w+::)*([A-Za-z_]\w*)\b" % op) for op in ("==", "!=")}
_BEFORE = {op: re.compile(r"\b([A-Za-z_]\w*)\s*%s" % op) for op in ("==", "!=")}


def _compared(text, names, operator="=="):
    """[(name, offset)] for the names of `names` that `text` compares with
    `operator`, on either side of it."""
    found = [(match.group(1), match.start()) for pattern in (_AFTER[operator], _BEFORE[operator])
             for match in pattern.finditer(text) if match.group(1) in names]
    return sorted(found, key=lambda item: item[1])


def _unique(names):
    return list(dict.fromkeys(names))


def _limits(text, enclosing, page_names):
    """The page names a handler with this text is limited to."""
    if enclosing:
        return list(enclosing)
    if _compared(text, page_names, "!=") or re.search(r"\belse\b", text):
        return []
    return _unique(name for name, _ in _compared(text, page_names))


def _handlers(source, touch_names, page_names):
    """[(touch name, offset, [page names])] for one file."""
    bare = source.bare
    found = []
    depth = 0
    groups = {}     # depth -> {"labels": [(name, offset)], "start": offset of the body}
    cases = {}      # depth -> the labels of the case being scanned at that depth
    regions = []    # (start, end, page names): the bodies of `case SOME_PAGE:`

    def close(level, end):
        group = groups.pop(level, None)
        if group is None:
            return
        enclosing = [name for d in sorted(cases) if d < level
                     for name, _ in cases[d] if name in page_names]
        pages = _limits(bare[group["start"]:end], enclosing, page_names)
        found.extend((name, offset, pages) for name, offset in group["labels"]
                     if name in touch_names)
        own = [name for name, _ in group["labels"] if name in page_names]
        if own:
            regions.append((group["start"], end, own))

    for match in _STRUCTURE.finditer(bare):
        token = match.group(0)
        if token == "{":
            depth += 1
        elif token == "}":
            close(depth, match.start())
            cases.pop(depth, None)
            depth = max(0, depth - 1)
        else:
            name = (match.group(1) or "default").rsplit("::", 1)[-1]
            group = groups.get(depth)
            if group is not None and not bare[group["start"]:match.start()].strip():
                group["labels"].append((name, match.start()))     # falls through
                group["start"] = match.end()
            else:
                close(depth, match.start())
                groups[depth] = {"labels": [(name, match.start())], "start": match.end()}
            cases[depth] = groups[depth]["labels"]
    for level in sorted(groups, reverse=True):
        close(level, len(bare))

    # Tests outside a switch: if (button == EDIT && pageNumber == MAIN_PAGE)
    for name, offset in _compared(bare, touch_names):
        head_start = max(bare.rfind(c, 0, offset) for c in ";{}") + 1
        ends = [e for e in (bare.find(c, offset) for c in ";{}") if e >= 0]
        head = bare[head_start:min(ends) if ends else len(bare)]
        enclosing = _unique(page for start, end, pages in regions if start <= offset < end
                            for page in pages)
        found.append((name, offset, [] if "||" in head else _limits(head, enclosing, page_names)))
    return found


# ---- commands ---------------------------------------------------------------

_CALL = re.compile(r"((?:[A-Za-z_]\w*\s*(?:\.|->|::)\s*)*[A-Za-z_]\w*)\s*\(\s*(?:F\s*\(\s*)?(?=\")")


def _matching(text, start):
    """The offset of the bracket that closes the one at `start` in text
    without constants (`bare`), or -1."""
    depth = 0
    for index in range(start, len(text)):
        if text[index] in "([{":
            depth += 1
        elif text[index] in ")]}":
            depth -= 1
            if depth == 0:
                return index
    return -1


def _split_arguments(code, bare):
    """The top-level comma-separated parts of an argument list."""
    parts = []
    depth = 0
    start = 0
    for index, char in enumerate(bare):
        if char in "([{":
            depth += 1
        elif char in ")]}":
            depth -= 1
        elif char == "," and depth == 0:
            parts.append(code[start:index])
            start = index + 1
    parts.append(code[start:])
    return parts


def _string_constant(text):
    """The text of one or more adjacent C string constants (`"a" "b"`,
    possibly inside F(...)), with its escapes resolved; None if `text` is
    anything else."""
    text = text.strip()
    wrapped = re.fullmatch(r"F\s*\((.*)\)", text, re.S)
    if wrapped:
        text = wrapped.group(1).strip()
    out = []
    position = 0
    while position < len(text):
        if text[position].isspace():
            position += 1
            continue
        if text[position] != '"':
            return None
        position += 1
        while position < len(text) and text[position] != '"':
            char = text[position]
            if char == "\\" and position + 1 < len(text):
                position += 1
                char = text[position]
                if char == "x":
                    digits = re.match(r"[0-9a-fA-F]{1,2}", text[position + 1:])
                    if digits:
                        out.append(chr(int(digits.group(0), 16)))
                        position += len(digits.group(0))
                elif char in "01234567":
                    digits = re.match(r"[0-7]{1,3}", text[position:]).group(0)
                    out.append(chr(int(digits, 8) & 0xFF))
                    position += len(digits) - 1
                else:
                    out.append(_ESCAPES.get(char, char))
            else:
                out.append(char)
            position += 1
        if position >= len(text):
            return None
        position += 1
    return "".join(out) if out or text else None


def _values(expression, known, depth=0):
    """The numbers a C expression can be, where that is plain to see: a
    number, a known constant, or `condition ? a : b` of those."""
    expression = expression.strip()
    while expression.startswith("(") and _matching(expression, 0) == len(expression) - 1:
        expression = expression[1:-1].strip()
    level = 0
    question = None     # the first ? outside brackets
    pending = 0         # ?s after it that still wait for their :
    for index, char in enumerate(expression):
        if char in "([{":
            level += 1
        elif char in ")]}":
            level -= 1
        elif level or expression[max(0, index - 1):index + 2].count(":") > 1:
            continue    # inside brackets, or part of ::
        elif char == "?":
            if question is None:
                question = index
            else:
                pending += 1
        elif char == ":" and question is not None:
            if pending:
                pending -= 1
            elif depth < 8:
                return (_values(expression[question + 1:index], known, depth + 1)
                        + _values(expression[index + 1:], known, depth + 1))
    if question is not None:
        return []
    value = _evaluate(expression, known)
    return [] if value is None else [value]


def _command(format, arguments, known):
    command = {"format": format, "kind": "other",
               "args": ", ".join(" ".join(a.split()) for a in arguments), "values": []}
    text = format.strip().rstrip("\xff")
    value = None
    page = _PAGE.match(text)
    match = _SET.match(text)
    if page:
        command["kind"] = "page"
        value = page.group(1).strip()
    elif match:
        command.update(kind="set", target=match.group(1), attribute=match.group(2))
        value = match.group(3).strip()
    if value is None:
        return command
    if re.fullmatch(r"\d+", value):
        command["values"] = [int(value)]
    elif _FORMAT_SPEC.fullmatch(value) and value[-1] in "diu" and "*" not in text:
        # The argument that fills this %d: one per specification before it.
        index = sum(1 for spec in _FORMAT_SPEC.findall(text[:len(text) - len(value)]) if spec != "%%")
        if index < len(arguments):
            command["values"] = _unique(_values(arguments[index], known))
    return command


def _commands(source, senders, objects, known):
    out = []
    for match in _CALL.finditer(source.code):
        if source.bare[match.start()] != source.code[match.start()]:
            continue                                    # inside a text constant or a directive
        callee = re.sub(r"\s+", "", match.group(1)).replace("->", ".").replace("::", ".")
        parts = callee.split(".")
        if _NOT_A_COMMAND.search(callee):
            continue
        if len(parts) == 1:
            if not (parts[0] in senders or _SEND_FUNCTION.search(parts[0])):
                continue
        elif not (parts[-1] in _PRINT_METHODS
                  and (parts[-2] in objects or _DISPLAY_NAME.search(parts[-2]))):
            continue
        open_at = source.code.index("(", match.start(1) + len(match.group(1)))
        close_at = _matching(source.bare, open_at)
        if close_at < 0:
            continue
        arguments = _split_arguments(source.code[open_at + 1:close_at],
                                     source.bare[open_at + 1:close_at])
        format = _string_constant(arguments[0])
        if format is None or not format.strip("\xff \t\r\n"):
            continue
        command = _command(format, arguments[1:], known)
        out.append({"at": source.at(match.start()), **command})
    return out


# ---- putting it together ----------------------------------------------------

def parse_sources(sources):
    """The firmware's view of the display from {file name: text} (or a list
    of such pairs). See the module docstring."""
    files = []
    for name, text in (sources.items() if isinstance(sources, dict) else sources):
        try:
            files.append(_Source(name, text))
        except (ValueError, RecursionError, MemoryError):
            pass
    info = {"available": bool(files), "pages": [], "touches": [], "commands": []}
    if not files:
        return info

    # Constants, and what the display goes by in the sources.
    known = {}
    objects = set()         # names that are the display's serial port
    senders = set()         # macros that send to it
    for _ in range(2):      # a second round resolves constants defined out of order
        for source in files:
            for name, parameters, body in source.defines:
                if parameters is None:
                    value = _evaluate(body, known) if body else None
                    if value is not None:
                        known.setdefault(name, value)
                    elif _DISPLAY_NAME.search(name) and re.fullmatch(r"[A-Za-z_]\w*", body):
                        objects.add(body)
    display_call = re.compile(r"\b([A-Za-z_]\w*)\s*(?:\.|->)\s*(?:%s)\s*\(" % "|".join(_PRINT_METHODS))
    for source in files:
        for name, parameters, body in source.defines:
            if parameters is not None and any(
                    target in objects or _DISPLAY_NAME.search(target)
                    for target in display_call.findall(body)):
                senders.add(name)

    enums = []              # (source, enum name, entries)
    for source in files:
        try:
            enums.extend((source, name, entries) for name, entries in _enums(source, known))
        except (ValueError, RecursionError):
            pass
    page_enums = _pick(enums, _PAGE_ENUM)
    touch_enums = _pick(enums, _TOUCH_ENUM, exclude=page_enums)

    for source, enum, entries in page_enums:
        info["pages"].extend({"name": name, "value": value, "enum": enum, "at": source.at(offset)}
                             for name, value, offset in entries)
    page_names = {page["name"] for page in info["pages"]}

    touches = {}
    for source, enum, entries in touch_enums:
        # NEXTION_MAIN_IDS beside MAIN_PAGE (or MAIN): the ids of that page only.
        own = []
        per_page = re.fullmatch(r"(?:NEXTION_)?(\w+?)_IDS?", enum)
        if per_page:
            own = [name for name in (per_page.group(1) + "_PAGE", per_page.group(1))
                   if name in page_names][:1]
        for name, value, offset in entries:
            touches.setdefault(name, {"name": name, "value": value, "enum": enum,
                                      "at": source.at(offset), "handledAt": [],
                                      "pages": [], "_any": False, "_own": own})
    for source in files:
        try:
            handlers = _handlers(source, set(touches), page_names)
        except (ValueError, RecursionError):
            continue
        for name, offset, pages in sorted(handlers, key=lambda handler: handler[1]):
            touch = touches[name]
            at = source.at(offset)
            if at in touch["handledAt"]:
                continue
            touch["handledAt"].append(at)
            if pages:
                touch["pages"].extend(p for p in pages if p not in touch["pages"])
            else:
                touch["_any"] = True
    for touch in touches.values():
        own = touch.pop("_own")
        if touch.pop("_any"):
            touch["pages"] = []
        if own:
            touch["pages"] = own
        info["touches"].append(touch)

    for source in files:
        try:
            info["commands"].extend(_commands(source, senders, objects, known))
        except (ValueError, RecursionError):
            pass
    return info


# ---- comparing with a project ------------------------------------------------

def _where(at):
    return "%s:%d" % (at["file"], at["line"])


def _name_pattern(target):
    """A regular expression for the component names a target such as
    `loop%d` stands for, or None if it isn't a plain component name."""
    if "." in target or not re.fullmatch(_NAME_PART, target):
        return None
    out = []
    position = 0
    for spec in _FORMAT_SPEC.finditer(target):
        out.append(re.escape(target[position:spec.start()]))
        kind = spec.group(0)[-1]
        out.append(r"\d+" if kind in "diu" else "." if kind == "c" else ".+")
        position = spec.end()
    out.append(re.escape(target[position:]))
    return re.compile("".join(out) + r"\Z")


def compare(info, pages, pictures=None):
    """Where the firmware (`read_firmware`) and a project no longer agree.
    `pages` is the project's id map (`ids.id_map`), `pictures` its picture
    map (`ids.picture_map`) or None to leave pictures out. Returns
    [{"at": {"file", "line"}, "message"}]:

      * a page enum entry whose number is no page;
      * a touch enum entry whose number is no component, a free id, or a
        component that never reports a touch (timer, variable), on a page the
        entry is used for: the pages its handlers are limited to, else every
        page the page enum names (every page, if there is no page enum);
      * a command that sets a picture attribute (`picc=3`) to a number that
        is no picture or a free picture id;
      * a command that sets `name.attribute` where no page has a component of
        that name (for names with `%d`: none that fits).
    """
    problems = []
    by_id = {page["id"]: page for page in pages}
    enum_pages = {entry["name"]: entry["value"] for entry in info.get("pages", [])}
    for entry in info.get("pages", []):
        if entry["value"] not in by_id:
            problems.append({"at": entry["at"], "message": "%s = %d: the project has no page %d (it has %s)" % (
                entry["name"], entry["value"], entry["value"],
                "0 to %d" % (len(pages) - 1) if len(pages) > 1 else "one page")})
    everywhere = sorted({v for v in enum_pages.values() if v in by_id}) or sorted(by_id)
    for touch in info.get("touches", []):
        limited = [enum_pages[name] for name in touch["pages"] if name in enum_pages]
        for page_id in (limited or everywhere):
            page = by_id.get(page_id)
            if page is None:
                continue        # reported above
            head = "%s = %d" % (touch["name"], touch["value"])
            components = page["components"]
            if not 0 < touch["value"] < len(components):
                what = "page %s has no component with id %d" % (page["name"], touch["value"])
            elif components[touch["value"]]["placeholder"]:
                what = "id %d is free on page %s (its component was deleted)" % (touch["value"], page["name"])
            elif not components[touch["value"]]["visual"]:
                what = "on page %s id %d is %s, a %s, which never reports a touch" % (
                    page["name"], touch["value"], components[touch["value"]]["name"],
                    components[touch["value"]]["type_name"])
            else:
                continue
            problems.append({"at": touch["at"], "message": "%s: %s" % (head, what)})
    names = {component["name"] for page in pages for component in page["components"][1:]
             if not component["placeholder"]}
    names.update(page["name"] for page in pages)
    for command in info.get("commands", []):
        if command["kind"] != "set":
            continue
        pattern = _name_pattern(command["target"])
        if pattern is not None and not any(pattern.match(name) for name in names):
            problems.append({"at": command["at"], "message": "%s: no page has a component called %s" % (
                command["format"], command["target"])})
        if pictures is None or not _PICTURE_ATTRIBUTE.match(command["attribute"]):
            continue
        for value in command["values"]:
            if not 0 <= value < len(pictures):
                problems.append({"at": command["at"], "message": "%s: there is no picture %d (the project has %s)" % (
                    command["format"], value,
                    "0 to %d" % (len(pictures) - 1) if pictures else "none")})
            elif pictures[value]["free"]:
                problems.append({"at": command["at"], "message": "%s: picture %d is a free id (the picture was deleted)" % (
                    command["format"], value)})
    return problems


def text(info):
    """A readable listing of `read_firmware`'s answer."""
    if not info.get("available"):
        return "no firmware sources in %s\n" % info.get("root", "the folder given")
    lines = ["firmware sources: %s" % info.get("root", "")]
    lines.append("")
    lines.append("pages (%d)" % len(info["pages"]))
    for page in info["pages"]:
        lines.append("  %3d  %-16s %s" % (page["value"], page["name"], _where(page["at"])))
    lines.append("")
    lines.append("touches (%d)" % len(info["touches"]))
    for touch in info["touches"]:
        handled = ", ".join(_where(at) for at in touch["handledAt"]) or "not handled"
        limit = "  only on %s" % ", ".join(touch["pages"]) if touch["pages"] else ""
        lines.append("  %3d  %-16s %s%s" % (touch["value"], touch["name"], handled, limit))
    lines.append("")
    lines.append("commands (%d)" % len(info["commands"]))
    for command in info["commands"]:
        detail = {"page": "page", "set": "set %s . %s" % (command.get("target"), command.get("attribute")),
                  "other": "other"}[command["kind"]]
        if command["values"]:
            detail += " = %s" % " or ".join(str(v) for v in command["values"])
        lines.append("  %-18s %-32s %s" % (_where(command["at"]), command["format"], detail))
    return "\n".join(lines) + "\n"
