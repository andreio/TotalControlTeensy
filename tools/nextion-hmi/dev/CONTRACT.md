# API contract: web pane ⇄ hmi-server ⇄ library

This is what the three layers promise each other. Sections marked **(current)** exist today; sections marked **(planned)** are the target that parallel work builds towards. If you implement a planned part and must deviate, change this file in the same edit and say so in your report.

## Principles

- The server holds a *session*: a private working copy of the file the browser opened. The browser writes saved versions back to the user's file itself.
- The pane edits a *document* (pages, macros, startup script) locally with undo, and sends the whole document on save. The server makes the working copy match it.
- Resources (pictures, fonts) are changed by direct calls, outside the document and its undo. Each such call changes the working copy at once and returns the new project.
- Every item the server sends has a `key` that identifies it within the session. Items created in the pane have `key: null` until saved.

## Server (current)

```
GET  /api/status                      {canCompile, canUpload}
POST /api/open?name=N    (file bytes, application/octet-stream) -> Project
GET  /api/picture?session=S&id=N      the picture as imported
POST /api/save     {session, program, macros, pages} -> {changes, backup, project}
GET  /api/file?session=S              the working copy
POST /api/compile  {session} -> Job     GET /api/job?id=N -> Job
GET  /api/tft?session=S               the compiled .tft
POST /api/upload   {session} -> Job
```

Errors are `{error: "..."}` with a 4xx/5xx status; `410` means the session is gone (the pane reopens the file and retries).

```ts
type Project = { session, name, version, model, editorVersion, width, height,
                 pages: Page[], program: string, macros: Macro[] | null,
                 pictures: Picture[], fonts: Font[] }
type Page      = { entry, name, components: Component[] }      // components[0] is the page itself
type Component = { type, typeName, attributes: Attribute[], events: EventCode[] }
type Attribute = { name, kind: "text", value: string } | { name, kind: "int", value, min, max }
type EventCode = { section, label, code }                     // section e.g. "codesup"
type Macro     = { name, code }
type Picture   = { id, entry, extension, width, height, available }
type Font      = { id, entry, name, encoding, height }
type Job       = { id, kind: "compile" | "upload", running, ok, log }
```

Today `save` matches components to the file by position and can only change values.

## Server (planned)

### What the server can do

`GET /api/status` also answers `{structural, pictures, fonts, fontAtlas, firmware, stablePictureIds}` (booleans; the last two are described under "Blocks and flow" at the end). The server already sends keys and accepts keyed saves; it refuses, with `501`, only the parts whose library support is missing: creating or deleting pages and components needs `structural`, the picture calls need `pictures`, the font calls `fonts`, `GET /api/font` needs `fontAtlas`. A save without any `key` field is treated the old way (components matched by position), for older panes.

### Keys

`Page.key` is its entry name (`"0.pa"`). `Component.key` is `"<page key>#<index at load>"`. Both are `null` for items created in the pane. Keys are only meaningful for the project version they came with; after every save the pane replaces its document with the returned project.

### Catalog

```
GET /api/catalog?session=S -> {
  components: [{ type, typeName, label, group, visual,
                 attributes: Attribute[],        // the editor's defaults for a new component
                 events: EventCode[] }],          // with empty code
  pages: [{ template, label, system, keyboard }]  // "blank", and the editor's keyboard pages
}
```

`group` is a coarse family for the insert palette (`"display"`, `"input"`, `"media"`, `"logic"`, `"data"`). `visual` is false for components with no place on screen (timer, variable). The catalog is for the session's display model.

Additions (optional to use): a component entry also has `editorName` and `prefix` (the editor names new components `prefix` + number); a catalog attribute also has `shown` (the editor lists it in its Attribute pane; the others are internal) and, when shown, `note` (the editor's description), `runtime` (code may change it), `role` (`"color"`, `"picture"`, `"font"`, `"choice"`, `"keyboard"`, `"text"`, ...) and `choices: [{value, label}]`. `keyboard` is the value a component's `key` attribute takes to use that system page (0 for "blank"; 255 in `key` means none); the component must also have `vscope` 1. A system page must be named as its `template` ("keybdB"): the editor finds it by that name, and `new_page` raises `ValueError` for another.

### Save, structural

```
POST /api/save {
  session, program, macros,
  pages: [{ key: string | null,
            name,
            template?: string,                    // for key null: "blank" (default) or a system page
            components: Component[] | null }]     // null only with a system template: take it as is
} -> { changes, warnings, backup, project }
```

`warnings` are things the user should know that did not stop the save, such as code that still names a page that was renamed. Text attributes also carry `maxLength` (bytes) when the component limits them.

The server makes the working copy match:

- Page order is the order given; pages not listed are deleted. A page with `key: null` is created.
- Within a page, component order is the order given (it is also the drawing order and the ids). Components not listed are deleted. A component with `key: null` is created from the catalog entry for its `type`, then the given attribute and event values are applied. `components[0]` must be the page's own component and keep its key (or be `null` on a new page).
- The server assigns ids (`id` = index) and `endx`/`endy`; the pane need not send correct ones.
- Refused with `400` and a message per problem: a page or component name that is empty, longer than 14 bytes or duplicated; an unknown attribute; a value out of range; an unknown `type` or `template`; a component less than 2 pixels wide or high (`main.edit is 1 pixel wide: Nextion Editor does not open a project with a component less than 2 pixels wide ("Width can not be less than 2")`). The last one is checked on the whole project after the changes are applied (`Project.size_problems`), because Nextion Editor does not open such a file at all, so it could never be compiled; nothing is written.

What the pane sends, where the above leaves it open (`src/editor/displayEditor/document.ts`, `pagesToSave`):

- Every page carries `entry` beside `key` (a server from before keys finds the page by it), and `template` only when `key` is `null`.
- The catalog has no entry for the page type. For a new blank page the pane sends `components[0]` with `key: null`, copied from an existing page's own component with its events emptied, a white background (`sta` 1, `bco` 65535) and the new name. A page waiting for a system template is sent with `components: null` and the template's name.
- Projects from older editors (1.60/1.61) have attributes the 1.68 catalog lacks (`disup`). The pane leaves out attributes and events a catalog entry doesn't have when it sends a new or copied component, so such saves are accepted; the copies lose those values.
- The pane switches structure on from `status.structural` alone. In a development build, and only while `structural` is false, `window.__hmiMockCatalog` (shaped like the catalog answer) stands in for `GET /api/catalog` so the structural UI can be tried; saves with structural changes are then refused in the pane before anything is sent.

### Stable ids

The display knows pages and components only by id, and the id is the position: the compiler ignores the stored `id` attribute and numbers components by their order in the page (two files differing only in stored ids compile to identical output), and page ids are the page order. Firmware talking to the display hard-codes these numbers (touch events report page id and component id). So an id must never move unless the user asked for exactly that.

- **Deleting** a component in the pane replaces it with a *placeholder* that keeps its position: a Variable (type 52) from the catalog named `_free<id>` (for example `_free5`). Everything after it keeps its id. Placeholders are not drawn; the pane shows them as free ids and offers to reuse one when inserting ("use free id 5") or to compact them away explicitly.
- **Inserting** appends at the end of the page by default (a new, highest id). Reusing a free id replaces its placeholder.
- **Reordering** (drawing order) and **compacting** change ids by nature. The pane must show which ids change and ask first.
- The same care applies to pages: adding appends; deleting or reordering changes the ids of the pages after it and must be confirmed.
- The server enforces this: a save that would change the position of any existing page or component is refused with `409` and `{error, idChanges: [{page, component, from, to}]}` (`component: null` for a page id). The pane shows that list, and resends with `allowIdChanges: true` only after the user agrees. A successful save answers `idChanges` too (empty unless allowed).
- Picture ids are kept in place the same way, with a stand-in picture for a deleted one: see "Stable picture ids (server)" at the end. Font ids still shift when a font before them is deleted; that is covered by the reference checks of the delete calls below.

As the pane does it:

- A placeholder is any Variable named `_free` + digits, saved or not. If a confirmed reorder or compaction moves one, the pane renames it after its new position.
- A deleted component at the very end of a page is removed outright, and placeholders left at the end go with it: nothing comes after them to keep in place.
- Duplicates, pasted components and duplicated pages are appended (a new highest id). A new component from the insert palette can be put into a free id, and so can a pasted or duplicated copy when the user asks for it (context menu and command palette; the keyboard shortcuts always append).
- The pane asks twice about a move of ids: when the user reorders, compacts, or deletes or moves a page (listing the saved items whose id changes from where they are now), and again at the save, with the server's own list from the `409`. Items never saved are left out of the first list, since nothing relies on their ids yet.
- Before a delete the pane also lists code that still names the component (its bare name on its own page, `page.name` anywhere); such a project saves but does not compile until the code is changed.

### Pictures and fonts

```
POST /api/picture         {session, id: number | null, fileName, file: base64,
                           width, height, rgba: base64,   // id null adds, otherwise replaces
                           reuseFree?}                    // see "Stable picture ids (server)"
POST /api/picture/delete  {session, id, force?}
POST /api/picture/compact {session, allowIdChanges?}      // see "Stable picture ids (server)"
POST /api/font            {session, fileName, file: base64}     // a .zi: made by the pane (fonts/generate) or by Nextion Editor's font generator
POST /api/font/delete     {session, id, force?}
     -> each returns {project}
GET  /api/font?session=S&id=N[&extra=CODE,CODE,...] -> { height, encoding, missingAdvance, codeMask,
                                   glyphs: { [codePoint]: {x, y, w, h, advance, left} },
                                   atlas: "data:image/png;base64,..." }
```

The font answer is `Font.atlas()` plus four `Font` attributes. The atlas does not hold every glyph (one sample font has 54880): it holds U+0020 to U+024F, and the server should add the other characters the project's texts use. To draw a `txt`: decode its bytes with the font's `encoding` (UTF-8, or one character per byte); for each character look up `glyphs[codePoint & codeMask]`; draw that rectangle of the atlas, tinted with `pco`, at pen − `left`, and move the pen by `advance + spax`; a character without a glyph only moves the pen by `missingAdvance + spax`. Lines are `height + spay` apart. The remaining rules (line breaks, `xcen`/`ycen`, clipping, border inset) are in the docstring of `nextion_hmi/fonts.py`; `Font.layout` is the reference implementation.

The browser decodes the image (canvas) and sends raw RGBA beside the original file, so the server needs no image decoder. Deleting a font renumbers the ids after it; the server rewrites `font` attributes that pointed at later ids. Deleting a picture moves nothing ("Stable picture ids (server)", at the end). Both refuse with `409` (listing the users) if the deleted one is still referenced, unless `force`. References inside code are not rewritten; the answer lists them as warnings.

As the pane does it (`src/editor/displayEditor/assets/`, `fonts/`, `shell/useFonts.ts`):

- The add and replace answers also carry `id`. A refused delete is a `409` whose `error` ends with the users ("picture 2 is still used by: main.b0.pic, main.b0 codesup line 1"); the pane shows that list and sends `force` only after the user ticks a box. Code that names the id counts as a user, so a picture only code switches to is refused too.
- Pictures go through the browser's `ImageDecoder` with `premultiplyAlpha: "none"`, which gives the server the same RGBA as `read_png` (the resulting `N.i` is byte-identical to `encode_picture(..., rgba=None, ...)` for the PNGs tried); a canvas is the fallback where that decoder is missing or hands out another pixel layout (JPEG).
- Add and replace leave the document alone (the reducer's `refreshed`), and so does deleting a picture on a server with `stablePictureIds`: nothing in the pages changed. Deleting a font, closing the gaps in the picture ids, and deleting a picture on a server without `stablePictureIds` renumber: they are only offered while the document has no unsaved edits, and afterwards the pane takes the returned project as its document and drops its undo history (`saved`), because the server rewrote attributes. `AssetChange.renumbered` says which of the two happened. Every such change marks the file on disk as behind; the next Save writes the working copy to it.
- What the view shows and asks for pictures is under "Assets view (pane)" at the end.
- `GET /api/picture` has no version in its address, so the pane adds `&r=N` (ignored by the server) after each picture change to get the new bytes.
- Font atlases are kept per session and font entry and fetched when first drawn with. A character missing from an atlas is asked for with `extra` (all missing ones of a font together, at most 6000 per font); code points the answer still lacks are remembered as absent and draw as `missingAdvance`. Atlases are dropped when a font is added or deleted.
- The pane reads an optional `glyphs` (count) in each `Font` of the project and shows it; no server sends it yet.

## Library functions the server relies on (planned)

Names and shapes are fixed here so the pieces can be written in parallel. Each lives in the module named.

```python
# nextion_hmi/catalog.py
component_types() -> list[dict]                 # the "components" list above, JSON-ready
new_component(type: int, name: str) -> Component
page_templates() -> list[dict]                  # the "pages" list above
new_page(template: str, name: str, font_ids=None) -> Page   # "blank" or a system page; KeyError if unknown
template_fonts(template: str) -> list[bytes]    # .zi data a system page needs ([] for "blank")
install_fonts(project, template) -> list[int]   # adds the missing ones (Project.add_font), returns ids for font_ids=
new_page_for(project, template, name) -> Page   # install_fonts + new_page: what the server should call
component_resources(type: int) -> list[dict]    # pictures the editor imports with a component (file browser only)

# nextion_hmi/page.py
Page.renumber()                                 # ids = index; call after changing page.components.
                                                # Also renames placeholders after their position (_free<index>).
is_placeholder(component) -> bool               # module function: a Variable named _free<digits>
Page.free_ids() -> list[int]                    # the ids that placeholders keep free
Page.remove_component(component | name, keep_id=True) -> list[(name, old id, new id)]
                                                # keep_id: a placeholder takes its place (nothing at the page's end);
                                                # the list is then empty. keep_id=False: later components move down.
Page.add_component(component, reuse_free=None) -> int   # appends, or takes a free id (the id or "_free5"); returns the id
Page.compact() -> list[(name, old id, new id)]  # drops the placeholders
                                                # (The server doesn't need these: the pane sends placeholders as
                                                # components. They are the same operations for `hmi` and Python.)
Component.clone() -> Component                  # an independent copy
Component.is_text(name) -> bool                 # use instead of `name in TEXT_ATTRIBUTES`: dir, format and
Component.is_signed(name) -> bool               # vvs2 are text on some components, and signedness depends
Component.limits(name) -> (min, max)            # on the stored width
Page.name = "new name"                          # renames the header and the page component

# nextion_hmi/project.py
Project.set_pages(pages: list[Page])            # the pages in page-id order: existing Page objects
                                                # (from project.pages) and new ones; others are deleted.
                                                # Rewrites the N.pa entries and main.HMI (with checksum).
                                                # ValueError: no pages, a bad or duplicate name, or a page whose
                                                # header name and page-component objname differ (rename with the next two).
Project.rename_page(page: Page | int | str, name: str) -> list[str]   # header name + objname; ValueError if taken or not
                                                # allowed; returns warnings (code lines that still say the old name)
set_page_name(page: Page, name: str)            # module function: the same for a Page not in a project yet
copy_page(page: Page, name: str = None) -> Page # module function: an independent copy to hand to set_pages (duplicate)
Project.add_picture(i_data: bytes, is_data: bytes | None = None, reuse_free=False) -> int
                                                # appends; reuse_free=True takes the lowest free id if there is one,
                                                # reuse_free=N that one (ValueError if N isn't free)
Project.replace_picture(id: int, i_data: bytes, is_data: bytes | None = None)   # id and entry name stay
Project.remove_picture(id: int, keep_id=True) -> list[str]
                                                # keep_id: a stand-in takes its place (the last picture is really
                                                # removed, with stand-ins that end up last); nothing is rewritten.
                                                # keep_id=False: later pictures move down, pic*/picc* attributes above
                                                # id follow. Returns warnings: users of the removed id, and code naming
                                                # it (or, with keep_id=False, a later id)
Project.free_pictures() -> list[int]            # the ids stand-ins keep free
Project.compact_pictures() -> (moves, warnings) # drops the stand-ins; moves = [(old id, new id)]; attributes follow
Project.pictures() -> list[dict]                # {"id", "entry", "extension", "width", "height", "data",
                                                #  "file_name" (None if unknown), "free"}
Project.picture_format() -> str | None          # "raw" | "runs" | "discovery": what this display series stores
Project.add_font(zi_data: bytes) -> int
Project.remove_font(id: int) -> list[str]       # renumbers; fixes font attributes above id; returns warnings
Project.references(kind: str, id: int) -> list[str]   # "picture" or "font": who uses it ("main.b0.pic", "main.b0 codesup line 3")
                                                # i/is/zi data that isn't such an entry: HMIFormatError; unknown id: KeyError
                                                # also references("page", name): code lines that name that page
Project.id_map() -> list[dict]                  # pages in id order: {id, name, entry, components: [{id, name, type,
                                                # type_name, visual, placeholder}]}; id = position
Project.check() -> list[(where, line, message)] # the code checks of code.py (the pane's codeCheck.ts, same messages)
Project.size_problems() -> list[(where, message)]   # components Nextion Editor refuses to load: less than MIN_SIDE (2)
                                                # pixels wide or high. `where` is "page.component". `hmi check` prints
                                                # them; the server's save refuses a project that has any

# nextion_hmi/ids.py
diff(old, new) -> list[dict]                    # two id maps or Projects: [{page, component, from, to}], component None
                                                # for a page; from None = added, to None = removed (as idChanges above)
moved(changes) -> list[dict]                    # the entries where an existing id changed
c_enums(id_map, ..., pictures=None) -> str;  table(id_map) -> str   # what `hmi ids` prints
picture_map(project) -> list[dict]              # pictures in id order: {id, name (file name or None), entry, width,
                                                # height, free, hash (of the N.i entry)}
diff_pictures(old, new) -> list[dict]           # two picture maps or Projects, matched by content:
                                                # [{picture, from, to}] as diff; from == to with "replaced": True is
                                                # an id whose picture has other content now (nothing moved)
picture_table(pictures) -> str;  c_picture_enum(pictures) -> str;  diff_text(changes, new, new_pictures)

# nextion_hmi/resources.py
with_file_name(file_data, file_name) -> bytes   # a PNG gets a tEXt chunk holding the name; other files unchanged
file_name_of(file_data) -> str | None
FREE_FILE_NAME = "_free.png";  GENERATED_PREFIX = "_gen."

# nextion_hmi/firmware.py
read_firmware(root=None) -> dict                # FirmwareInfo (see "Firmware"), from a folder of C/C++ sources
parse_sources({file name: text}) -> dict        # the same, from text
compare(info, id_map, picture_map=None) -> list[dict]   # [{"at": {file, line}, "message"}]: what the firmware
                                                # expects and the project lacks (`hmi ids FILE --firmware`)
default_root() -> Path                          # NEXTION_FIRMWARE_SRC, else src/ of this repository

# nextion_hmi/blocks.py
markers(lines) -> list[(line, word, text)]      # the //@word lines of some code, //@+ lines joined on
page_blocks(page) -> list[dict]                 # the page's //@block NAME KIND {json}: {name, kind, data, error,
                                                # component, event, line}
project_markers(program) -> list[dict]          # //@theme {json} and the like in Program.s

# nextion_hmi/pictures.py
encode_picture(width, height, rgba: bytes | None, file_name: str, file_data: bytes,
               raw=False, transparent=True) -> tuple[bytes, bytes]   # (N.i, N.is)
                                                # rgba: straight alpha; None = decode a PNG file_data here (exactly the editor's result).
                                                # raw=True for Basic/Enhanced-series projects (see picture_info, SERIES_FORMAT);
                                                # transparent=False = the editor's "Transparent pixel not allowed".
decode_picture(i_data: bytes) -> tuple[int, int, bytes]   # width, height, RGBA; HMIFormatError for JPEG-coded
                                                # (quality < 100) and Discovery-series pictures
picture_info(i_data: bytes) -> dict             # {"width", "height", "format": "raw"|"runs"|"jpeg"|"discovery",
                                                #  "quality", "transparent", "alpha"}, without decoding
picture_jpeg(i_data: bytes) -> bytes            # the JPEG file inside a "jpeg" picture
quantise(width, height, rgba, raw=False, transparent=True) -> bytes   # what decode_picture(encode_picture(...)) returns
SERIES_FORMAT: dict[int, str]                   # main.HMI byte 0x0b (display series) -> "raw" | "runs" | "discovery"
free_picture(raw=False) -> tuple[bytes, bytes]  # (N.i, N.is) of the stand-in for a deleted picture: 1x1, "_free.png"
read_png(data) -> tuple[int, int, bytes]        # width, height, RGBA (no interlace);  write_png(width, height, rgba) -> bytes

# nextion_hmi/fonts.py
load_font(zi_data: bytes) -> Font               # raises HMIFormatError if unsupported
Font.atlas(code_points=None) -> tuple[bytes, dict]   # PNG bytes (white glyphs, alpha = coverage),
                                                # {codepoint: {x,y,w,h,advance,left}}. code_points: any iterable of
                                                # ints; default U+0020..U+024F (fonts.DEFAULT_ATLAS_RANGE). Glyphs the
                                                # font lacks or whose data is damaged are left out.
Font.height: int                                # line height; every glyph cell is this tall
Font.name, Font.encoding: str                   # encoding "utf-8", "ascii", "iso-8859-1", ...
Font.missing_advance: int                       # pen movement for a character without a glyph
Font.code_mask: int                             # glyph of a character = code point & code_mask
Font.code_points() -> list[int]
Font.layout(text, width, height, xcen=0, ycen=0, spax=0, spay=0, isbr=0) -> list[tuple[int, int, int]]
                                                # (code point, x, y) per glyph drawn, relative to the text area
Font.render(text, width, height, ...same) -> bytes   # width*height coverage, as Nextion Editor draws it
```

Every function that changes a project must leave a file that `nextion-compile` accepts; that is the acceptance test.

# Blocks and flow (planned, 2026-11-29)

The task brief is `dev/NEXT-SESSION-PROMPT.md`; read it first. This section is what the parallel work on it agrees on. Paths starting with `pane/` mean `~/projects/totalcontrol/src/editor/displayEditor/`.

## Decisions (current)

All of these held as built: the storage format (marker comments) and the art signatures are what the code uses.

- **Both ways of getting art are supported.** Converting an existing component wraps the user's own pictures (`art: "wrap"`): nothing is redrawn, the block only records what its parts are and what they mean. A block the user adds new is drawn by the editor (`art: "sheet"` composes it into the page's full-screen state pictures; `art: "own"` gives it pictures of its own).
- **A block is knowledge on top of ordinary components.** It is stored as comment lines in event code, so it lives in the `.HMI`, shows in the official editor as comments and costs nothing on the display. Page-level: `//@block NAME KIND {json}` lines at the top of the page's first event. Project-level (theme, shared layouts): `//@theme {json}` and the like in the startup script. A long line continues on following lines that start with `//@+ ` (keep every line at or under 200 characters). A block's NAME is the name of its main part.
- **Parts are named, not numbered.** A block refers to its components by name (`parts: { touch: "r0", label: "loop0" }`). Ids stay what they are: positions. Making, changing, regenerating, copying or deleting a block never moves an existing component id, page id or picture id and never renames a part. New parts append (or take a `_free<N>` slot only when the user asks). A part is renamed by one thing only, the user renaming its block (`renameBlock`; see "Block engine").
- **Detached, never overwritten.** If the components no longer match what the block would generate (changed in the official editor or by hand), the block is shown as detached with what differs; regenerating is the user's choice.
- **Generated code that is more than one line** sits between `//@gen NAME` and `//@/gen` (not `//@end`: that closes `//@shared`). Everything between is rewritten by the editor; everything outside is the user's.
- **Actions need no markers.** An action is a statement the editor recognises in event code (`page main`, `vis b0,0`, `t0.txt="x"`, `tm0.en=1`, `call name`, …) and writes back as that statement. Code it does not recognise is "custom code" and is left untouched. Event code is the source of truth.
- **Art is drawn in the browser and becomes pictures at save time.** The document holds block descriptions (with undo); the canvas previews blocks by drawing them directly. Saving first puts the generated pictures on the server (`POST /api/picture`, replacing the block's earlier ones by id, adding at the end otherwise), then writes their ids into the components, then saves the document. A generated picture is recognisable by its file name: `_gen.<what>.<hash>.png`.

## Who owns what

| Area | Files |
| --- | --- |
| Server and library | everything under `tools/nextion-hmi/` except `dev/NEXT-SESSION-PROMPT.md`; `pane/api.ts` |
| Block engine | `pane/blocks/*` except `pane/blocks/art/` |
| Block art | `pane/blocks/art/*` |
| Actions and flow | `pane/actions/*`, `pane/flow/*`, `pane/inspector/events.tsx` |
| Block UI (second phase) | the rest of the pane: `displayPane.tsx`, `displayCanvas.tsx`, `render.ts`, `canvas/`, `shell/`, `inspector/` (except `events.tsx`), `idmap/`, `assets/` |

Don't edit outside your area; if you need something there, say what in your report (or, for `CONTRACT.md`, add to your own subsection). Each area documents itself in a `README.md` in its folder for the Block UI work that follows.

## Firmware (server → pane) (current)

`GET /api/firmware` → `FirmwareInfo` as typed in `pane/api.ts` (`pages`, `touches`, `commands`, each with `file` and `line`). The server reads the controller's sources: by default `src/` of the repository it sits in, changed with `hmi-server --firmware DIR` or `NEXTION_FIRMWARE_SRC`. `status.firmware` says the endpoint exists; `available: false` (with empty lists) when there is nothing to read. Read only. It does not fail on sources that look different from today's: what it cannot parse it leaves out. The files are read again when they change, so the pane may ask whenever it shows the data.

- `pages`: entries of the enum of page ids (`enum NEXTION_PAGE`: the enum with PAGE in its name).
- `touches`: entries of the enums of component ids (`enum NEXTION_BUTTONS`: enums with BUTTON, COMPONENT or TOUCHES in the name, or ending in `_IDS` as `hmi ids --format c` writes them), each with the places that handle it (`case NAME:`, also `x == NAME`) and the page enum names it is limited to there (`pageNumber == MAIN_PAGE`, or an enclosing `case MAIN_PAGE:`). `handledAt: []` means the enum names the id but nothing reacts to it. `pages: []` means any page.
- `commands`: every `NEXTION_PRINT("…", args)` (and `NEXTION.printf`/`print` of a command, and what `NEXTION` is `#define`d as), with the format string, `kind` (`page` for `page …`, `set` for `name.attr=…`, else `other`), and for `set` the `target` name pattern and `attribute`.

Beyond what was planned (all optional in `pane/api.ts`): every `pages` and `touches` entry has `enum` (the enum's name), and every command has `values`: the numbers it can put after the `=` or after `page`, where they can be read off the call (`[3, 2]` for `"r%d.picc=%d", index, toggled ? 3 : 2`), else `[]`. A page-restricted touch is a heuristic: a `!=` or an `else` beside the comparison makes it "any page". The exact rules are the docstring of `nextion_hmi/firmware.py`.

The same data on the command line: `hmi firmware [DIR]`, and `hmi ids FILE --firmware [DIR]`, which lists what the firmware expects and the project doesn't have (`firmware.compare`): a page id with no page; a touch id that is no component, a free id or a component that can't be touched, on the pages the entry is limited to (else on every page the page enum names); a picture number in a `set` command (`values`) that is no picture or a free one; a `set` target that no page has a component for.

For the real project and sources today: 4 page ids, 26 touch ids (12 of them handled nowhere: `EDIT`, `COPY`, `PASTE`, `SETTINGS`, `P0`…`P7`), 9 commands, no mismatch. The firmware's `TAP_PAGE = 3` is the project's keyboard page `keybdA`.

## Stable picture ids (server) (current)

A picture's id is its position, and firmware and code use it as a literal (`r3.picc=3`). So:

- `POST /api/picture/delete {session, id, force?}` no longer moves later pictures down, and rewrites no attribute. It replaces the picture with a 1×1 transparent stand-in (`free: true` in the listing, `fileName` `_free.png`, `width` and `height` 1) unless it is the last one, which is really removed (together with stand-ins that end up last). `status.stablePictureIds` says so. The refusal while the picture is in use (`409`, "… is still used by: …", `force`) is as before. Deleting an id that is already free is a `400`. `warnings` in the answer name what still says the deleted id: attributes ("main.b0.pic still says 2, which is now a free id") and code lines.
- `POST /api/picture` with `id: null` appends; with `"reuseFree": true` it takes the lowest free id instead (and appends if none is free). A free id can also be filled by replacing it (`id: N`).
- The listing gains `free` (always) and `fileName` (when known). The project file has no place for a picture's name, so the server stores it inside the picture's source file: a PNG gets a `tEXt` chunk (`hmi-file-name`); a save in Nextion Editor keeps it. Pictures imported in Nextion Editor, and JPEG, BMP and GIF files, have no `fileName`. `GET /api/picture` returns the PNG with that chunk in it.
- `POST /api/picture/compact {session, allowIdChanges?}` takes the free ids out, which moves the pictures after them: refused with `409` and `{error, idChanges: [{picture, from, to}]}` (`picture` is the file name, or the size as "480x272") unless `allowIdChanges`. The answer is `{project, idChanges, warnings}`; attributes follow the pictures, code is not rewritten and is listed in `warnings`. With nothing free it changes nothing. This is the only server call that renumbers pictures.
- `hmi ids` and its `--diff` and `--format c` cover pictures (and the pane's Ids view does, in the second phase). `--diff` matches pictures by content: the same picture at another id is `CHANGED` (exit status 1); other content at the same id is `replaced`, which moves nothing.
- A picture attribute may keep pointing at a free id, or past the last picture: both compile (0 errors; checked on a copy of the real project with picture 2 deleted while page backgrounds, crops and code still name it, and with the last picture removed while crops and code still name it). On the display that component shows one transparent pixel, or whatever the display does with a picture that isn't there (not tried).

What the pane makes of it is under "Assets view (pane)" and "Ids view (pane)" below.

## Assets view (pane) (current)

`pane/assets/AssetsManager.tsx`, mounted by `pane/shell/assetsView.tsx` with the props it always had (`project`, `doc`, `status`, `dirty`, `onProjectChanged`, `onShowComponent`). It reads `status.stablePictureIds`; with it:

- **Deleting a picture keeps every other id**, and the view says so: the dialog (`DeleteDialog.tsx`, `keepsIds`) says "Every other picture keeps its id", lists what still names the deleted id (attributes, code lines, and the firmware lines that send that number), and its button is "Delete picture N". Nothing is said to move or to be renumbered. It is offered with unsaved edits too, since the pages don't change (`renumbered: false`). The refusal while the picture is in use, and `force`, are as before.
- **A free id is shown as a free slot** ("Free id N"), not as a 1×1 picture, with who still names it and "Put a picture here", which replaces that id (`putPicture` with `id: N`). The heading counts pictures and free ids apart.
- **Adding appends.** While an id is free, a tick box "New pictures take free ids" makes the next added or dropped picture take the lowest free id (`reuseFree: true`); it is off unless the user turns it on (remembered in `localStorage["displayEditor.assets.reuseFree"]`).
- **"Close the gaps…"** (only while an id is free) is the one way to `compactPictures`. `CompactDialog.tsx` first asks the server without `allowIdChanges`; the `409` carries the list of what would move, which the dialog shows with: the attributes that follow by themselves, the attributes that still name a free id, the code lines that name a moving or free id (not rewritten), the firmware lines whose `values` hold one (`firmwarePictureUses` in `usage.ts`, from `GET /api/firmware`; not rewritten), and the generated pictures that blocks remember by id, which follow. The request is sent again with `allowIdChanges: true` only after the user ticks "Change the ids" and presses "Close the gaps and change ids". It needs a document without unsaved edits and answers `renumbered: true` and `moves` (the server's `idChanges`). **What blocks remember follows**: the server does not read comment lines or rewrite code, so the holder of the document (`displayPane.tsx`) applies `renumberPictures(doc, moves, gone)` (`pane/blocks/renumber.ts`) right after: `//@page` and `//@block` ids and the picture numbers inside `//@gen` regions are rewritten, as an edit for the user to save; the next save then draws nothing again.
- **Pictures the editor drew** (`fileName` starting `_gen.`) carry a "drawn by the editor" mark and say what they are, from the block engine's records where a block still remembers the id (`readPageBlocks`: a page's `sheets`, a drawn block's `pictures`), else from the file name (`generated.ts`): "the lit sheet of page main", "the pressed look of the block save on page main", or "no block uses it now". Replacing one by hand asks first, and deleting one says so in the delete dialog: a block that still uses the picture draws it again at the next save (as a new picture if the user's file took the id; back into the same id if it was left free).
- **"Make a font"** beside "Add font" opens `FontGenerator` (`pane/fonts/generate`) in a dialog; its `onAdd` is `addFont(session, fileName, base64)`, then `invalidateFonts` and `onProjectChanged` as for an added `.zi`.

Without `stablePictureIds` (an older server) pictures are treated as fonts are: the dialog lists the ids that move down and the attributes that are renumbered, the button says "Delete and change ids", there are no free slots and no compaction.

`AssetChange.action` gained `"compacted"` and, for it, `moves?: PictureIdChange[]`; nothing else in the props changed.

## Ids view (pane) (current)

`pane/idmap/IdMap.tsx`. Props beyond the ones it had (`pages`, `opened`, `projectName`, `onShowComponent`, `onShowPage`), all optional:

```ts
project?: DisplayProject        // lists the pictures with their ids (free ids too) and puts them into the export
firmware?: FirmwareInfo | null  // left out: the view asks the server itself (flow/useFirmware); null: there is none
interfaceText?: (pageIndex: number, componentIndex: number) => string | undefined
                                // a block's words for a component ("lights up when the firmware sends r3.picc=3"),
                                // shown under the component's name
```

`displayPane.tsx` passes `project={project}`; `interfaceText` is for the block UI to pass (`interfaceByComponent` gives the lines by component name).

- **The firmware beside each id** (`pane/idmap/firmware.ts`, `firmwareFacts`, pure): a page's header carries the firmware's name for its id (`MAIN_PAGE`); a component's row carries the enum name of its id where it reports a touch (green: a `case` acts on it; dimmer green: it does, but only for touches from other pages; grey: only named), "no name" where it reports a touch the firmware has no entry for, "not reported" where the firmware acts on an id whose component is silent, and `.attribute` for each attribute a firmware command sets on it (`r%d.picc=%d` gives `.picc` on `r0`…`r8`). A picture's row says which command sends its number.
- **Mismatches**, listed above the tables. "The project lacks" (amber) are exactly what `hmi ids FILE --firmware` prints (`firmware.compare`), in the same words: a page enum entry with no page; a touch enum entry whose id is no component, a free id, or a timer or variable, on the pages the entry is used for; a picture number in a command that is no picture or a free id; a command whose target no page has. The pane adds one of its own to that group: a touch the firmware acts on whose component does not report. "To look at" (grey) is the project's side, which the command line does not look at: a component that reports a touch under an id the firmware has no name for, and a command whose name pattern fits components on some of the pages that report touches but not on all of them.
- For the real project and today's sources: no "lacks", two "to look at": `q13 (id 16) reports its touch on main, performance and performance2, but the firmware has no name for id 16`, and `r%d.picc=%d: r0 to r8 are on main only; performance and performance2 have no component called r%d` (`rack.cpp:8`).
- **The C export is the text `hmi ids FILE --format c` prints**, line for line after the first comment line, `enum NEXTION_PICTURE` included (`cEnums` in `pane/idmap/ids.ts` and `c_enums` in `nextion_hmi/ids.py`; `dev/pane-tests/flow/ids.test.ts` compares the two on every sample, with and without timers and variables). Change them together. The pane has one option the command lacks: only components that report touches.
- Picture ids are not compared with the ids at open time (`opened` holds pages and components only).

## Block art (`pane/blocks/art/index.ts` exports) (current)

Types are in `pane/blocks/art/types.ts`. All drawing works on a 2D canvas context (`CanvasRenderingContext2D` or the offscreen one).

```ts
export const DEFAULT_THEME: Theme;
export function defaultLook(kind: BlockKind, theme: Theme): BlockLook;
/** The states this kind is drawn in, "normal" first. */
export function statesOf(kind: BlockKind): BlockState[];
/** Which kinds can be drawn today. */
export const DRAWABLE_KINDS: BlockKind[];
/** Draw one block with its top left corner at x, y. Never draws outside its width and height. */
export function drawBlock(ctx: Ctx2D, request: ArtRequest, x: number, y: number): void;
/** The page behind the blocks. */
export function drawBackdrop(ctx: Ctx2D, theme: Theme, width: number, height: number): void;
/** Where a live label goes; null if this look has no label. Works for `labelLive` false too. */
export function labelBox(request: ArtRequest): LabelBox | null;
/** What the display will show: RGB565, optionally dithered. Same size, alpha kept. */
export function quantise565(image: ImageData, dither: boolean): ImageData;
/** A PNG of the pixels; the same pixels always give the same bytes. */
export function encodePng(image: ImageData): Promise<Uint8Array>;
/** A short stable hash of everything that decides a drawing, for `_gen.<what>.<hash>.png`. */
export function artHash(value: unknown): string;
/** What the inspector offers for a look and for the theme: label, control, choices, default. */
export function lookFields(kind: BlockKind): LookField[];
export const THEME_FIELDS: LookField[];
export const ICON_NAMES: string[];
```

## Block engine (`pane/blocks/`) (current)

The model, every function and what the UI does at save time are in `pane/blocks/README.md`. What other areas rely on:

- **Storage, as decided above and checked in the official editor** (1.68.2, headless): marker lines at the top of a page's first event and in the startup script come back byte for byte after the editor opened the project and saved it, also when the editor rewrote that event and `Program.s` from its own text boxes, with 200-character lines full of JSON punctuation (`"`, `\`, `//`, `{}`, `;`, `=`). A project with and without the lines compiles to the same `.tft` (same SHA-1). The editor trims every line at both ends, so no marker line ends in a space and no continuation starts with one; it keeps longer lines too (529 characters tried), the 200 is our own limit. The JSON is ASCII only.
- **Marker lines beyond the two named in the decisions**: `//@page {json}` (page level: the ids of the page's generated sheets, the user's own pictures drawn under them, the page's blink) and `//@layout NAME {json}` (startup script: pages that keep the same components at the same ids). A repeater is one `//@block` line whose NAME is a pattern with `%d` (`//@block loop%d tile {…,"repeat":{"count":8}}`), the way the firmware writes it.
- **Generated code is always between `//@gen NAME` and `//@/gen`**, single lines included, because the picture ids in it are rewritten at save time. NAME is the block's name (the copy's, for a repeater: `loop3`), `NAME.end` for a second region at the bottom of an event (the closing brace of a long press), and `blink` in a blink timer. Adopted code is never wrapped: `edit.picc=3` in the real project stays as it is and is recognised by what it says.
- **A long press wraps the short press**: the release event holds `//@gen NAME` … `if(TIMER.en==1)` `{` … `//@/gen`, then the user's (or the action layer's) statements, then `//@gen NAME.end` `}` `//@/gen`. A statement added after the `.end` region runs after a long press too. The long press itself is whatever follows the generated region in the timer's event.
- **The art code is handed in**, never imported by the engine: `BlockContext.art` takes `statesOf`, `defaultLook`, `labelBox`, `artHash` and, when present, `labelBoxes` and `partBoxes`. `pane/blocks/browser.ts` joins the engine to the real art code and to `putPicture`.
- **Generated pictures**: `_gen.<page>.sheet.<normal|lit>.<hash>.png` and `_gen.<page>.<block>.<state>.<hash>.png` (`%d` in a block name is written `N`). The engine needs `Picture.fileName` to know them again: a picture is replaced only at an id the block remembers and only if it is the block's own by its name (the part before the hash), or a free id, or a generated picture under a name no block or page of the document has now (a renamed page or block), or the listing has no `fileName` for it at all (a server that doesn't say). Another page's or block's generated picture is never replaced, whatever a marker remembers, and nothing is replaced twice. A block without a usable remembered id takes back a picture that carries its name and that nothing shows any more; everything else is appended with `id: null`. It never asks for `reuseFree` and never deletes: unused generated pictures are only listed (`PicturePlan.unused`).
- **Renaming, copying, and the page record** (`pane/blocks/rename.ts`, `clipboard.ts`, `renumber.ts`; all in `pane/blocks/README.md`): `renameBlock` renames a block's parts with every reference in code, its markers and regions, on every page that shares them through a layout, without moving an id; `toRepeater` / `toSingle` turn a single drawn block into a repeater of one and back (`repeat.start` keeps `btn3` being `btn3`); `clipOf` / `pasteClip` copy blocks as blocks, also across pages; a page forgets `sheets` and `backdrop` with its last block on the sheets (no `//@page` line is left behind, and `settleRecords` clears older leftovers at the next save).
- **Drawing order, and what the firmware reaches a block by** (added after the first project built with the pane; `pane/blocks/README.md`, "The rules it lives under" and "Drawing order"): the display draws components in id order and gives a touch to the topmost, so a block's parts are kept bottom up (art, texts, touch area). Components that were never saved (`key: null`) are rearranged freely for that, and `idViolations` does not hold them to their place; "existing" in the rules above means saved. A change that would report a saved block's touch under another id, give its text or state another name, or move a saved component throws `BlockConsent` and changes nothing until it is run again with `ctx.allowMoves` (the pane asks). `checkBlock` reports a part that is covered by one that should lie under it as a difference (`what: "order"`).
- **More of the model**: `BlockSpec.fonts` (a font per live text that differs from `font`), `repeat.texts` / `textPattern` / `textStart` / `textOf` (a text of its own per copy), `KindTraits.defaultReport` (a settings row and a field report nothing unless told to; both are touch targets now). A live text's font is chosen when the text is made (`pickFont(fonts, { size, h })`) and kept: the plan asks for the font the component has unless the block names one.
- **What the compiler and the editor taught the translation**: two components with exactly the same box give "Warning:Component overlap" (any other overlap gives none), so a hotspot over a block's art is one pixel larger all round; the official editor refuses to open a project that holds a component less than 2 pixels wide or high ("Width can not be less than 2"; the server's save refuses it with `400` too, and `hmi check` reports it), so no part smaller than 4 by 4 is ever made, and the pane's canvas and inspector stop at 2 by 2 for any component.

## Flow view

`pane/flow/FlowView.tsx` exports `FlowView` with the props typed there (`FlowViewProps`); `displayPane.tsx` already mounts it as the view `"flow"`. The props may grow; say so in the report.

As built (details in `pane/flow/README.md` and `pane/actions/README.md`):

- `FlowViewProps` gained a second optional prop, `drawn?: DisplayPage[]`: the pages as they are to be drawn (the block UI's twins), so that blocks show on the map before a save. `displayPane.tsx` passes it with the images that hold their art.
- `FlowViewProps` gained one optional prop, `firmware?: FirmwareInfo | null`. Left out, the view asks the server itself (`GET /api/status`, then `GET /api/firmware` only when `status.firmware` is true) and works without an answer. `displayPane.tsx` needs no change.
- `EventList` (`pane/inspector/events.tsx`) gained one optional prop, `onAttributeChange?: (values: Record<string, number>) => void`, which lets the row "Tell the firmware" turn the component's `sendkey` bit off. Without it the row only says where to change it.
- The view uses of `FirmwareInfo` only what `pane/api.ts` types: `available`, `root`, `pages[].{name,value,at}`, `touches[].{name,value,at,handledAt,pages}`, `commands[].{at,format,kind,target,attribute,args}`. Extra fields are ignored. A `page` command whose format holds a `%` counts as "can open any page the firmware has a name for" (all pages when it names none).
- Actions respect the block engine's regions: lines between `//@gen NAME` and `//@/gen` are shown as written by the block and are never changed, removed or inserted into by `pane/actions`.
- **A statement appended to an event goes before a trailing `//@gen NAME.end` … `//@/gen`**, the region that closes the brace of a long press, not after it: what follows that region would run after a long press too. So an added action, and a link made in the flow view, land in the short press. Statements between the block's two regions are read as always running (their `if` is the block's, not a condition of the user's) and carry `within: NAME` (`Standing` in `pane/actions/model.ts`), so a second link retargets the first instead of adding a line. A trailing region that is not a `.end` one is appended after, as before.
- **`//@page`, `//@layout`, `//@block`, `//@theme` and `//@+` lines are marker comments** (`MARKER_LINE` in `pane/actions/parse.ts`): never an item, never inside a row of custom code (a marker ends the row), never removed or replaced by an action edit, and never parted from their `//@+` continuations by an insert.
- A link made in the flow view is the statement `page NAME` at the end of the control's touch release event (`linkToPage`); removing the link removes that line.
- Node positions are kept in the browser only: `localStorage["displayEditor.flow.positions.<project name>"]`.
- Tests: `dev/pane-tests/flow/run.sh` (Node) and `dev/pane-tests/flow/pane.sh` (headless Chrome; it puts `flowPreviewTmp.html` and `src/flowPreviewTmp.tsx` into the web app while it runs and removes them).

## Block UI (`pane/blocks/ui/`) (current)

The views on top of the engine; `pane/blocks/ui/README.md` has the details. What other areas rely on or should know:

- **The save**: `pane/shell/useBuild.tsx` calls `materialiseOnServer` before `saveProject` and saves the document it returns; `propagateLayouts` runs in the reducer beside `propagateShared`. `useBuild` takes a fifth argument, a ref to `{ picture(id) }` (the pane's decoded pictures), and answers `saveStage` (`"art"` while the blocks are drawn).
- **`applyDoc(doc, key?, place?)`** (`useDisplayEditor.ts`): calls with the same `key` share an undo step until `endEdit`; `place` sets the selection. Two new views: `"theme"` and `"layouts"`.
- **`PictureImages` holds canvases too** (`pane/render.ts`: `PictureSource = HTMLImageElement | HTMLCanvasElement`). The art of blocks that has not been saved yet is drawn on canvases under made-up picture ids from 40000 up; they never reach the document or the server. The project's pictures are loaded with `crossOrigin = "anonymous"`, so the server must keep answering `GET /api/picture` with its CORS header.
- **A block is picked as one thing on the canvas** (`DisplayCanvas`: `unitOf`, `unitLabel`, `onOpenUnit`, `shown`); rect changes go through `placeParts`. The selection in the reducer is still component indexes.
- **Typing on the canvas**: `DisplayCanvas` takes `onTextCommit(index, text)` and `textOf(index)`; `canvas/textTarget.ts` has `TextTarget` and `componentText`.
- **No component under 2 by 2** from the canvas or the inspector (`MIN_SIZE` in `canvas/geometry.ts`).
- **An engine change**: a block made of pieces gets a text component only for texts that are live (`labelLive`, `detailLive`, a header field without a fixed value). Before, every text area the art names got one, so a header's fixed title was drawn twice. The stand-in art of `dev/pane-tests/blocks/harness.ts` now gives a stepper a live value by default, as the real art does.
- **Copy, cut, paste and duplicate carry blocks**, a block is renamed in the inspector's title and in the layers list (the firmware's lines that send the old name are shown first), a single drawn block can be given copies and made single again (`pane/blocks/ui/useBlockNaming.tsx`, `pane/blocks/clipboard.ts`). `Layers` gained `onRenameBlock` and `blockNameProblem`, `BlockInspector` gained `naming`, `InlineName` gained `maxLength`; all optional.
- **`//@theme`** is written by the theme view only, when a theme other than the project's is chosen or a field changes; adding a block writes none (blocks are drawn with the built-in theme until one is recorded).
- **After the first real project** (`pane/blocks/ui/README.md`): `BlockInspector` gained `onFontAdded(project)` (a font made from the font row; `displayPane.tsx` passes `build.resourcesChanged`); `useBuild`'s `changes` is `describeChanges` plus `blockChanges` (`pane/blocks/changes.ts`); `FontGenerator`'s `initial` gained `match`; `ACTION_CHOICES` entries may carry `id` and `make`; the Actions/Code choice of an event is per component and no longer in `localStorage`; `Edges` gained `quiet`, and the flow view's legend switches kinds of line off (`localStorage["displayEditor.flowHiddenLines"]`).
- **`src/components/ui/dialog.tsx` is the pane's** (only the pane imports it). `DialogContent` keeps Esc from reaching Radix while a select's list is open inside the dialog and closes the list instead, and makes sure the page takes the mouse again when a dialog goes: `@radix-ui/react-select` brings its own copy of Radix's layer code (`react-dismissable-layer` 1.1.6 beside 1.2.1), so without this one Esc closed list and dialog together and left `pointer-events: none` on the body. Any dialog of the pane that holds a `Select` is covered; native `<select>`s (New project, Device settings) and popovers were never affected.
- Tests: `dev/pane-tests/blockui/run.sh` (needs `NEXTION_COMPILE_HOME`).
- **Every test under `dev/pane-tests/` that needs "the real project" reads a frozen copy**, `~/.local/share/nextion-hmi-dev/samples/total-20261129.HMI` (the server's backup of 2026-11-29 11:49; `$HMI_REAL` names another), never `~/Documents/TotalTotalController.HMI`, which the user edits.

## New project and device settings (current)

`status.newProject` says the three calls below exist. The facts behind them (which bytes hold what, what Nextion Editor's own dialog does) are in the docstring of `nextion_hmi/device.py`; the table of models comes from the editor (`dev/harvest_models.py` → `catalog_data/models.json`).

```
GET  /api/models -> ModelCatalog
POST /api/new    {name, model, direction?, encoding?, starterFont?} -> Project     // as /api/open answers
POST /api/device {session, model?, direction?, encoding?, preview?} -> DeviceAnswer
```

```ts
type ModelCatalog  = { editor,                              // "1.68.2": where the table was read
                       series: [{ code, name, note, models: DisplayModel[] }],     // the editor's order
                       directions: [0, 90, 180, 270],
                       encodings: [{ name, code, exact, note }],
                       defaults: { direction: 0, encoding: "iso-8859-1" },
                       starterFont: { name, height, encoding } | null }
type DisplayModel  = { name, id, series, seriesCode, inch, width, height, flash, ram, frequency }
type DeviceAnswer  = { device: DeviceSettings, changes: string[], warnings: string[], project?: Project }
type DeviceSettings = { model: DisplayModel | null, modelId, series, direction, encoding, width, height }
```

- **Models**: `name` is the part number (`NX4827P043_011`), `inch` the diagonal as the editor words it (`"4.3"`), `width` and `height` the resolution at direction 0, `ram` in bytes. `series[].note` is one line on what the series is (ours, not the editor's).
- **Encodings**: the editor's 24, by its names. `exact` is true for the two in which the pane's text handling is right (`ascii`, `iso-8859-1`: one byte per character, and the pane keeps text as Latin-1). For the others `note` says what typing in the pane does: only ASCII is safe. The editor's own default for a new project is `iso-8859-1`. The editor has no default direction (it asks); `defaults.direction` is 0.
- **`POST /api/new`** makes the project the editor's File > New makes (one empty page `page0` of the screen's size, the editor's default startup script; byte for byte the editor's file for the same choices) and opens it as a session. `name` becomes the session's file name. `starterFont: true` adds the small ASCII font the editor brings with its keyboard pages, which the editor's own new project does not have; without a font no text compiles. `model` is a part number; a bad model, direction or encoding is a `400`. `GET /api/file?session=S` then hands out the file. A new project has no macro entry, so `macros` is `null`, as for projects from editors before 1.68.2.
- **`POST /api/device`** changes what is given and leaves the rest. It changes the working copy at once and outside the document's undo, like the picture calls; the answer's `project` replaces the pane's document. `changes` are sentences on what was done (the model, the direction and the fonts stored again for it, the new screen size, the encoding and the lines of code rewritten), `warnings` sentences on what is left to the user (components off or over the edge of the new screen, keyboard pages to add again, characters the new encoding lacks, text in attributes and macros that is not converted, a series change that converts nothing). With `preview: true` nothing changes: the answer says what would, and has no `project`. With no setting given it only reads `device`. Nothing is written, and the version stays, when the settings asked for are the ones the project has.
- A change of model or direction sets every page's own size (`w`, `h` of its first component) to the new screen and moves no component. The pane takes `width` and `height` from the project as before.

Library (`nextion_hmi/device.py`, `nextion_hmi/newproject.py`, and two methods of `Project`):

```python
device.series() -> list[dict];  device.models() -> list[dict]     # as in ModelCatalog
device.find_model(name_or_id) -> dict            # "NX4827P043" is enough; KeyError names the near misses
device.encodings() -> list[dict]                 # {"name", "code", "codec", "bytes"}
device.screen_size(model, direction) -> (width, height)
device.rotate_font(zi_data, direction) -> bytes  # a font as the editor stores it for a turned display
device.upright_font(zi_data) -> bytes            # ... and back to the form fonts.py decodes
newproject.new_project(model, direction=0, encoding=None, starter_font=False,
                       ignore_pictures=False, ignore_libraries=False) -> Project
Project.device() -> dict                         # DeviceSettings, plus "seriesCode" and "encodingCode"
Project.set_device(model=None, direction=None, encoding=None, apply=True)
                                                 # -> {"changes", "warnings", "device"}; apply=False: a preview
```

In the pane (`pane/shell/newProject/`): `<ProjectSetup editor build status />` is mounted once in `displayPane.tsx`; `requestNewProject()` and `requestDeviceSettings()` open its two dialogs from anywhere (the empty state, the project menu, `setupCommands` for the command palette). "Create" asks where to save with `showSaveFilePicker` (`pickNewProjectFile` in `projectFile.ts`), writes the bytes of `GET /api/file` there and opens the file through `build.load`, so the pane ends up with a writable handle exactly as after opening a file; without that picker the file is downloaded. The session `POST /api/new` made is left behind (the open makes its own). Device settings are only applied while the document has no unsaved edits, and then go through `build.resourcesChanged(project, { renumbered: true })`: the server's project becomes the document and the undo history is let go. Against a server without `status.newProject` both actions show how to restart it.

Not covered: the dialog's "Open Password", and for an existing project "One-time update of TFT files", "Memory file storage size", "Enable description pointer memory settings" and the two "Ignore ... resources" boxes (their bytes are in `project.py`; `new_project` takes the two the editor enables for a new project). Fonts in a turned project are stored turned; `fonts.load_font` turns them upright first (`device.upright_font`), so `GET /api/font` and the pane's text drawing need not know. Pictures in a turned project are stored turned once Nextion Editor has opened it, and `pictures.py` does not read that coding (`picture_info` raises for them); the pane draws pictures from their source files and is not affected.

Tests: `tests/test_newproject.py`, `tests/test_device.py`; with the editor `dev/pane-tests/newproject/compile.py` (new projects and device changes, compiled) and in the pane `dev/pane-tests/newproject/pane.sh` (both need `NEXTION_COMPILE_HOME`).
