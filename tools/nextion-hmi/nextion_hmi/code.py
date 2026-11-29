"""
Event code as text: macros, and the mistakes that can be found without the
compiler.

Editor 1.68.2 added three things to the Nextion language:

  goto NAME     jump to the line "NAME:" in the same event
  return        end the event early
  call NAME     run the macro NAME (a global event, defined in the macro tab)

Macros are stored in the `comcode.sn` entry as plain text, one block per macro:

  name CRLF  number-of-lines CRLF  that many code lines, each ending in CRLF

A new project holds one empty macro called "newcall". The editor never stores
blank lines of code, in macros or in component events, so they are dropped
here too.

The checks are the twin of the web pane's (`src/editor/displayEditor/
codeCheck.ts` and `code/language.ts` in the totalcontrol repository): the same
tokeniser, the same rules, the same messages. Keep them alike. Every rule is
one that the compiler of Nextion Editor 1.68.2 rejects too; each was tried
there, with the nearest valid form beside it:

  `check_code`, from the code of one event alone
   1 goto NAME      needs a line "NAME:" in the same event
   2 NAME:          must not appear twice in an event
   3 call NAME      needs a macro called NAME
   4 { }            must balance
   5 } else         is written }else, with no space
   6 if(..){        the { goes on its own line (also while and for)
   7 0x123          hex numbers need an even number of digits
   8 "abc           a text constant needs its closing quote

  `check_names`, which needs to know the project's names
   9 name.attr      name must be a component of this page, or a page; then
                    page.component needs a component that exists there and,
                    from another page, is global (vscope 1)
  10 vis name,0     (also click, ref, tsw) name must be a component of this
                    page; never possible in a macro or Program.s

Rules 9 and 10 only speak when they are certain. Never flagged: a system
variable or a global declared with `int` in Program.s before a dot or as the
parameter; anything reached through p[..] or b[..]; ids given as numbers;
what follows the first parameter; names inside "text" or comments.

The pane's rule about its own //@shared and //@end comments is not here: the
compiler ignores them, so it is not a mistake in the file. The same goes for
the pane's block markers (//@block, //@theme, //@+ continuation lines, //@gen
and //@/gen; see blocks.py): to these checks they are comments like any other,
whatever their JSON holds, and tests/test_blocks.py keeps it so.
"""
import re

from .container import HMIFormatError

ENCODING = "latin-1"
NAME_LIMIT = 14  # bytes, as for page and component names


def split_code(code):
    """Code text -> the lines the editor would store."""
    return [line for line in code.replace("\r\n", "\n").split("\n") if line.strip()]


def parse_macros(data):
    """`comcode.sn` bytes -> [(name, [code lines])]."""
    text = data.decode(ENCODING)
    if text and not text.endswith("\r\n"):
        raise HMIFormatError("macro entry doesn't end with a line break")
    lines = text.split("\r\n")[:-1] if text else []
    macros = []
    i = 0
    while i < len(lines):
        if i + 1 >= len(lines) or not lines[i + 1].isdigit():
            raise HMIFormatError("macro %r has no line count" % lines[i])
        count = int(lines[i + 1])
        body = lines[i + 2:i + 2 + count]
        if len(body) != count:
            raise HMIFormatError("macro %r is cut short" % lines[i])
        macros.append((lines[i], body))
        i += 2 + count
    if build_macros(macros, validate=False) != data:
        raise HMIFormatError("macro entry doesn't survive a read/write round trip")
    return macros


def build_macros(macros, validate=True):
    """[(name, [code lines])] -> `comcode.sn` bytes."""
    if validate:
        seen = set()
        for name, _ in macros:
            if name in seen:
                raise ValueError("two macros are called %r" % name)
            seen.add(name)
            try:
                size = len(name.encode(ENCODING))
            except UnicodeEncodeError:
                raise ValueError("macro name %r has unsupported characters" % name) from None
            if not 0 < size <= NAME_LIMIT or re.search(r"[\s:\"=]", name) or name.isdigit():
                raise ValueError("%r is not a usable macro name (1 to %d characters, no spaces)"
                                 % (name, NAME_LIMIT))
    out = []
    for name, lines in macros:
        out.append(name)
        out.append(str(len(lines)))
        out.extend(lines)
    return "".join(line + "\r\n" for line in out).encode(ENCODING)


# ---- the language -------------------------------------------------------------
#
# Names as in code/reference.ts of the web pane (from the Nextion Instruction
# Set, editor 1.68.2). tests/test_code.py compares the two when that file is
# there.

INSTRUCTION_NAMES = frozenset("""
    page ref click ref_stop ref_star get sendme covx cov touch_j substr vis tsw
    com_stop com_star randset code_c prints print printh add addt cle rest
    doevents strlen btlen wepo repo wept rept cfgpio ucopy move play twfile
    delfile refile findfile rdfile setlayer newdir deldir redir finddir udelete
    crcrest crcputs crcputh crcputu spstr newfile
    cls pic picq xpic xstr fill line draw cir cirs
    """.split())


def _numbered(prefix, first, last):
    return ["%s%d" % (prefix, n) for n in range(first, last + 1)]


SYSTEM_VARIABLE_NAMES = frozenset("""
    dp dim dims baud bauds spax spay thc thdra ussp thsp thup sendxy delay
    sleep bkcmd rand wup usup pwmf addr recmod usize u p b eql eqm eqh volume
    crcval lowpower appid
    """.split() + _numbered("sys", 0, 2) + _numbered("rtc", 0, 6) + _numbered("pio", 0, 7)
    + _numbered("pwm", 4, 7) + _numbered("tch", 0, 3) + _numbered("eq", 0, 9)
    + _numbered("audio", 0, 1))

CONSTANT_NAMES = frozenset("BLACK BLUE BROWN GREEN YELLOW RED GRAY WHITE".split())

# Instructions whose parameters are hex pairs separated by spaces.
HEX_INSTRUCTIONS = frozenset(("printh", "crcputh"))

_OPERATOR_CHARS = "=+-*/%<>&|^!~"
_PUNCT_CHARS = ",;:(){}[].'\"\\"
_SPACE_CHARS = " \t\r"
# What JavaScript's \s and trim() take for white space, as far as Latin-1 goes
# (Python's own idea differs on a few control characters).
_WS = " \t\n\x0b\x0c\r\xa0"
_S = "[%s]" % _WS.replace("\n", r"\n").replace("\t", r"\t").replace("\r", r"\r")

_DECIMAL = re.compile(r"[0-9]+\Z")
_HEX_NUMBER = re.compile(r"0x[0-9a-fA-F]+\Z")
_HEX_DIGITS = re.compile(r"[0-9a-fA-F]+\Z")
_SELF = re.compile(r"'&[A-Za-z_][A-Za-z0-9_]*&'")


class Token:
    """One token of a code line. `type` is one of: space, comment, text,
    number, keyword, instruction, sysvar, constant, label, macro, name,
    attribute, operator, punct, self. `start`/`end` are columns (end
    exclusive); `open` marks a text constant without its closing quote."""
    __slots__ = ("type", "text", "start", "end", "open")

    def __init__(self, type, text, start, end, open=False):
        self.type, self.text, self.start, self.end, self.open = type, text, start, end, open

    def __repr__(self):
        return "%s:%s" % (self.type, self.text)


def _is_name_char(char):
    return (char not in _SPACE_CHARS and char not in _OPERATOR_CHARS
            and char not in _PUNCT_CHARS)


def _next_significant(line, index):
    while index < len(line) and line[index] in _SPACE_CHARS:
        index += 1
    return index


def _ends_statement(line, index):
    """True if only spaces or a comment follow."""
    following = _next_significant(line, index)
    return following >= len(line) or line.startswith("//", following)


def tokenize_line(line):
    """The tokens of one line of code (no token spans two lines). A port of
    `tokenizeLine` in the web pane's code/language.ts, except that the pane's
    //@shared and //@end markers are plain comments here."""
    tokens = []
    size = len(line)
    i = 0
    first = True          # no word of this statement seen yet: the next may be an instruction
    previous = None       # last token that is not a space
    hex_parameters = False

    def classify(word, after, end):
        if hex_parameters:
            return "number" if _HEX_DIGITS.match(word) else "name"
        if _DECIMAL.match(word) or _HEX_NUMBER.match(word):
            return "number"
        if previous is not None and previous.type == "punct" and previous.text == ".":
            return "name" if after == "." else "attribute"
        if previous is not None and previous.type == "keyword" and previous.end < i:
            if previous.text == "goto":
                return "label"
            if previous.text == "call":
                return "macro"
        if first:
            space_after = after == "" or after in _SPACE_CHARS
            following = line[_next_significant(line, end):][:1]
            if word in ("if", "while", "for") and following == "(":
                return "keyword"
            if word == "else" and (_ends_statement(line, end) or following == "{" or space_after):
                return "keyword"
            if word == "return" and _ends_statement(line, end):
                return "keyword"
            if word in ("goto", "call", "int") and after != "" and after in _SPACE_CHARS:
                return "keyword"
            if after == ":" and _ends_statement(line, end + 1):
                return "label"
            if word in INSTRUCTION_NAMES and (space_after or line.startswith("//", end)):
                return "instruction"
        if after == ".":
            return "name"
        if after == "[" and word in ("p", "b", "u"):
            return "sysvar"
        if word in SYSTEM_VARIABLE_NAMES and len(word) > 1:
            return "sysvar"
        if word in CONSTANT_NAMES:
            return "constant"
        return "name"

    while i < size:
        char = line[i]
        open_text = False
        if char in _SPACE_CHARS:
            j = i + 1
            while j < size and line[j] in _SPACE_CHARS:
                j += 1
            kind = "space"
        elif line.startswith("//", i):
            j = size
            kind = "comment"
        elif char == '"':
            j = i + 1
            open_text = True
            while j < size:
                if line[j] == "\\" and j + 1 < size:
                    j += 2
                elif line[j] == '"':
                    open_text = False
                    j += 1
                    break
                else:
                    j += 1
            kind = "text"
        elif char == "'" and _SELF.match(line, i):
            j = _SELF.match(line, i).end()
            kind = "self"
        elif _is_name_char(char):
            j = i + 1
            while j < size and _is_name_char(line[j]):
                j += 1
            kind = classify(line[i:j], line[j:j + 1], j)
        elif char in _OPERATOR_CHARS:
            j = i + 1
            while j < size and line[j] in _OPERATOR_CHARS and not line.startswith("//", j):
                j += 1
            kind = "operator"
        else:
            j = i + 1
            kind = "punct"
        token = Token(kind, line[i:j], i, j, open_text)
        tokens.append(token)
        if kind in ("text", "self", "operator"):
            first = False
        elif kind == "punct":
            # A closing brace may be followed by else; anything else ends the start.
            if char not in "{}":
                first = False
        elif kind not in ("space", "comment"):
            if kind == "instruction" and token.text in HEX_INSTRUCTIONS:
                hex_parameters = True
            # "else" starts a new statement: }else if(...)
            first = kind == "keyword" and token.text == "else"
        if kind != "space":
            previous = token
        i = j
    return tokens


def significant(tokens):
    """The tokens that matter: no spaces, no comments."""
    return [t for t in tokens if t.type not in ("space", "comment")]


def statement_of(line):
    """A code line without its // comment and surrounding spaces. A // inside
    a "text constant" is not a comment, and \\" does not end the text."""
    tokens = tokenize_line(line)
    end = tokens[-1].start if tokens and tokens[-1].type == "comment" else len(line)
    return line[:end].strip(_WS)



_NAME_TYPES = ("name", "attribute", "sysvar", "constant")


class Segment:
    """One name of a chain. `indexed`: followed by [..], as in p[1]."""
    __slots__ = ("name", "start", "end", "indexed", "index")

    def __init__(self, name, start, end):
        self.name, self.start, self.end = name, start, end
        self.indexed = False
        self.index = None   # for an index that is a plain number: that number


class Reference:
    """A dotted chain as written: t0.txt, main.t0.txt, p[dp].b[3].val. A single
    name (sys0, or the t0 in "vis t0,0") is a chain of one segment."""
    __slots__ = ("segments", "start", "end", "instruction")

    def __init__(self, segments, start, end, instruction):
        self.segments, self.start, self.end, self.instruction = segments, start, end, instruction

    def __repr__(self):
        return ".".join(s.name + ("[]" if s.indexed else "") for s in self.segments)


def references_in(line):
    """Every name chain in a line, including those inside [..] of another
    chain. Keywords, instructions, labels and macro names are not references."""
    tokens = significant(tokenize_line(line))
    instruction = tokens[0].text if tokens and tokens[0].type == "instruction" else None
    found = []

    def is_punct(k, text):
        return k < len(tokens) and tokens[k].type == "punct" and tokens[k].text == text

    def scan(start, end):
        k = start
        while k < end:
            if tokens[k].type not in _NAME_TYPES:
                k += 1
                continue
            segments = []
            begin = tokens[k].start
            while True:
                token = tokens[k]
                segment = Segment(token.text, token.start, token.end)
                segments.append(segment)
                to = token.end
                k += 1
                if is_punct(k, "[") and tokens[k].start == to:
                    depth = 1
                    close = k + 1
                    while close < end and depth > 0:
                        if is_punct(close, "["):
                            depth += 1
                        elif is_punct(close, "]"):
                            depth -= 1
                        if depth > 0:
                            close += 1
                    segment.indexed = True
                    if (close == k + 2 and tokens[k + 1].type == "number"
                            and _DECIMAL.match(tokens[k + 1].text)):
                        segment.index = int(tokens[k + 1].text)
                    scan(k + 1, min(close, end))
                    if close < end:
                        to = tokens[close].end
                        k = close + 1
                    else:
                        k = end
                if (k + 1 < end and is_punct(k, ".") and tokens[k].start == to
                        and tokens[k + 1].type in _NAME_TYPES
                        and tokens[k + 1].start == tokens[k].end):
                    k += 1
                else:
                    break
            found.append(Reference(segments, begin, to, instruction))

    scan(0, len(tokens))
    found.sort(key=lambda reference: reference.start)
    return found


_INT_LINE = re.compile(r"int%s+(.*)\Z" % _S, re.S)


def declared_globals(program):
    """The names declared with `int a,b=2` lines of Program.s."""
    names = set()
    for line in program.replace("\r\n", "\n").split("\n"):
        match = _INT_LINE.match(statement_of(line))
        if not match:
            continue
        for part in match.group(1).split(","):
            name = part.split("=")[0].strip(_WS)
            if name:
                names.add(name)
    return names


# ---- checks -----------------------------------------------------------------

_LABEL = re.compile(r"([^%s:=\"(){}.,]+):\Z" % _S[1:-1])
_GOTO = re.compile(r"goto%s+([^%s]+)\Z" % (_S, _S[1:-1]))
_CALL = re.compile(r"call%s+([^%s]+)\Z" % (_S, _S[1:-1]))
_BY_NAME = re.compile(r"(ref|click|vis|tsw)%s" % _S)
_BLOCK_HEAD = re.compile(r"(\}%s*else%s+)?(if|while|for)%s*\(" % (_S, _S, _S))


def _unclosed(braces, counted):
    """Which { to blame when some are never closed. Counting alone always
    blames the outermost ones; in code indented as the editor indents it, a }
    belongs to the { in the same column, which points at the block that was
    actually left open. `counted` is what plain counting found, and is used
    when the columns don't tell a consistent story.
    `braces`: [(line, column, closes)]; `counted`: [(line, column)]."""
    if not counted:
        return counted
    stack = []
    blamed = []
    for line, column, closes in braces:
        if not closes:
            stack.append((line, column))
            continue
        match = len(stack) - 1
        while match >= 0 and stack[match][1] != column:
            match -= 1
        if match < 0:
            if stack:
                stack.pop()
        else:
            blamed.extend(stack[match + 1:])
            del stack[match:]
    blamed.extend(stack)
    return sorted(blamed, key=lambda brace: brace[0]) if len(blamed) == len(counted) else counted


def compiler_loses_text_end(line):
    """True if the compiler would find no end to a text constant on this
    line. Its search treats every quote that follows a backslash as part of
    the text, even when that backslash is itself escaped. So after "a\\\\"
    the text goes on for it; if nothing closes it again, a // comment that
    follows is not recognised and the line fails to compile."""
    in_text = False
    for index, char in enumerate(line):
        if char == '"':
            if index == 0 or line[index - 1] != "\\":
                in_text = not in_text
        elif not in_text and line.startswith("//", index):
            return False
    return in_text


def _check_code(lines, macro_names):
    """Rules 1 to 8 as [(line number, column, message)], unsorted."""
    statements = [statement_of(line) for line in lines]
    labels = {}
    problems = []
    for number, statement in enumerate(statements, 1):
        match = _LABEL.match(statement)
        if match:
            if match.group(1) in labels:
                problems.append((number, 0, "label %s: is already on line %d"
                                 % (match.group(1), labels[match.group(1)])))
            else:
                labels[match.group(1)] = number
    for number, statement in enumerate(statements, 1):
        match = _GOTO.match(statement)
        if match and match.group(1) not in labels:
            problems.append((number, 0, "goto %s: there is no %s: line in this event"
                             % (match.group(1), match.group(1))))
        match = _CALL.match(statement)
        if match and match.group(1) not in macro_names:
            problems.append((number, 0, "call %s: there is no macro with that name"
                             % match.group(1)))

    open_braces = []
    braces = []
    for number, line in enumerate(lines, 1):
        statement = statements[number - 1]
        if statement == "":
            continue
        all_tokens = tokenize_line(line)
        comment = next((t for t in all_tokens if t.type == "comment"), None)
        if comment is not None and compiler_loses_text_end(line):
            problems.append((number, comment.start, "the compiler does not see this // comment, because the text before it ends in a backslash. Put the comment on a line of its own"))
        tokens = significant(all_tokens)
        for k, token in enumerate(tokens):
            if token.type == "punct" and token.text == "{":
                open_braces.append((number, token.start))
                braces.append((number, token.start, False))
            elif token.type == "punct" and token.text == "}":
                braces.append((number, token.start, True))
                if open_braces:
                    open_braces.pop()
                else:
                    problems.append((number, token.start, "} without a { before it"))
                following = tokens[k + 1] if k + 1 < len(tokens) else None
                if (following is not None and following.type == "keyword"
                        and following.text == "else" and following.start > token.end):
                    problems.append((number, token.start, "} else: write }else, with no space"))
            elif token.type == "number" and token.text.startswith("0x") and len(token.text) % 2:
                problems.append((number, token.start,
                                 "%s: hex numbers need an even number of digits (0x0%s)"
                                 % (token.text, token.text[2:])))
            elif token.type == "text" and token.open:
                problems.append((number, token.start, "the text constant has no closing \""))
        head = _BLOCK_HEAD.match(statement)
        if head and statement.endswith("{"):
            problems.append((number, 0, "%s: the { goes on a line of its own" % head.group(2)))
    for number, column in _unclosed(braces, open_braces):
        problems.append((number, column, "{ is never closed"))
    return problems


def _in_order(problems):
    problems.sort(key=lambda problem: problem[:2])   # stable: line, then column
    return [(number, message) for number, _, message in problems]


def check_code(lines, macro_names):
    """Mistakes in the code of one event (a list of lines) that can be seen
    without knowing the rest of the project: rules 1 to 8 of the module
    docstring. Returns [(line number from 1, message)] in line order."""
    return _in_order(_check_code(lines, macro_names))


class Names:
    """What code can name, for `check_names`: the pages in page-id order, each
    with its components; and the globals of Program.s.

    `pages` is [(page name, [(component name, vscope or None)])], the page's
    own component first (it goes by the page's name, whatever its objname)."""

    def __init__(self, pages, program=""):
        self.pages = []          # per page: {name: vscope}
        self.page_by_name = {}   # first page of that name -> index
        for index, (page_name, components) in enumerate(pages):
            by_name = {}
            for position, (name, vscope) in enumerate(components):
                if position == 0:
                    name = page_name
                if name and name not in by_name:
                    by_name[name] = vscope
            self.pages.append(by_name)
            self.page_by_name.setdefault(page_name, index)
        self.globals = declared_globals(program or "")


def _check_names(lines, names, page):
    problems = []
    here = None if page is None else names.pages[page]
    for number, line in enumerate(lines, 1):
        statement = statement_of(line)
        if "." in statement:
            _check_references(line, number, names, page, here, problems)
        if _BY_NAME.match(statement):
            _check_parameter(line, number, names, here, problems)
    return problems


def _check_references(line, number, names, page, here, problems):
    """Rule 9. Only names that certainly don't resolve: system variables,
    declared globals and anything reached through p[..] or b[..] are left
    alone."""
    for reference in references_in(line):
        if len(reference.segments) < 2:
            continue
        first, second = reference.segments[:2]
        if first.indexed:
            continue
        # A page's own name in front (main.loop0.aph inside main) is a
        # page.component.attribute reference like any other.
        own_page = page is not None and names.page_by_name.get(first.name) == page
        if here is not None and first.name in here \
                and not (own_page and len(reference.segments) >= 3):
            continue
        if first.name in names.globals or first.name in SYSTEM_VARIABLE_NAMES:
            continue
        other = names.page_by_name.get(first.name)
        if other is None:
            problems.append((number, reference.start,
                             "%s: there is no component or page with that name" % first.name
                             if here is not None else
                             "%s: not a page. Code outside a page names the page first, as in page.%s"
                             % (first.name, first.name)))
            continue
        # page.component.attribute
        if len(reference.segments) < 3 or second.indexed:
            continue
        if second.name not in names.pages[other]:
            problems.append((number, second.start, "%s: page %s has no component with that name"
                             % (second.name, first.name)))
        elif other != page and names.pages[other][second.name] == 0:
            problems.append((number, reference.start,
                             "%s.%s is local to its page. Set its vscope to global to use it from %s"
                             % (first.name, second.name,
                                "another page" if here is not None else "here")))


def _check_parameter(line, number, names, here, problems):
    """Rule 10: the component that ref, click, vis and tsw act on. Numbers
    (ids) and names that could be variables are left alone."""
    tokens = significant(tokenize_line(line))
    if len(tokens) < 2 or tokens[0].type != "instruction" or tokens[1].type != "name":
        return
    if len(tokens) > 2 and not (tokens[2].type == "punct" and tokens[2].text == ","):
        return
    instruction, parameter = tokens[0].text, tokens[1].text
    if (here is not None and parameter in here) or parameter in names.globals:
        return
    problems.append((number, tokens[1].start,
                     "%s %s: there is no component with that name on this page"
                     % (instruction, parameter) if here is not None else
                     "%s %s: code outside a page can't name a component here (its id works)"
                     % (instruction, parameter)))


def check_names(lines, names, page):
    """Rules 9 and 10 of the module docstring for the code of one event (a
    list of lines). `names` is a `Names`; `page` is the index of the page the
    code belongs to, or None for a macro or Program.s, where no component can
    be named without its page. Returns [(line number from 1, message)]."""
    return _in_order(_check_names(lines, names, page))


def check_all(lines, macro_names, names, page):
    """`check_code` and `check_names` together, in line order, as the web
    pane lists them."""
    return _in_order(_check_code(lines, macro_names) + _check_names(lines, names, page))
