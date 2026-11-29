# Working on nextion-hmi

Notes for whoever extends this tool: what exists, how to experiment safely, and the techniques that worked. Read `../README.md` first for what the tool does.

## The pieces

| Where | What |
|---|---|
| `../nextion_hmi/` | Python library: container, pages, checksums, project settings, code checks, catalog, pictures, fonts, ids, the firmware reader, block markers. Standard library only. |
| `../nextion_hmi/catalog_data/` | The editor's defaults for new components and pages, harvested from the editor (see "The catalog" below). |
| `../hmi`, `../nextion-compile`, `../hmi-server` | Command line, headless compile, local server for the web pane. |
| `../compile/NxHook.cs` | Agent loaded into Nextion Editor (C# 3, .NET 2.0 runtime, built by the Wine prefix's .NET 3.5 `csc`). |
| `nxed` (this folder) | Start a headless editor on a scratch file and send the agent commands. |
| `harvest_catalog.py` (this folder) | Rebuilds `catalog_data/` by driving the editor. |
| `harvest_models.py` (this folder) | Rebuilds `catalog_data/models.json`, `catalog_data/new/` and `catalog_data/encodings.json` by driving the editor's New and Device dialogs. |
| `cdp.mjs` (this folder) | Tiny headless-Chrome driver for testing the web pane (Node ≥ 22, no packages). |
| `pane-tests/` (this folder) | Tests of the web pane, per area: Node tests of its pure code and browser tests through `cdp.mjs`. See "Testing the web pane without a screen". |
| `CONTRACT.md` (this folder) | The server API and the library functions it relies on. |
| `~/projects/totalcontrol/src/editor/displayEditor/` | The web pane (React, TypeScript, Tailwind, shadcn-style components). |
| `~/.local/share/nextion-hmi-dev/` | Read-only samples (`samples/*.HMI`), the instruction-set text (`docs/`), Nextion2Text for reference (`ref/`), and `scratch/` for throwaway files. `samples/total-20261129.HMI` is the frozen copy of the real project that the tests under `pane-tests/` read as "the real project" (never the user's own file, which changes). `samples/firmware-20261129/` is the firmware source of the same day (`git archive fa2ea4d src`): the test scripts that start a server export `NEXTION_FIRMWARE_SRC` to it, so the tests don't change when the firmware does. |

## Rules

- **Never write to the user's project files.** Nothing under `~/Documents`, `~/Downloads` or `~/Desktop`. Copy a sample from `~/.local/share/nextion-hmi-dev/samples/` into a scratch folder and work there. The samples are read-only on purpose.
- **Never upload to the display.** Don't run `scripts/nextion_upload.py`, don't call `/api/upload`, don't click Upload in a test. To test upload plumbing, substitute a fake uploader script.
- **Never commit**, in either repository. Don't `git stash`, `checkout` or `reset` either: both repositories hold uncommitted work.
- **Leave the user's own Wine alone**: `~/.wine` and `~/.wine-nextion` (their Nextion Editor may be running there). Never `pkill wine` or `killall`; stop only your own prefix with `nxed stop`.
- **Use your own environment when working concurrently.** Set `NEXTION_COMPILE_HOME` (editor environment), `NEXTION_HMI_HOME` (server data) and your own ports for `hmi-server --port` and `vite --port`. Never kill processes by name; kill the PIDs you started.
- **Every `hmi-server` starts the headless editor when a project is opened in it** (`nextion-compile --warm`, in the environment `NEXTION_COMPILE_HOME` names). Without that variable the environment is the user's own, `~/.local/share/nextion-compile`. So export `NEXTION_COMPILE_HOME` before starting any server or test script, and start a server that will never compile with `NEXTION_HMI_WARM=0` (`pane-tests/flow/run.sh` does).
- **Don't run a package manager** in the web app; the packages that may be used are already installed (see `package.json`). If one is missing, say so in your report.
- **Don't decompile, dump or decrypt the editor.** Formats are learned from files and from what the editor does through its own user interface. This has been enough for everything so far.
- Standard library only in Python. No new files in the repositories for notes or plans; use the scratch folder.
- In the web app, `src/lib/firmwareUpdater.ts` has type errors that are not ours; ignore them (`npx tsc -b 2>&1 | grep -v firmwareUpdater`). Don't touch files outside `src/editor/displayEditor/` unless your task says so.

## The editor as an oracle

Nextion Editor is the reference for every format question. `nxed` runs it with no window and lets you act through its own UI objects:

```sh
export NEXTION_COMPILE_HOME=~/.local/share/nextion-compile-mine   # your own; first start sets it up (~1 min)
cp ~/.local/share/nextion-hmi-dev/samples/total.HMI /somewhere/scratch/t.HMI && chmod 644 /somewhere/scratch/t.HMI
dev/nxed start /somewhere/scratch/t.HMI
dev/nxed ask dump > tree.txt            # every control and toolbar/menu item, with Name, Text, bounds
dev/nxed ask "click main/tsave"         # Save
dev/nxed stop
```

The pattern that solved the checksums, the macro format, the picture encoding and the catalog: make the editor save something you chose, read the file back with the library, compare. Each save takes under a second, so dozens of controlled samples are cheap. For checksums, differences between same-length samples revealed linearity and then the polynomial; `../nextion_hmi/checksum.py` describes the result.

`../nextion-compile IN.HMI OUT.tft` is the acceptance test for any file the library writes: the editor must open it and compile it. It takes about 20 s when it has to start the editor and 3 to 5 s when the editor is still running from the compile before (it stays for 30 minutes; `../nextion-compile --stop` closes it), and honours `NEXTION_COMPILE_HOME`. With `NEXTION_COMPILE_HOME` set, `nxed` and `nextion-compile` use the same environment, and starting one stops the other's editor: run them one after the other. (Without it each has its own.)

For a question about the language ("does the compiler reject this?"), put one construct into an event with `hmi set FILE -o CASE.HMI main.edit.codesup=@case.txt` (or into a macro with `macro.NAME=@case.txt`) and compile: one construct per compile, so the verdict is unambiguous, and always the nearest valid form too. Every rule in `../nextion_hmi/code.py` was settled that way.

### Agent commands

`dev/nxed ask COMMAND` sends one command to the agent. The full list, with the exact argument forms, is the comment at the top of `../compile/NxHook.cs`; in short:

| | |
|---|---|
| `forms`, `close [FORM]` | open forms; close one |
| `dialogs`, `press BUTTON`, `dialogfile TEXT` | system dialogs: list them, press a button, type a file name into an Open/Save dialog and press its default button |
| `dump [filter]`, `kids PATH` | the tree of controls and items; one control's children as `#0`, `#1`, ... |
| `text PATH`, `get PATH [EXPR]`, `members PATH [filter]` | a Text; any public property or field (collections are listed item by item); what public members there are (`+` in front of the filter includes the framework's own) |
| `grid PATH` | the rows of a DataGridView |
| `shot FILE[\|FORM]`, `shotc FILE\|PATH`, `saveimg FILE\|PATH\|EXPR` | render a form or one control to a PNG; save an Image held by a public property or field |
| `click PATH`, `clickn PATH N` | raise a click; click the N-th innermost item of a container whose items have no Name |
| `set PATH EXPR VALUE`, `call PATH METHOD [ARG\|ARG...]` | set a public property or field; call a public method |
| `mouse PATH ACTION X Y`, `key PATH VK`, `post PATH MSG W L` | post mouse, key or any window messages to a control |
| `cell PATH ROW COL VALUE`, `cellclick PATH ROW COL`, `combo PATH INDEX` | type into a grid cell; click one; pick a combo box item as the mouse does |

- `PATH` is a Name (or failing that a Text), optionally nested: `main/tsave`, `comcodeadmin1/bar1/buttonItem1`. A step `#N` is the N-th child control (from `kids`), for controls without a Name. `PATH@EXPR` continues through public members: `TFTEDIT0@allobjedits[3]`. `EXPR` is a dotted chain with optional indexes: `Items.Count`, `Rows[2].Cells[1].Value`.
- File arguments are Windows paths as the editor sees them: `Z:` + the macOS path with backslashes.
- A command that opens a modal dialog answers `PENDING (UI thread still busy ...)`: that is normal; go on with `forms`, `dialogs`, `dialogfile` or a click in the new form.
- Screenshots of another process's window and the accessibility bridge do not work under Wine; `shot`, `shotc` and `saveimg` (rendered inside the editor) do.
- The agent uses only public members (by reflection) and posted window messages, plus the framework's own "raise Click" for plain controls. Keep it that way: it is what "we don't call the editor's internals" rests on. Many controls are custom-drawn (toolbox, lists); `members` shows what they offer, and `mouse` reaches what has no public method.
- After changing `NxHook.cs`, every editor environment rebuilds itself on its next start (the source's hash is part of the setup stamp). It must build with `csc` 3.5 referencing only `System.Windows.Forms` and `System.Drawing`: C# 3 (no `dynamic`, no optional arguments) and no LINQ, since `System.Core` isn't referenced. A build error is printed by `nxed start` / `nextion-compile`.

### The editor's UI, by control name

Found with `dump`, `kids` and `members` on editor 1.68.2. Names are control or item `Name`s.

- **Main window**: form `main`. Toolbar: `tsave` (Save, enabled only when something changed), `tbianyi` (Compile); compile output in `main/textbianyi`. `main/buttonItem31` opens the Device dialog. The File menu item with the text `TFT file output` opens form `output`, whose `buttonX2` writes the `.tft` and closes the form. File > Open is `main/bar5/buttonItem1/buttonItem8`; it opens a system Open dialog (answer it with `dialogfile`), and a project opened that way replaces the current one without a prompt. Both items open something modal, so `click` answers PENDING after 3 s; `clickasync` returns at once. Closing the main form (`close main`) exits the editor without prompts; `exit` kills it.
- **Top tabs**: `superTabControl1`; switch with `set superTabControl1 SelectedTabIndex N` (0 Display, 1 Program.s, 2 macro). Raising a tab's click does not switch it. Program.s is `textboxprogram`. Macros: `comcodeadmin1/textboxcomcode`; Add is `comcodeadmin1/bar1/buttonItem1`.
- **Pages panel**: `pageadmin1`. The list is `pageadmin1/colListBox1`, a custom list with public `Items` (each has a `Text`); rows are 20 px high and a `mouse ... click 60 Y` on a row shows that page, as does `call pageadmin1 selectindex N`. The count is `pageadmin1/bar1/label1`. Buttons in `pageadmin1/bar1`: `buttonItem1` Add, `buttonItem2` Delete (asks; Yes is `MessageForm/pp1`), `buttonItem7` Insert, `buttonItem3`/`buttonItem4` Move Up/Down, `buttonItem5` Copy, `buttonItem8` Import/Export. The list's context menu has the same and `renameToolStripMenuItem`.
- **Pictures panel**: `picadmin1`; **fonts panel**: `zikuadmin1`. Both are the same control: list `picListBox0`, count `bar1/label1`, and in `bar1`: `buttonItem1` Add, `buttonItem2` Delete, `buttonItem5` Replace, `buttonItem7` Insert, `buttonItem3`/`buttonItem4` Move Up/Down. Add opens a system Open dialog (the command answers PENDING): `dialogfile Z:\path\file.png` fills it in and presses Open; several files go in quoted, separated by spaces. The import shows form `addpicjindu` and ends with a `MessageForm` ("Import successfully 1 pieces"). The pictures list's context menu holds "Compressed quality setting" (`yayasuoquToolStripMenuItem`) and "Transparent pixel allowed"/"not allowed" (`alphaenToolStripMenuItem`, `alphadisToolStripMenuItem`).
- **Toolbox**: `bargongju/colListBox1`, the same custom list as the pages list, with 24 px rows, `ScrollValue`, `ScrollDown()` and `ScrollUp()`. A mouse click on a row adds that component at 0,0 on the shown page and selects it.
- **Design surface**: `TFTEDIT0`. Its public list `allobjedits` holds one control per component in id order: `mouse TFTEDIT0@allobjedits[5] click 3 3` selects component 5. The same controls are `TFTEDIT0/#N` in child order, which is not id order. Each has a public `mybm`: the editor's own rendering of that one component, which `saveimg FILE|TFTEDIT0@allobjedits[5]|mybm` saves (`shotc` of the same control adds the editor's name label).
- **Attribute pane**: `objatt2/dataGridView1` (read it with `grid`): columns name, value, the editor's kind code, its note; rows whose text is green can be changed by code at run time. `objatt2/comboBox1` names the selection ("t0(Text)"). Numbers are typed into the cell (`cell`). Everything else is edited through `objatt2/comboBox2`, which appears on a click in the value cell (`cellclick`): pick an item (`combo`) for choices, or set its Text and press Enter (`key ... 13`) for text. Text that holds several lines opens the form `inputmtxt` instead (`textBox1`, OK is `button1`). The pane lists only the attributes that matter for the current values: a video's `path` appears once `from` is "external file". The kind codes are listed in `harvest_catalog.py` and `../nextion_hmi/catalog.py` (`ROLES`).
- **Event code** of the selected component: tabs `objatt1/tabControl1` (one per event, read with `get objatt1/tabControl1 Tabs`), editor `main/textBox1` (a text editor control; `set main/textBox1 Text ...` marks the project changed).
- **Device dialog**: form `appset`, opened by the toolbar's Device button (`main/gongju3/buttonItem31`) and, for a new project, by File > New (`main/bar5/buttonItem1/buttonItem9`; the toolbar's New is a `buttonItem3`, a Name other panels use too) after its Save dialog. Series tiles are `appset/metroTileItem<N>`, where N is the series' byte in `main.HMI` (0 Basic, 100 Discovery, 1 Enhanced, 3 Intelligent, 6 Edge) and `TitleText` its name; the chosen one has `TileColor` Orange (`Checked` is never set). The model tiles inside `appset/itemPanel2` have no Names (`clickn appset/itemPanel2 N`; read them as `get appset/itemPanel2 Items[0].SubItems[N].TitleText` for the part number and `.Text` for size, resolution, flash, RAM and frequency). Direction: `appset/itemshow0` (0°), `itemshow1` (90°), `itemshow2` (180°), `itemshow3` (270°); a new project has none chosen and OK then says "Please choose the display direction of device". Encoding: `appset/comboBox2` (`SelectedIndex`; iso-8859-1 is preselected for a new project). For a new project only `checkBox3`, `checkBox4` and the password button `buttonX3` of the Project tab are enabled. `appset/textBox1` is the memory file storage size; `checkBox1` to `checkBox4` are "One-time update of TFT files", "Enable description pointer memory settings", "Ignore image resources at compile time" and "Ignore library resources at compile time". The dialog is modal, so the click that opens it answers PENDING. OK is `appset/buttonX2`, Cancel `appset/buttonX1`. Which byte of `main.HMI` each one sets is in the docstring of `../nextion_hmi/project.py`.
- **Messages**: the editor's own message box is the form `MessageForm` (text in `MessageForm/textmessage`; OK is `pp2`, Yes is `pp1`). The list of resources the editor is about to import with a keyboard page is the form `rsview_add` (OK is `buttonX2`). The forms `webform`, `TopMessage` and `ListMessage` are always there and mean nothing. `nextion-compile` and `nxed start` report `textmessage`; the title bar's `label1` only says "Nextion Editor". Messages that matter for files: "Width can not be less than 2" / "Height can not be less than 2" = a component under 2 pixels wide or high (the project does not open; `Project.size_problems` finds it); "Version mismatch" = bad page checksum; "Wrong resource file or resource file has been damaged" = bad entry table checksum; "Wrong Hmifile or Hmifile has been damaged." = bad `main.HMI` checksum; "Lost on-screen keyboard page" (at compile) = a `key` attribute without its keyboard page.

### What the editor keeps

Three questions about what survives a save in Nextion Editor 1.68.2, each answered by the pattern above (write a file with the library, open it with `nxed`, change one attribute through the Attribute pane so that Save is enabled, `click main/tsave`, read the file back). They decide where extra knowledge, such as the pane's blocks or a picture's file name, can live.

- **An unknown entry in the container: dropped.** A copy of the sample with an extra entry `blocks.json` (27 bytes, added with `Container.add`) opens without a message. After the save the entry is gone: its slot in the table is marked deleted (first name byte zeroed, flag set), exactly as the editor marks its own deleted entries. The 27 bytes are still in the file, but as free space the editor will reuse. So nothing can be stored in an entry of our own.
- **Extra chunks inside a picture's stored source file: kept.** The editor rewrote none of the picture entries: every `N.i` and `N.is` was byte-identical after the save, including a PNG carrying a `tEXt` chunk and the 1×1 stand-in of a deleted picture. That is where a picture's file name is kept (`resources.py`).
- **Comments in event code: kept** (known since `//@shared`; the block markers rely on it).

Related, from the same session:

- The editor opens and compiles a project holding the stand-in (`pictures.free_picture`: one transparent pixel, which the editor itself could not import). Its Picture panel counts it like any other picture (five pictures gave "5" in `picadmin1/bar1/label1` and five items in `picadmin1/picListBox0`, selectable by a mouse click); the items carry no text, and the list is custom-drawn, so `shotc` and `shot` render it empty and what it draws for the stand-in could not be captured.
- Attributes may point at a stand-in (the real project with picture 2 deleted while page backgrounds, crops and code still said 2) or past the last picture (picture 3 removed, crops and code still saying 3): both compile with 0 errors and 0 warnings. The compiler does not check picture numbers.
- The Basic-series sample compiles with a `raw` stand-in in the middle of its 27 pictures (0 errors, and the same 8 warnings as the untouched sample).
- **The size of the `.tft` says nothing about cost.** Four versions of the real project whose pictures total 125 KB, 170 KB, 170 KB and 232 KB (the compile report's "Total size of picture") all compiled to exactly 9,091,188 bytes; the files differ inside. To see whether something reaches the display, compare the report's lines or the bytes, not the file size.

## The catalog

`../nextion_hmi/catalog_data/` (components.json, pages.json, the page templates, the keyboard fonts, the file browser's icons) is written by `harvest_catalog.py`, which clicks every Toolbox item once, reads the Attribute pane and event tabs for each, binds each on-screen keyboard, saves, and reads the result back with the library. To run it again (a new editor version, another display model):

```sh
export NEXTION_COMPILE_HOME=~/.local/share/nextion-compile-mine
dev/harvest_catalog.py --work /scratch/harvest --out /scratch/catalog    # a few minutes
diff -r /scratch/catalog nextion_hmi/catalog_data                        # no output = nothing changed
```

- `--sample FILE.HMI` chooses the project whose display model the catalog is for (default: the development sample, only read); `--verify` also types into every text and number attribute and writes what the editor stored to `WORK/verify.json`.
- Without `--out` it writes straight into `nextion_hmi/catalog_data`. Harvest into a scratch folder first and compare.
- `../tests/test_catalog.py` holds hashes of what was harvested; after a real change of the data, update them there.
- The catalog is for one model (NX4827P043_011) and editor 1.68.2. The Toolbox, the defaults and the keyboard pages all depend on the model.

## Format facts

The module docstrings are the reference; don't repeat them here.

| Module | What its docstring holds |
|---|---|
| `container.py` | the archive: entry table, its journal copy at `0x80000`, the data area, how the editor adds and deletes entries |
| `checksum.py` | the three checksums (page, entry table, `main.HMI`) and how each was confirmed |
| `page.py` | page header, component and record layout, which attributes are text or signed, keyboard pages, ids and placeholders |
| `project.py` | `main.HMI`: every identified header byte, the resource list that gives pictures, fonts and pages their ids, and what the editor does on add, delete, rename, copy and replace |
| `pictures.py` | `N.i` (raw RGB565, the run-length coding with its alpha section, what is only recognised) and `N.is` |
| `fonts.py` | `N.zi`: header, glyph table, both glyph codings, and the rules for drawing text |
| `catalog.py` | what a new component and a new page are, keyboards and their fonts |
| `code.py` | macros (`comcode.sn`) and the rules of the code checks |
| `ids.py` | what an id is (pages, components, pictures) and how two versions of a project are compared |
| `resources.py` | the picture source entry, and how a picture's file name travels inside its PNG |
| `firmware.py` | which shapes of C/C++ source are recognised (enums, `case`, display commands) and what is left out |
| `blocks.py` | the pane's marker comments (`//@block`, `//@theme`, `//@+`, `//@gen`) |
| `device.py` | where a project keeps its display model, direction and encoding; what the editor's Device dialog does to the rest of the project; fonts for a turned display |
| `newproject.py` | what the editor's File > New writes |

Facts that have no better home:

- Page header bytes `0x28..0x2a` are the saving editor's version (`01 44 02` for 1.68.2); the editor rewrites them when it saves a page, the library leaves them alone. Byte `0x2b` is the encoding the page's code is written in (`18` utf-8, `03` iso-8859-1; `00` from editors before 1.68.2): see "Models, directions, encodings" below.
- The compiler numbers components by their order in the page and ignores the stored `id` attribute: two files that differ only in stored ids compile to identical output. The library still keeps `id` equal to the index (`Page.renumber`), as the editor does.
- `x`/`y` may be negative. `endx = x + w - 1`, `endy = y + h - 1`.
- `w` and `h` must be at least 2: the editor refuses to open a project with a smaller component (tried: crop, text, hotspot, a keyboard page's button, at 1 and at 0; 2 by 2 opens and compiles). The file format does not care, so the library checks it on its own (`Project.size_problems`, `hmi check`, the server's save).
- The editor drops blank lines of code everywhere.
- Still unidentified: `main.HMI` bytes `0x24` and `0x41`, the three bytes after each container entry's deleted flag, page header byte `0x15` beyond "always 0x4f".
- Text constants in code: `\"` is a quote inside the text and `\\` a backslash. `b28.txt="\""//x` compiles, and so does `t0.txt="a\\"` (a text ending in a backslash). But the compiler's search for a `//` comment takes any quote that follows a backslash for an escaped one: `t0.txt="a\\"//x` fails with "Invalid Variables", because the comment is not recognised (`t0.txt="a\\b"//x` is fine). Neither checker reports this yet; the checkers' own scanner pairs backslashes properly.

## Models, directions, encodings

`../nextion_hmi/catalog_data/models.json` (every model of the editor's New dialog with its id, the directions, the 24 encodings with their codes), `catalog_data/new/` (the page and the startup script of a new project) and `catalog_data/encodings.json` (what the editor writes for each character in each encoding) are written by `harvest_models.py`. To run it again (a new editor version):

```sh
export NEXTION_COMPILE_HOME=~/.local/share/nextion-compile-mine
dev/harvest_models.py --work /scratch/models --out /scratch/models/out            # about 25 minutes: 139 projects
dev/harvest_models.py --tables --work /scratch/models --out /scratch/models/out   # about 7 minutes: 23 encodings
diff -r /scratch/models/out nextion_hmi/catalog_data | grep -v "^Only in nextion_hmi"
```

- The first run creates a project for every model in every direction, for every encoding, and with each of the two boxes the dialog enables, reads each file back and stops if anything but the bytes a choice decides differs from the first project made. `WORK/harvest.json` gets the SHA-256 of every file made; `../tests/newproject_hashes.json` is that list, and `tests/test_newproject.py` makes all 139 again and compares. After a real change of the data, rebuild that list from the new `harvest.json`.
- `--tables` has the editor rewrite a Program.s that holds every character from U+0080 to U+FFFF into each encoding.
- Without `--out` both write straight into `nextion_hmi/catalog_data`. Harvest into a scratch folder first and compare.
- `pane-tests/newproject/compile.py` is the acceptance test afterwards: a spread of new projects (each series' first model at 0 and 90, its last at 180 and 270, other encodings) compared with the editor-made files and compiled, a text with the starter font in every series, and the device changes on a copy of a real project, compiled. `pane-tests/newproject/pane.sh` does New project and Device settings through the pane in headless Chrome.

What was established (editor 1.68.2; the docstrings of `device.py` and `newproject.py` are the reference):

- **27 models in 5 series.** The model id (`main.HMI` 0x10) follows no rule we found; the table has the id the editor wrote for each. It does not change with the direction. The series is byte 0x0b.
- **A new project is three entries** (`Program.s`, `0.pa`, `main.HMI`) and nothing else: no font, no `comcode.sn`. The page and the startup script are the same for every model; the page's own size is the screen in the chosen direction. `newproject.new_project` writes the editor's file byte for byte, the three unidentified bytes after each entry's deleted flag included (`02 00 00`, `bf 22 00`, `00 00 00` in all 139).
- **Direction**: for 90 and 270 a page is the model's resolution turned. Fonts and pictures are stored for the direction: byte 3 of a font and byte 0 of a picture are `0x0a` + direction (0 to 3). A turned font holds each glyph's bitmap turned clockwise, re-coded; `device.rotate_font` reproduces the editor's bytes (72 fonts compared, over the three turns and back: the nine of the sample, the catalog's three, and fonts of random bitmaps in both glyph codings; the encoders are in `device.py`). How turned pictures are coded was not worked out.
- **The Device dialog changes little**: the model writes two fields of `main.HMI`; the direction writes one and turns every font; the encoding writes one, rewrites the code of every event and Program.s from the old encoding into the new and saves every page with the new encoding in header byte 0x2b. Text in attributes keeps its bytes, and so do the macros (`comcode.sn`). No component is moved, scaled or cut off, and nothing is converted when the series changes: the compiler then names what the series lacks ("main.loop0.sta Out of range" for the real project moved to the Basic series). A page's own size follows when the editor next saves that page.
- **A page's code is read in the encoding its header names.** With a page that says utf-8 in a project set to iso-8859-1, the editor reads the page's code as utf-8 and writes it as iso-8859-1 when it saves the page. That is why `Project.set_pages` gives a page that comes from a template the project's encoding.
- **Look-alikes.** When the new encoding lacks a character the editor writes "?", or in most encodings a plain look-alike ("z" for "ž", "A" for "Å"); its tables are not always the standard's (its gb2312 is Windows code page 936, its iso-8859-11 writes the euro sign as 0x80). `encodings.json` holds all of it; a character beyond U+FFFF becomes "??".
- **The editor repairs at load, in the file.** Opening a project whose fonts or pictures are stored for another direction, or whose pictures are in another series' coding, converts them and writes them into the file at once, before anything is saved by hand. So a font or picture added by the library in the upright form to a turned project is right after the editor's next open, and in every compile (which opens a copy).
- **Never copy a file the editor has open.** It writes the second entry table (at 0x80000) later than the first, and when the two differ it goes by the second: a copy made in between opened as the old model.
- **No font, no text.** With a text component and no font the compile fails: "Page:page0 Fail:t0.font InputVal Invalid:Invalid Font ID". `new_project(starter_font=True)` and the pane's dialog put in the 16-pixel ASCII font the editor brings with its keyboard pages.
- Not covered: the dialog's "Open Password"; for a new project the editor adds `comcode.sn` only once a macro exists, so the pane shows such a project as one without macros; nothing here was checked on a display, in particular which way 90 turns the glass.

## Code checks: two implementations

`../nextion_hmi/code.py` and the web pane's `codeCheck.ts` + `code/language.ts` are the same checker twice: the same tokeniser, rules and messages. A rule goes into both or neither, after a compile has shown that the compiler rejects what it flags and accepts the nearest valid form, and after it has run over every sample without a finding (`tests/test_code.py` does that for the Python side, and compares the instruction and system-variable tables with the pane's `code/reference.ts`). Known gap, kept alike on both sides: `main.nosuch.val=1` in code of page `main` itself is not flagged, though the compiler rejects it.

## Testing the web pane without a screen

The pane can't be clicked by hand from an automated session, and the native file picker can't be driven, so tests do this:

1. Start your own server and dev server:
   `NEXTION_HMI_HOME=/scratch/hmi-home tools/nextion-hmi/hmi-server --port 84xx` and, in `~/projects/totalcontrol`, `VITE_HMI_SERVER=http://127.0.0.1:84xx npx vite --port 52xx --strictPort`.
2. Add a temporary page that renders only the pane (delete both files when done; give them unique names):
   an HTML file in the app root with `<body class="dark"><div id="root"></div><script type="module" src="/src/yourPreview.tsx">`, and that `.tsx` importing `./index.css`, `./App.css` and rendering `<DisplayPane />`.
3. Drive it with `cdp.mjs`: `launch(url, profileDir)` gives `eval`, `waitFor`, `click`, `drag`, `clickEl`, `type`, `key`, `shot`. Dialogs (`confirm`) are accepted automatically.
4. Stand in for the file picker with a real file handle from the browser's private file system: POST a sample to `/api/open`, fetch it back in the page from `/api/file`, write it to `navigator.storage.getDirectory()`, and set `window.showOpenFilePicker = async () => [handle]`. The save picker of "New project" is stood in for the same way: `window.showSaveFilePicker = async (options) => root.getFileHandle(options.suggestedName, { create: true })` (`pane-tests/newproject/drive.mjs`).
5. Don't pull large data through `eval` (a 16 MB string hangs the protocol). Compare hashes instead.
6. Look at your screenshots (`shot`) with the image reader. A UI that type-checks is not a UI that works.

Check with `npx tsc --noEmit -p tsconfig.app.json` (the root `tsconfig.json` checks nothing) and `npx eslint src/editor/displayEditor` before reporting.

### The tests that exist

Each script starts and stops its own test server and dev server, puts its temporary page into the web app and removes it again. Export `NEXTION_COMPILE_HOME` (your own) first; give each concurrent run its own ports.

| Script | What it runs |
|---|---|
| `pane-tests/flow/run.sh [NAME]` | Node, no editor: every `*.test.ts` there, on the real project and every sample as the server sends them. `actions` (the action model: reading and writing, edits, a block's long press, marker lines), `flow` (the graph), `ids` (the Ids view's C export against `hmi ids --format c` for every sample; what the firmware calls each id; the mismatches), `assets` (what a delete and closing the gaps do; picture numbers in the firmware; pictures the editor drew). `FLOW_PORT` (default 8414). |
| `pane-tests/flow/pane.sh [SHOT_DIR]` | Headless Chrome: the flow view (`drive.mjs`) and the inspector's action list (`inspector.mjs`); compiles once. `FLOW_PORT`, `FLOW_VITE_PORT` (8414, 5214). |
| `pane-tests/assets/run.sh [SHOT_DIR]` | Headless Chrome: the Pictures and fonts view and the Ids view (`drive.mjs`): delete a picture in the middle (ids kept, `hmi ids --diff`, compile), fill the free id, add into a free id on request, close the gaps (refused until agreed to), a picture the editor drew, make a font and compile with it in use, the firmware's names and the mismatches, the C export against `hmi ids --format c`. Compiles twice. `ASSETS_PORT`, `ASSETS_VITE_PORT` (8416, 5216). |
| `pane-tests/blocks/`, `pane-tests/art/`, `pane-tests/fonts/`, `pane-tests/blockui/` | The block engine, the block art, the font generator and the block UI; see the `README.md` of the matching folder of the pane. `blocks/fixes.test.ts` and `blockui/fixes.mjs` hold what the first project built with the pane showed to be wrong (a live text under its art, a row and a field that could not be touched, fonts, texts per copy, Esc inside a dialog, …), each reached the way its user reached it. |

`pane-tests/flow/firmware.fixture.json` stands in for `GET /api/firmware` in the flow tests (written by `make-firmware-fixture.py`); `firmware.server.json` is what the server itself answered for `src/` on 2026-11-29, with `enum` and `values`, for the `ids` and `assets` tests. The browser test in `assets/` asks the running server instead, so it follows the firmware sources as they are.

## The firmware reader

`../nextion_hmi/firmware.py` reads the controller's C++ sources for `GET /api/firmware`, `hmi firmware` and `hmi ids FILE --firmware`. It is a handful of regular expressions over text with the comments (and, for structure, the text constants and preprocessor lines) blanked out, not a parser, and it must never raise on odd input: a shape it doesn't know is left out. When the firmware grows a shape worth reading, add it to the fixture sources in `../tests/test_firmware.py` first (`OTHER` holds the styles that differ from today's sources, `test_odd_input_is_no_error` the garbage), then to the reader and to the list of shapes in its docstring. `compare` only reports what is certain; the heuristics that could mislead (which enum is the touch enum, which pages a touch is limited to) are spelled out in the docstring, and the pane should show them as what the firmware seems to do, not as fact.
