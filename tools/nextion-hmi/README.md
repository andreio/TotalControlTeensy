# nextion-hmi

Edit Nextion Editor `.HMI` project files without the editor's window, and compile them to `.tft` with the official Nextion Editor running unseen under Wine. Python 3, standard library only.

Pipeline: edit the `.HMI` → `nextion-compile` → `scripts/nextion_upload.py` sends the `.tft` to the display. You can drive it from the **Display pane of the Total Control web editor** (see below), from the `hmi` command, or from Python.

## Status

What works, and how it was checked. "Compiles" always means: Nextion Editor 1.68.2 opened the file this tool wrote and compiled it with 0 errors.

- **Reading.** The container, every page, component, attribute and event code block, the macros, the startup script, the project settings, pictures and fonts are parsed into a model.
- **Writing an unmodified project gives a byte-identical file**, with all three kinds of checksum (pages, entry table, project settings) recomputed rather than copied. Checked on `TotalTotalController.HMI` (editor 1.68, 4 pages, 166 components) and on three versions of the example project in [MMMZZZZ/Nextion2Text](https://github.com/MMMZZZZ/Nextion2Text) (editor 1.60–1.61, 14 pages, 550 components each).
- **Changing values**: positions, sizes, colours, texts of another length, event code, macros, the startup script. Compiles. A deliberate code error comes back as the editor's own error message.
- **Changing structure**: adding, removing, reordering and duplicating components; adding (blank, or one of the editor's four keyboard pages), deleting, reordering, renaming and duplicating pages. New components are the editor's own defaults for all 30 component types of its Toolbox, read from the editor (`nextion_hmi/catalog.py`). Compiles, including a page holding one of every component type.
- **Pictures**: adding, replacing and deleting. The display's picture encoding is written here; for the same pixels it is byte for byte what the editor writes (lossless pictures of the Intelligent, Basic and Enhanced series, with or without transparency). Compiles (tried in the Intelligent-series project).
- **Fonts**: adding a `.zi` file made by the editor's font generator, and deleting. Fonts are decoded well enough to draw text as the editor draws it (checked pixel for pixel against the editor in about 90 cases). Compiles. The library makes no fonts; the Display pane does, in the browser, from a typeface or a font file ("Make a font" under Pictures and fonts). A font made there, given to a text component of the real project, compiles.
- **Stable ids** when components and pictures are removed, and **`hmi ids`** to list ids for firmware and compare two versions (below). Compiles, also with a deleted picture's stand-in in the project (Intelligent and Basic series).
- **Reading the firmware** (`hmi firmware`, `hmi ids FILE --firmware`, `GET /api/firmware`): the page ids, touch ids and display commands the controller's C++ sources hard-code, and where a project no longer matches them. Checked against this repository's `src/` and against fixture sources written in other styles; it is pattern matching, not a C parser (see below).
- **New projects and device settings**: `hmi new` (and "New project" in the pane) makes the project Nextion Editor's File > New makes, for any of the 27 display models the editor offers, in any of its four directions and 24 character encodings. For the same choices the file is byte for byte the editor's (all 139 projects the editor made when its dialog was harvested), and it compiles. `hmi device` (and "Device settings" in the pane) changes the model, direction and encoding of an existing project with the effects the editor's Device dialog has, fonts stored again for a turned display included, and says what the change leaves to you.
- **Code checks without compiling**: `goto`/label/`call` mistakes, unbalanced braces, `} else`, `if(..){`, odd hex numbers, unclosed text, and names that don't exist. Each rule was tried in the compiler, which rejects what is flagged; all code in the sample projects passes with nothing flagged.
- **The Display pane** is the browser UI for all of the above. Its first version (selecting, dragging, resizing, editing properties and event code, saving, compiling) was exercised in a real browser. The parts for structure, pictures and fonts were still being finished when this was written; the server calls behind them were exercised directly, and the files they wrote compile.

What doesn't, or isn't known:

- **Nothing written by this pipeline has been run on the physical display yet.** Everything above ends at a successful compile in the official editor. Uploading from the pane has not been run against the display either.
- Catalog data (new components, new pages) is for one display model: NX4827P043_011 (Intelligent 4.3", 480x272), editor 1.68.2. Adding components to a project for another model is untried.
- Pictures stored with a compression quality below 100 (JPEG-coded) and pictures of Discovery-series projects are carried through unchanged, but that coding can't be decoded or written here. Audio, video and animation resources are not handled at all.
- Fonts in formats older than the current one, and in multi-byte encodings other than UTF-8, are carried through but not drawn.
- Of the project settings, the display model, the direction and the encoding can be changed. The password and the Project tab of the editor's Device dialog ("One-time update of TFT files", memory settings, the two "Ignore ... resources" boxes) are read at most, not changed.
- A change of display changes no component: nothing is moved, scaled or converted for another series (Nextion Editor does none of that either). `hmi device` and the pane list what ends up off the screen.
- Pictures in a project for a turned display (direction 90, 180, 270) are stored turned once Nextion Editor has opened it, and that coding can't be read or written here. The pane shows such pictures from their source files, as always; a picture added here is stored upright, and Nextion Editor converts it when it next opens the project (and in every compile).
- A new project has no macros until one is added in Nextion Editor: the entry for them only exists from then on.
- **Text is handled as Latin-1** so that every byte survives a round trip. The project's real character encoding is not applied: in a project set to UTF-8, a non-ASCII character appears as its separate bytes (`Ã©` for `é`) wherever text is listed or typed (`hmi dump`, `hmi set`, attribute and code fields), and has to be typed that way to be stored correctly.
- When a font is deleted, attributes that pointed at later ones are renumbered. Pictures keep their ids when one is deleted, unless you ask for the gaps to be closed; then attributes follow, but ids written as numbers in code (`b0.pic=3`) do not, and are reported as warnings.
- A picture's file name is known only for PNG files added through this tool (it is kept inside the stored PNG). Pictures imported in Nextion Editor, and JPEG, BMP and GIF files, are listed by size.
- What the display shows for a component that points at a deleted picture's stand-in, or past the last picture, has not been tried. Both compile.

## Edit visually: the Display pane

The UI lives in the web editor (`~/projects/totalcontrol`, pane "Display", code in `src/editor/displayEditor/`). A browser can't run Wine or reach the display, so the pane works with a small local server from this folder:

```sh
tools/nextion-hmi/hmi-server        # then open the web editor and choose Display
```

- **Opening a file** uses the browser's file picker and sends the file to the server, which keeps a private working copy. The server never reads your folders itself, so macOS folder permissions (Downloads, Documents) don't matter to it.
- **Saving** applies the changes to the working copy, then the browser writes the new file back over the one you opened (Chrome and Edge; other browsers download it instead). It is refused if the file changed on disk since it was opened, for example because Nextion Editor saved it. Don't keep the same project open for editing in both.
- Before every save the previous version is copied to `~/.local/share/nextion-hmi/backups/NAME/` (newest 20 kept).
- **Compiling** runs `nextion-compile` on the working copy; the result can be downloaded as a `.tft`.
- **Uploading** runs `scripts/nextion_upload.py` on that `.tft`; it is only offered for a compile of the current version.
- Besides values, the pane can add, delete, duplicate and reorder components and pages, manage pictures and fonts, and edit macros and `Program.s`.
- Code editors mark the mistakes listed under "Code checks" below as you type.
- Blank lines in code disappear on save, because Nextion Editor never stores them either.
- Pictures are shown as imported. Text is drawn with the project's own fonts where they can be decoded, otherwise with a stand-in font of about the right size.
- The server listens on `127.0.0.1:8377` only and refuses requests from pages that aren't served from localhost. The pane's address for it can be changed with `VITE_HMI_SERVER`.
- The server also reads the controller's sources, to tell the pane which ids and names the firmware relies on (see "What the firmware expects" below). It only reads them: `src/` of this repository, or the folder given with `hmi-server --firmware DIR` or `NEXTION_FIRMWARE_SRC`.
- **New project** (the empty state, the project menu, ⌘K) asks for the display (by series, or by typing part of a part number, a size or a resolution), the direction and the text encoding, then for where to save, and opens the new file. It can put in one small font, because a project without any can't show text. **Device settings** (the project menu, ⌘K) changes the same three for the open project: it says what will change before you apply it, it takes effect at once and outside Undo, and your file gets it with the next Save. Both need an `hmi-server` started from this version.
- Deleting a picture in the pane keeps every other picture's id (see "Picture ids stay where they are, too"). The free id shows as a free slot that a picture can be put into; closing the gaps is a separate step that lists what moves, and which attributes, code lines and firmware lines name those numbers, before it asks.
- Pictures the pane drew for blocks are marked as drawn by the editor and say what they belong to; replacing or deleting one by hand warns that the block draws it again.
- "Make a font" (Pictures and fonts) turns a typeface on the computer, or a font file, into a `.zi` and adds it to the project.
- The Ids view lists page, component and picture ids, shows beside each what the firmware calls it and does with it, and lists where the two disagree (see "What the firmware expects"). Its C export is the text `hmi ids --format c` prints.
- A save is refused if a component is less than 2 pixels wide or high: Nextion Editor would not open the file (see "Components too small for Nextion Editor").

### Ids stay where they are

On the display, a page or component is known only by its id, and the id is simply its position: page ids are the order of the pages, a component's id is its place in the page (the page itself is 0). The firmware hard-codes these numbers (`NEXTION_PAGE`, `NEXTION_BUTTONS` in `src/nextion_main.h`): a touch arrives as page id and component id. Take a component out of the middle of a page the plain way and every later one silently gets a new id.

The pane and the library don't do that:

- **Deleting a component leaves its id free.** A placeholder takes its place: a Variable named `_free<id>` (for example `_free5`), which is never drawn. Everything after it keeps its id. (At the very end of a page nothing comes after, so nothing is left behind.)
- **A new component gets a new, highest id**, or, if you choose, one of the free ids.
- **Reordering components, compacting the free ids away, and deleting or moving a page change ids by nature.** The pane lists which ids would change and asks first; the server refuses a save that moves an id unless that was confirmed.

Before flashing a new `.tft`, compare it with the version the firmware was written for:

```sh
tools/nextion-hmi/hmi ids OLD.HMI --diff NEW.HMI
```

```
removed  main.q13                       was id 16 (kept free)
added    main.added0                    id 40
no existing id changed
```

The exit status is 1 if any page, component or picture that exists in both files changed its id (those lines say `CHANGED  main.loop0  id 21 -> 20`), so it can guard a build script. Pages are matched by name, components by name within their page, pictures by their content.

To get the numbers into firmware:

```sh
tools/nextion-hmi/hmi ids FILE.HMI                          # a table of every page, component and picture
tools/nextion-hmi/hmi ids FILE.HMI --format c --page main   # C enum for one page
tools/nextion-hmi/hmi ids FILE.HMI --format c               # all pages, plus the page ids and picture ids
tools/nextion-hmi/hmi ids FILE.HMI --format json            # {"pages": [...], "pictures": [...]}
```

```c
// Page main (id 0)
enum NEXTION_MAIN_IDS {
  EDIT = 3,
  COPY = 4,
  PASTE = 5,
  BANK_UP = 6,
  ...
};
```

Names are the component names in upper case (`bankUp` becomes `BANK_UP`). The C output leaves out the page's own component (id 0), free ids and, unless you add `--all`, components that can't be touched (timers, variables). Pictures come last, as `enum NEXTION_PICTURE { PIC_<file name> = 2, ... }` (`PIC_<id>` for a picture whose file name isn't known); `--page` leaves them out. C enumerators share one namespace, so when several pages are printed each name gets its page in front (`MAIN_EDIT`, `PERFORMANCE_EDIT`); `--prefix page` or `--prefix none` forces one or the other. Without the prefix, check for clashes with names the firmware already has: Arduino defines `B0`, `B1`, `B10`, ... as binary constants, which is what Nextion's default button names `b0`, `b1`, `b10` turn into.

### Picture ids stay where they are, too

A picture's id is its position in the project's picture list, and code and firmware write it as a plain number: the controller sends `r3.picc=3` to light a button. Nextion Editor closes the gap when a picture is deleted, so every later picture gets a new id. Here it doesn't:

- **Deleting a picture leaves its id taken** by a stand-in: one transparent pixel whose source file is called `_free.png`. Every other picture keeps its id and no attribute is rewritten. The last picture is really removed, together with stand-ins that end up last. Nextion Editor shows a stand-in as an ordinary 1×1 picture and keeps it when it saves.
- **A new picture gets a new, highest id**, or, if asked (`reuseFree` in the server call, `add_picture(..., reuse_free=True)` in Python), the lowest free one.
- **Closing the gaps renumbers** the pictures after them. The server only does it when told that the user agreed (`POST /api/picture/compact` with `allowIdChanges`), as for component ids; in Python it is `Project.compact_pictures()`. Attributes follow their pictures; numbers in code and in firmware do not.

In the pane (Pictures and fonts) this reads as: deleting says "Every other picture keeps its id" and leaves a tile "Free id N" with "Put a picture here"; a new picture goes to the end unless "New pictures take free ids" is ticked; and "Close the gaps…" shows the server's list of what would move, the attributes that follow, and the code lines and firmware lines that would have to be changed by hand, and does nothing until that is agreed to. With an `hmi-server` from before stable picture ids, the pane says what that server does instead: later pictures move down and attributes are renumbered.

`hmi ids OLD.HMI --diff NEW.HMI` covers pictures:

```
removed  picture 480x272                was id 0 (kept free)
replaced picture _gen.tile.99ff.png     id 1 has another picture now
added    picture _gen.toggle.ab12cd.png id 4
no existing id changed
```

A picture is the same picture when its bytes are the same, so a picture found at another id is `CHANGED` (and the exit status 1), while other content at the same id is `replaced`: nothing moved, but check that it is what the firmware means by that number.

### What the firmware expects

The controller's sources hard-code what they need of the display: page ids and component ids in enums, and component names, attributes and picture numbers inside the commands they send. `hmi` reads them (and only reads them):

```sh
tools/nextion-hmi/hmi firmware                      # src/ of this repository; or: hmi firmware DIR
tools/nextion-hmi/hmi ids FILE.HMI --firmware       # what the firmware expects and FILE doesn't have
```

```
pages (4)
    0  MAIN_PAGE        nextion_main.h:23
  ...
touches (26)
    3  EDIT             not handled
    6  BANK_UP          nextion_main.cpp:73  only on MAIN_PAGE
  ...
commands (9)
  rack.cpp:8         r%d.picc=%d                      set r%d . picc = 3 or 2
  ui.cpp:45          page %d                          page
```

`hmi ids FILE --firmware` prints one line per mismatch, as `file:line: what`, and exits with 1 if there is any:

- a page enum entry whose number is no page of the project;
- a touch enum entry whose number is no component, a free id, or a timer or variable (which never report a touch), on the pages the firmware uses the entry for: the pages its handler is limited to (`pageNumber == MAIN_PAGE`), else every page the page enum names;
- a command that sets a picture attribute to a number that is no picture, or a deleted one (`r%d.picc=%d` with `toggled ? 3 : 2`);
- a command that sets `name.attribute` where no page has a component of that name (`loop%d` matches `loop0`, `loop1`, ...).

It ends with the pages by id (`MAIN_PAGE = 0 (main), ...`): the firmware's names and the project's are matched by number only, so read that line once.

The pane's Ids view shows the same reading beside the ids: each page with the firmware's name for its id, each component that reports a touch with the enum name of its id (green where a `case` acts on it, grey where it is only named), `.picc` or `.txt` where a command sets that attribute, and each picture with the command that sends its number. Above the tables it lists the mismatches: the ones this command prints, and two kinds this command does not look for, because they are the project's side: a component that reports a touch under an id the firmware has no name for, and a command whose names exist on some of the pages that report touches but not on all. For `TotalTotalController.HMI` and today's sources the command prints no mismatch and the pane lists those two: `q13` (id 16) reports a touch on three pages and the firmware has no name for 16, and `r%d.picc=%d` (`rack.cpp:8`) finds `r0`…`r8` on `main` only.

The folder is `DIR`, else `NEXTION_FIRMWARE_SRC`, else `src/` of the repository this tool is in (`hmi-server --firmware DIR` for the server). The reader recognises shapes rather than parsing C: enums (the page enum has PAGE in its name; touch enums have BUTTON, COMPONENT or TOUCHES, or end in `_IDS` as `--format c` writes them), `case NAME:` and `x == NAME`, and calls that print a text constant to the display (`NEXTION_PRINT`, `NEXTION.printf`, a macro or `#define` that leads there). What it doesn't recognise it leaves out, so a clean answer is not proof; the rules are in the docstring of `nextion_hmi/firmware.py`.

### Linked code: `//@shared`

Nextion Editor has no way to share an event handler between pages, and macros can't use a page's own component names, so the same code often sits in several events. The pane can keep such copies identical. The link is two comment lines around each copy:

```
//@shared blink
blink.val=1-blink.val
ref loop0
//@end
```

- All blocks with the same name, anywhere in the project, are copies of each other. A block can be a whole event or part of one. Blocks don't nest.
- A name is letters, digits, `_`, `.` or `-`. The marker lines hold nothing else (`//@end` may be followed by a space and a note).
- Editing one copy in the pane changes all the others, as long as they were identical before the edit. If they already differed, nothing is overwritten: the pane reports the block as differing until you pick a version.
- Copies count as identical when their lines match after trimming each line and dropping blank lines. Each copy keeps its own indentation.
- The markers are ordinary comments: they are stored in the `.HMI` file, the compiler ignores them, and Nextion Editor keeps them. A copy edited in Nextion Editor just shows up as differing the next time the project is opened in the pane.

This is a convention of the pane only. The `hmi` command and the library treat the markers as comments.

### Blocks: `//@block`

The pane's blocks (a button, a toggle, a tile, ...) are stored the same way, as comments: `//@block NAME KIND {json}` lines in a page's first event, `//@theme {json}` and the like in `Program.s`, long lines continued on lines that start with `//@+ `, and generated code between `//@gen NAME` and `//@/gen`. The compiler, `hmi check` and the rest of the library take all of them for ordinary comments. To see what a file holds:

```sh
tools/nextion-hmi/hmi blocks FILE.HMI            # or --format json
```

```
page 0: main  (2 blocks)
  r0     toggle  {"art":"wrap","parts":{"touch":"r0"}}
  tiles  grid    {"of":"tile","names":"loop%d","count":8}

Program.s
  theme  {"accent":"#3b82f6","radius":8}
```

It joins the continuation lines and says where the JSON doesn't parse. What a block means, and whether its components still match it, is the pane's business.

## Edit: `hmi`

```sh
tools/nextion-hmi/hmi info   FILE.HMI
tools/nextion-hmi/hmi dump   FILE.HMI -o DIR      # one text file per page, good for diffs
tools/nextion-hmi/hmi verify FILE.HMI             # read/write round trip
tools/nextion-hmi/hmi check  FILE.HMI             # code mistakes and too-small components, without compiling
tools/nextion-hmi/hmi ids    FILE.HMI             # page, component and picture ids (see above)
tools/nextion-hmi/hmi ids    FILE.HMI --firmware  # compare with the firmware sources (see above)
tools/nextion-hmi/hmi firmware                    # what the firmware sources expect of the display
tools/nextion-hmi/hmi blocks FILE.HMI             # the pane's block markers
tools/nextion-hmi/hmi models [4827 | 7.0 | 800x480]  # the displays Nextion Editor offers (--encodings: the encodings)
tools/nextion-hmi/hmi new    OUT.HMI --model NX4827P043_011 [--direction 90] [--encoding utf-8] [--starter-font]
tools/nextion-hmi/hmi device FILE.HMI             # its display, direction and encoding
tools/nextion-hmi/hmi device FILE.HMI -o NEW.HMI --direction 90   # a copy with them changed (--model, --encoding)
tools/nextion-hmi/hmi set    FILE.HMI -o NEW.HMI main.loop0.txt=ABC main.loop0.x=10 \
                             main.loop0.pco=0xF800 main.edit.codesup=@up.txt \
                             macro.blink_all=@blink.txt       # create or replace a macro
```

`set` writes a new file and refuses to overwrite an existing one. A page is addressed by id (`0`), name (`main`) or entry name (`0.pa`).

`new` and `device -o` don't overwrite either. `new` writes what Nextion Editor's File > New writes: one empty page `page0` of the screen's size and the editor's default startup script, with no font; `--starter-font` adds the small ASCII font the editor brings with its keyboard pages, so that a text compiles. `device -o` prints what it changed and, as warnings, what it leaves to you:

```
Display direction: 90° instead of 0°.
9 fonts stored again for 90°, as the display needs them.
Screen: 272 × 480 pixels instead of 480 × 272. Every page is that size now; no component is moved or resized.
warning: 34 components are off the screen now: main.pageLeft, main.pageRight, ...
warning: The keyboard page keybdA was laid out for 480 × 272. Delete it and add it again ...
```

### Code checks

`hmi check` (and `Project.check()`, and the pane's code editors) report what the compiler would reject, without running it:

- `goto NAME` with no `NAME:` line in the same event; the same label twice; `call NAME` with no macro of that name.
- `{` and `}` that don't balance.
- `} else` (the compiler wants `}else`), and `if(..){`, `while(..){`, `for(..){` (the `{` goes on its own line).
- A hex number with an odd number of digits (`0x123`; write `0x0123`).
- A text constant without its closing quote.
- `name.attribute` where `name` is neither a component of the page, nor a page, nor a global declared with `int` in `Program.s`, nor a system variable.
- `page.component.attribute` where that page has no such component, or where the component is local (`vscope` 0) and the code is on another page.
- `ref`, `click`, `vis` or `tsw NAME` where the page has no component of that name; in a macro or `Program.s`, any component name there (only ids work).

The checks only speak when they are certain. Anything reached through `p[..]` or `b[..]`, ids written as numbers, and other instructions' parameters are not looked at, so a project with no findings can still fail to compile; the compiler's own messages then show up in the compile report.

### Components too small for Nextion Editor

Nextion Editor does not open a project that holds a component less than 2 pixels wide or high. It shows "Width can not be less than 2" (or "Height can not be less than 2") and stays empty, so the project can't be compiled either. Tried in editor 1.68.2 on copies of the real project: a crop at width 1 and 0 and at height 1 and 0, a text at width 1, a hotspot at height 1 and a keyboard page's button at width 1 are all refused; a crop of 2 by 2 opens and compiles. Nothing in the file format minds such a size (`hmi verify` passes), so it is checked on its own:

- `hmi check` prints one line per such component and exits with 1: `main.edit: 1 pixel wide: Nextion Editor does not open a project with a component less than 2 pixels wide ("Width can not be less than 2")`. In Python it is `Project.size_problems()`.
- `hmi set` still writes the file, with a warning.
- `hmi-server` refuses a save that would leave such a component in the project (`400`, with that line); nothing is written.

### From Python

```python
from nextion_hmi import Project, ids
from nextion_hmi.catalog import new_component

project = Project.load("copy.HMI")
main = project.page("main")
loop0 = main.component("loop0")
loop0.set("txt", "ABC")
loop0.move(x=10, y=59)          # keeps endx/endy consistent
loop0.set("pco", 0xF800)        # RGB565
main.component("edit").set_event_code("codesup", "edit.picc=2")
project.set_macros(project.macros() + [("blink_all", "sys0=sys0+1")])

before = project.id_map()        # pages in id order, each with its components
main.remove_component("q13")     # leaves the placeholder _free16: no other id moves
button = new_component(98, "go") # 98 = button, with the editor's defaults
button.move(x=10, y=10)
main.add_component(button)       # a new highest id; reuse_free=16 would take the free one
# main.compact()                 # drops placeholders; returns [(name, old id, new id)]
print(ids.diff_text(ids.diff(before, project.id_map())))

print(project.check())          # [(where, line, message)]
project.save("edited.HMI")      # fails if the file exists
```

Pages are added, removed and reordered with `Project.set_pages`, pictures and fonts with `Project.add_picture`, `replace_picture`, `remove_picture`, `add_font`, `remove_font`; `nextion_hmi/pictures.py` encodes a picture from RGBA pixels or a PNG. `dev/CONTRACT.md` lists these functions with their arguments.

```python
from nextion_hmi import firmware, ids
from nextion_hmi.pictures import encode_picture
from nextion_hmi.resources import with_file_name

before = ids.picture_map(project)
project.remove_picture(1)                 # leaves a stand-in: pictures 2, 3, ... stay 2, 3, ...
png = with_file_name(open("lit.png", "rb").read(), "lit.png")     # the PNG then carries its name
new_id = project.add_picture(*encode_picture(480, 272, None, "lit.png", png), reuse_free=True)   # 1 again
print(ids.diff_text(ids.diff_pictures(before, ids.picture_map(project))))
# project.compact_pictures()              # closes the gaps: returns ([(old id, new id)], warnings)

info = firmware.read_firmware()           # src/ of this repository, or read_firmware("DIR")
for problem in firmware.compare(info, project.id_map(), ids.picture_map(project)):
    print(problem["at"], problem["message"])
```

```python
from nextion_hmi import device
from nextion_hmi.newproject import new_project

print([m["name"] for m in device.models()])            # the 27 displays; device.series() groups them
project = new_project("NX4827P043_011", direction=90, starter_font=True)   # encoding: iso-8859-1, as in the editor
project.save("new.HMI")
print(project.device())                                # model, series, direction, encoding, width, height
answer = project.set_device(model="NX8048P050_011", direction=0, apply=False)   # a preview: nothing changes
print(answer["changes"], answer["warnings"])
project.set_device(direction=0)                        # as the editor's Device dialog does it
```

## Compile: `nextion-compile`

```sh
tools/nextion-hmi/nextion-compile IN.HMI OUT.tft
tools/nextion-hmi/nextion-compile --warm          # start the editor now, so the next compile is quick
tools/nextion-hmi/nextion-compile --stop          # close the editor
tools/nextion-hmi/nextion-compile --setup         # after reinstalling Wine or the editor
```

It prints the editor's compile report and exits non-zero if the compile fails or the editor refuses the file. `IN.HMI` is only read; the editor works on a copy.

Starting the editor takes about 20 seconds; a compile in an editor that is already running takes 3 to 5 (measured on `TotalTotalController.HMI`, a 9 MB `.tft`). So the editor is left running after a compile, unseen, using about 400 MB of memory and a few percent of one processor core, and the next compile opens its project in it. It closes itself after 30 minutes without a compile; `NEXTION_COMPILE_IDLE` sets another number of seconds, and 0 closes it at the end of every compile. `hmi-server` starts the editor when the pane opens a project, so the first compile is quick too, and closes it when the server stops. (`NEXTION_HMI_WARM=0` keeps the server from doing that; a test server that never compiles should set it, since the editor is started in whatever `NEXTION_COMPILE_HOME` names, and without that variable that is your own.)

How it works:

- The first run clones `~/.wine-nextion` and `~/projects/nextion editor` into `~/.local/share/nextion-compile` (APFS clones, so instant and without using extra disk space). Your normal editor, its prefix and its settings are never touched.
- The clone uses Wine's null display driver, so no window ever appears, and has no serial ports, so it can't reach the display or the Teensy.
- `compile/NxHook.cs` is a small agent that the .NET runtime loads into the editor (through the `APPDOMAIN_MANAGER_*` environment variables). It finds the editor's own Compile button and "TFT file output" menu item by name and raises their click, exactly as a mouse click would. It only uses the editor's user interface objects; it doesn't call into the editor's internals.
- Only one compile runs at a time.
- If the running editor doesn't answer, or fails in a way that isn't the project's fault, it is closed and the compile is done again in a freshly started one.

If the editor shows a message instead of opening the project, `nextion-compile` reports its text (the words of the message, not only the box's title, "Nextion Editor"). "Width can not be less than 2" or "Height can not be less than 2" means a component is too small (`hmi check` says which). "Version mismatch" means a bad page checksum; "Wrong resource file or resource file has been damaged" means a bad entry table; "Wrong Hmifile or Hmifile has been damaged" means a bad project settings checksum.

## Tests

```sh
cd tools/nextion-hmi && python3 -m unittest discover tests -v
```

The tests read `~/Documents/TotalTotalController.HMI` and never write to it. Set `HMI_SAMPLES` to a colon-separated list to test other files. Some tests also read the development samples in `~/.local/share/nextion-hmi-dev/samples/` and are skipped without them. One reads the firmware sources in `src/` of this repository (skipped without them). They don't run the editor and don't open a port: `tests/test_server.py` calls the server's functions directly, with its data folder set to a temporary one. `tests/test_sizes.py` does the same for the save that a too-small component stops, and checks what `nextion-compile` reports for the editor's message box with a stand-in for the editor's answers.

The web pane has its own tests (Node and headless Chrome) under `dev/pane-tests/`; `dev/README.md` lists them.

## File format

The module docstrings hold the details:

- `nextion_hmi/container.py`: the archive (entry table, its journal copy, data area).
- `nextion_hmi/page.py`: page header, component table, attribute and event records; ids and placeholders.
- `nextion_hmi/checksum.py`: the page, table and `main.HMI` checksums.
- `nextion_hmi/project.py`: `main.HMI` (project settings and the list that gives pages, pictures and fonts their ids), and what the editor does when pages and resources are added or removed.
- `nextion_hmi/pictures.py`: the display's picture encoding and the stored source file.
- `nextion_hmi/fonts.py`: the font format and the rules for drawing text.
- `nextion_hmi/catalog.py`: the editor's defaults for new components and pages.
- `nextion_hmi/code.py`: macros (`comcode.sn`) and the code checks.
- `nextion_hmi/ids.py`: id maps for pages, components and pictures, their comparison and the C output.
- `nextion_hmi/resources.py`: the picture source entry, and where a picture's file name is kept.
- `nextion_hmi/firmware.py`: what is read from the controller's sources, and how.
- `nextion_hmi/blocks.py`: the pane's block markers.
- `nextion_hmi/device.py`: display model, direction and encoding: where they are kept, what changing them does, fonts for a turned display.
- `nextion_hmi/newproject.py`: a new project as the editor makes one.

Things inferred rather than confirmed:

- Two bytes of `main.HMI` (0x24 and 0x41) are unidentified; the library never changes them.
- Which glyph a UTF-8 font uses for a character outside its range is inferred from the sample fonts (see `fonts.py`).
- When the encoding changes, code is read in the old encoding by Python's table of that name. That is the editor's for utf-8, ascii and iso-8859-1; for the other 21 it was not compared (what is written in the new encoding was: for every character up to U+FFFF).
- Which way a direction of 90 or 270 turns the picture on the glass was not looked at on a display.

## Credits

The page header layout and record structure were first worked out by Max Zuidberg's Nextion2Text (MPL-2.0). The font header and glyph record layout were first described in Hein-Andre Gronnestad's nextion-font-editor notes. No code is copied from either.
