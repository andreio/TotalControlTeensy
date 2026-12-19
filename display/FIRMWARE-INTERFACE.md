# Display interface: TotalControl.HMI

For whoever writes the controller firmware. Display: NX4827P043_011, 480 × 272, direction 0, iso-8859-1. Serial at 921600 baud; the startup script sets the baud. Every command and every message ends in `FF FF FF`.

The display has 25 pages. Page 0 (`main`) keeps the ids of the original firmware and adds Quick Save (`save`, id 16); what it shows follows "Presets and the rack" below. Pages 1–11 are setup pages and a confirmation page. Page 12 is the keyboard: Nextion's stock keyboard, its code and ids kept, in the look of the other pages. Pages 13–17 came with firmware 1.2: two performance pages (`perfLoops`, `perfRack`), the list of message types (`types`), a picker for rack presets and presets (`pick`) and the TAE settings (`tae`). Pages 18 and 19 came with the second round of 1.2 (links, user views, foot pairs): the performance page of a user view (`perfUser`) and the page that sets a link or a slot of a view (`assign`). Page 20 (`flow`) is the editor of the view flow, the order in which 7 + 8 steps through the views. Pages 21–23 (`amp`, `ampParam`, `ampList`) edit an AmpliFIRE on Total Control's USB host port, from the AMPLIFIRE tile of `menu` (firmware with `AMPLIFIRE_LINK`, `docs/AMPLIFIRE-LINK.md`). Page 24 (`perfLooper`, firmware 1.5) is the Looper view: the NAMplifire's looper from the footswitches. Since revision 7 the pages a player looks at while playing (`main`, `perfLoops`, `perfRack`, `perfUser`, and since 1.5 `perfLooper`) are made to be read from the floor: the eight switch tiles take nearly the whole screen, and each name is drawn in the largest of eight fonts in which it fits (see "Fitted fonts"). Since 1.6 four setup pages have sliders for amounts (a level, a time, a tempo, a parameter's value), never for numbers that name something: `message` (4), `tempo` (9), `device` (10) and `ampParam` (22, a slider in every row of a Value, and tabs for a block's modes); the sliders of all but `device` send the slider message (see "Rules that hold on every page"). What these rounds changed on the older pages is listed under "Which firmware works with this display".

## Rules that hold on every page

- **Ids are positions.** Ids marked "free" in the tables are placeholder variables that are never drawn and never report a touch. No id listed here may move.
- **Page reports.** Every page runs `sendme` when it has finished loading ("After the page shows"). The display then sends `66 <page id> FF FF FF`. This happens:
  - when the display navigates by itself;
  - when the firmware sends `page N`;
  - on the first page after power-on;
  - when a page comes back from the keyboard.

  **The firmware fills a page when it receives this message.** A page that has just loaded shows only its design texts, except for the global components listed below.
- **Touch reports.** These are Nextion's standard `65 <page> <component id> <event> FF FF FF`, with event `01` = press and `00` = release. The tables say which events each component sends. A touch carries no page context of its own, so the firmware must check the page id before acting on any touch.
- **The slider message** (since 1.6). The reporting sliders, `message.numS` (46), `message.valS` (47), `tempo.bpmS` (15) and the rows' sliders of `ampParam`, `s0`–`s4` (44–48), send no `65` (their `sendkey` is 0) but `25 <page id> <component id> <event> <lo> <hi> FF FF FF`, 9 bytes, from their own event code:
  - `<event>`: `01` touch press, `02` touch move, `00` touch release. `<lo> <hi>`: the slider's `val` after the event, 16 bits little-endian. 0x25 is no Nextion return code (0x24 is "serial buffer overflow"). Every value a slider can hold is below 0xFF00, so `hi` is never FF and the three FFs still end the message.
  - The event code of each, on Touch Press, Touch Move and Touch Release: `printh 25 <page hex> <id hex> <01|02|00>`, `prints NAME.val,2`, `printh FF FF FF` (`printh 25 04 2E 01` … for `numS`). Touch Move is stored as the event `codesslide`.
  - A press puts the knob under the finger at once, so the press already carries a new value; moves follow the finger (the editor's simulator leaves out some of them, never the release); the release carries the value where the finger let go. In the simulator `numS` (0–127) pressed at its left end sent `25 04 2E 01 0A 00 FF FF FF`, moved `25 04 2E 02 1E 00 FF FF FF` and `25 04 2E 02 33 00 FF FF FF`, released `25 04 2E 00 52 00 FF FF FF`.
  - The knob's centre stands at (`val` − `minval`) / (`maxval` − `minval`) of the way from 13 px inside the slider's left edge to 13 px inside its right edge (the knob's picture is 26 px wide; on `ampParam`'s rows 11 px, 22 wide). `minval`, `maxval` and `val` are 2 bytes each (0–65535); send `minval` and `maxval` before `val`.
  - The firmware never fights the finger: from a slider's press to its release it does not write that slider's `val`; on the release it writes `val` once, with the value it settled on (snapped to the field's steps), and from then on keeps `val` in step with every change made elsewhere while the slider shows.
  - A slider in the place of a text (`numS` / `numT`, `valS` / `valT` on `message`) and that text are never shown together. Hide first, show after: `vis numT,0` then `vis numS,1`; `vis numS,0` then `vis numT,1`. The slider covers the text's tile; hiding it shows the tile empty (the page's background).
  - `device.brightS` (21) is the display's own and sends nothing.
- **Navigation.** The display does all page changes listed under "Navigation" by itself. The firmware opens and closes `confirm`, and since 1.2 it opens the pages that depend on what it knows: `perfLoops`, `perfRack`, `perfUser` and (1.5) `perfLooper` (the next view of the flow: `viewT`, `perfU`, `stateT`, a 7 + 8 tap), `types`, `pick` and `loops` from `message`, `tae` from `midi`, `assign` from `preset` and `perfUser`, `pick` from `assign`. Those buttons only report their touch. Page `flow` is opened by either side: by the firmware (7 + 8 held; a touch on `viewT` or `perfU` when the flow has one block) and by the display itself (VIEW FLOW on `menu`); only the firmware closes it.
- **Live components never overlap.** The display redraws only the component a command changes, so a text over a picture that changes would be wiped. Where a button has a live label (the option button and LOOPS / PICK on `message`), the label is a component beside the button's own, and the two tile the button.
- **Text.**
  - All live texts use ASCII fonts (0x20–0x7E), so do not send `·`, `—` or accented characters.
  - Escape a `"` in a text as `\"`.
  - A text longer than its maximum (txt_maxl, given in the tables as "max") is cut off by the display.
- **State by picture.** A component that has a lit state is a crop of one of its page's two full-screen pictures, the normal sheet and the lit sheet.
  - Light it with `NAME.picc=<lit>`; darken it with `NAME.picc=<normal>`.
  - The picture numbers are per page (see "Picture numbers").
  - Never use another page's numbers.
- **Keyboard (page 12, `keybdA`).** Touching a name field opens the keyboard: anywhere on its tile (the caption, the text, the pencil) since the last round, when it was the text line only. Over each field's tile lies a hotspot named after the field with a `K` (`pnameK`, `ln3K`, …; listed with each page) whose press and release run the field's own (`click NAME,1`, `click NAME,0`). It reports nothing, and what follows is unchanged: the field's own page id and component id are what the keyboard reports. When the user presses OK:
  1. The keyboard writes the text into the field, which keeps it because fields are global.
  2. It sends `23 <page id> <component id> <text bytes…> FF FF FF`. The text is 0–8 ASCII bytes and may be empty.
  3. It returns to the page, and that page then sends `66 <page id> FF FF FF`.

  The firmware should store the text when it receives `23` and refill the page when `66` arrives. Back (cancel, the ← key) sends nothing.
  - The field touch itself is not reported.
  - The message is 3 + 8 + 3 = 14 bytes at most, so the original 10-byte receive buffer was too small (firmware 1.1 uses 24 bytes).
- **Power-on.** The startup script does the following, in order:
  1. sets `baud=921600`;
  2. sets `dim=dims`, the brightness last saved on the display;
  3. sends `00 00 00 FF FF FF 88 FF FF FF`;
  4. shows page 0, which then sends `66 00 FF FF FF`.
- **Return page for `loops`.** `sys0` (a global int) holds the page that `loops` returns to: 4 when it was opened from `message`, 6 when it was opened from `rack`. The firmware can read it with `get sys0`, but it also knows from the previous `66`. Since 1.2 the firmware opens `loops` from `message` itself and must send `sys0=4` before `page loops`.
- **Return page for `menu`.** `sys1` (a global int) holds the performance page shown last: `main` sets it to 0, `perfLoops` to 13, `perfRack` to 14, `perfUser` to 18, `perfLooper` to 24 (since 1.5), each when it loads. Back on `menu` runs `page sys1`, and so does **home on every setup page** since revision 5 (it ran `page main`, which showed `main` for an instant when the footswitches were in another view). After home the firmware therefore receives `66 <the view's page>` (`00`, `0D`, `0E`, `12` or `18`), not always `66 00`: whatever it does when `main` appears after a setup page it has to do for the other view pages as well. Only home on `assign` is different: it reports its touch and changes no page.
- **Return page for `pick`.** `sys2` (a global int) holds the page that back on `pick` returns to. **The firmware sends it before every `page pick`** (`page 16`): `sys2=4` from `message`, `sys2=19` from `assign`. The startup script starts it at 4, so a firmware that never sends it still comes back to `message`, as before.
- **Hiding.** `vis NAME,0` hides a component and `vis NAME,1` shows it again; both last until the page is loaded again. A page that has just loaded shows everything, **except `assign`, `message`, `flow`, `perfUser` and the NAMplifire pages (21–23)**: their preinitialize code hides every part that can be hidden and blanks the sample values, so that nothing shows that doesn't apply before the firmware has filled the page. After each load of those pages the firmware sends `vis NAME,1` or `vis NAME,0` for every hideable part (the lists are with the pages). On `perfUser` that is only LEARN and its line (`learnB`, `learnT`), which show on the NAMplifire view alone. Where the tables say a component can be hidden, the page's background has nothing drawn in its place, so nothing of it stays on the screen.

## Picture numbers

| Page | id | normal sheet (dark) | lit sheet |
|---|---|---|---|
| menu | 1 | 0 | 1 |
| **main** | **0** | **2** | **3** |
| presets | 2 | 4 | 5 |
| preset | 3 | 6 | 7 |
| message | 4 | 8 | 9 |
| loops | 5 | 10 | 11 |
| rack | 6 | 12 | 13 |
| loopNames | 7 | 14 | 15 |
| midi | 8 | 16 | 17 |
| tempo | 9 | 18 | 19 |
| device | 10 | 20 | 21 |
| confirm | 11 | 22 | 23 |
| perfLoops | 13 | 24 | 25 |
| perfRack | 14 | 26 | 27 |
| types | 15 | 28 | 29 |
| pick | 16 | 30 | 31 |
| tae | 17 | 32 | 33 |
| keybdA | 12 | 38 | 39 |
| perfUser | 18 | 40 | 41 |
| assign | 19 | 42 | 43 |
| flow | 20 | 55 | 56 |
| amp | 21 | 59 | 60 |
| ampParam | 22 | 61 | 62 |
| ampList | 23 | 63 | 64 |
| perfLooper | 24 | 71 | 72 |

The keyboard switches its own pictures; the firmware never sends 38 or 39.

Forty-nine more pictures are not sheets of a page:

| id | constant | what |
|---|---|---|
| 34 | `PIC_LOOPS_KEEP` | page `loops`: the Keep look of the loop tiles (a raised tile in a dashed cream frame with a KEEP tab). Send it as `ls%d.picc=34` |
| 35 | `PIC_MESSAGE_BG` | the background of page `message`: its normal sheet without the option button and the LOOPS / PICK button, so that `vis NAME,0` leaves nothing of them on the screen. The firmware never sends this number |
| 36 | `PIC_KEYBD_BG` | page `keybdA`: what its normal sheet is drawn over (the back key, the card of the typed text, DEL). No component shows it; the firmware never sends this number |
| 37 | `PIC_KEYBD_BG_LIT` | the same for the lit sheet: back and DEL pressed |
| 44 | `PIC_MAIN_LOOP` | page `main`: the tiles `loop0`–`loop7` as a loop, dark. Send it as `loop%d.picc=44` (see "Kind looks") |
| 45 | `PIC_MAIN_LOOP_LIT` | the same, lit: the loop is on |
| 46 | `PIC_MAIN_RACK` | page `main`: the tiles as a rack preset, dark |
| 47 | `PIC_MAIN_RACK_LIT` | the same, lit: the rack preset is toggled on |
| 48 | `PIC_VIEW_LOOP` | page `perfUser`: the tiles `fs0`–`fs7` as a loop, dark. Send it as `fs%d.picc=48` |
| 49 | `PIC_VIEW_LOOP_LIT` | the same, lit |
| 50 | `PIC_VIEW_RACK` | page `perfUser`: the tiles as a rack preset, dark |
| 51 | `PIC_VIEW_RACK_LIT` | the same, lit |
| 52 | `PIC_ASSIGN_BG` | the background of page `assign`: its normal sheet without LOOP, RACK (since 1.5: a slot of the Looper view hides them), PRESET, BANK, FUNC, NAM BLOCK, NAM PRESET, NAM FUNC, PICK and MOMENTARY, so that `vis NAME,0` leaves nothing of them on the screen. The firmware never sends this number |
| 53 | `PIC_FLOW_UNDER` | page `flow`: what its normal sheet is drawn over: the eight blocks of the flow as raised plates, each with the arrow that leads into it. No component shows it; the firmware never sends this number |
| 54 | `PIC_FLOW_UNDER_LIT` | the same for the lit sheet: every block selected (an orange frame around a deep orange body) |
| 57 | `PIC_FLOW_BG` | the background of page `flow`: its normal sheet without the blocks and their arrows, so that `vis bN,0` leaves nothing of them. The firmware never sends this number |
| 58 | `PIC_LOOPS_UNDER` | page `perfLoops`: what its two sheets are drawn over: the HOLD mark between the two halves of switch 8. No component shows it; the firmware never sends this number |
| 65 | `PIC_AMP_BG` | the background of page `amp`: its normal sheet without the preset row and the chain, so that `vis NAME,0` leaves nothing of them. `msgT` and `msgD` show it. The firmware never sends this number |
| 66 | `PIC_AMPPARAM_BG` | the background of page `ampParam`: its normal sheet without the five rows |
| 67 | `PIC_AMPLIST_BG` | the background of page `ampList`: its normal sheet without the eight items |
| 68 | `PIC_PERFUSER_NAM` | page `perfUser`: the normal sheet with LEARN (dark) and its line in the place of `bankT` and `loopsT`. `learnB` and `learnT` show it; send it as `learnB.picc=68` while not learning |
| 69 | `PIC_PERFUSER_NAM_LIT` | the same with LEARN lit (an orange frame around a deep orange body, as EDIT): `learnB.picc=69` while learning |
| 70 | `PIC_MESSAGE_NAM` | page `message`: its background with three tiles in the place of the steppers, the parameter, value A and value B of a NAM message. `namP`, `namA` and `namB` show it. The firmware never sends this number |
| 73 | `PIC_GEN_PERF_LOOPER_POS_BAR_NORMAL` | page `perfLooper`: the position bar empty (`posBar.bpic`, 136 × 38). The firmware never sends this number |
| 74 | `PIC_GEN_PERF_LOOPER_POS_BAR_ON` | the same, full (`posBar.ppic`): the bar shows it up to `posBar.val` per cent |
| 75 | `PIC_LOOPER_RED` | page `perfLooper`: its normal sheet with every tile red (a red frame around a red body), as the NAMplifire's LOOP light while recording and its UNDO light once undone. Send it as `fs4.picc=75`, `fs7.picc=75` |
| 76 | `PIC_LOOPER_YELLOW` | the same, yellow: LOOP playing, UNDO with an undo offered |
| 77 | `PIC_LOOPER_DUB` | the same, red and yellow (red above the line from the tile's bottom left corner to its top right one, yellow below): LOOP overdubbing, or on a provisional press |
| 78 | `PIC_LOOPER_STOP` | the same, the dark tile in a yellow frame: LOOP stopped |
| 79 | `PIC_TEMPO_UNDER` | page `tempo`: what its normal sheet is drawn over: the BPM tile as one body, its caption and − the number + in its upper part, the slider's room below. No component shows it; the firmware never sends this number |
| 80 | `PIC_TEMPO_UNDER_LIT` | the same for the lit sheet: − and + pressed |
| 81 | `PIC_DEVICE_UNDER` | page `device`: what both its sheets are drawn over: the BRIGHTNESS tile, its body and its caption. No component shows it; the firmware never sends this number |
| 82 | `PIC_SLIDER_KNOB` | the knob of all five sliders (their `pic2`, 26 × 44): cream with an orange dot, on the tile's body, the track lit at its left and empty at its right. The firmware never sends this number |
| 83, 84 | `PIC_SLIDER_MESSAGE_NUM`, `PIC_SLIDER_MESSAGE_NUM_LIT` | `message.numS`: its track (`pic`, 88 × 44: its piece of the tile with the empty track) and the part passed (`pic1`: the same, the track lit in the accent orange). The firmware never sends these numbers, nor any below |
| 85, 86 | `PIC_SLIDER_MESSAGE_VAL`, `PIC_SLIDER_MESSAGE_VAL_LIT` | the same for `message.valS` (104 × 44) |
| 87, 88 | `PIC_SLIDER_TEMPO_BPM`, `PIC_SLIDER_TEMPO_BPM_LIT` | the same for `tempo.bpmS` (288 × 44) |
| 89, 90 | `PIC_SLIDER_DEVICE_BRIGHT`, `PIC_SLIDER_DEVICE_BRIGHT_LIT` | the same for `device.brightS` (168 × 44) |
| 91 | `PIC_SLIDER_ROW` | page `ampParam`: the rows' sliders' track (`s%d.pic`, 156 × 34: the ground with the empty track). Round 1 of 1.6 had `valS`'s track at this id |
| 92 | `PIC_SLIDER_ROW_PASSED` | the part passed of a row that is not selected (`s%d.pic1`): the track filled in the quiet colour. Round 1 had `valS`'s lit track here |
| 93 | `PIC_SLIDER_ROW_PASSED_LIT` | the same for the selected row: filled orange. Send `s%d.pic1=93` with the row's selection, `=92` without |
| 94 | `PIC_SLIDER_ROW_KNOB` | the knob of a row that is not selected (`s%d.pic2`, 22 × 34): plain cream |
| 95 | `PIC_SLIDER_ROW_KNOB_LIT` | the knob of the selected row: cream with an orange dot. Send `s%d.pic2=95` with the row's selection, `=94` without |
| 96 | `PIC_AMPPARAM_TABS` | page `ampParam`: the tabs, dark (a quiet frame on the ground). Send it as `t%d.picc=96` |
| 97 | `PIC_AMPPARAM_TABS_LIT` | the same, lit: an orange frame round a deep orange body, the tab shown |
| 98 | `PIC_AMPPARAM_TABS_NONE` | the same place, the header's ground only: a blank slot, for the tabs beyond a block's modes (`t%d.txt=""` with it) |

65–67 and the sheets of pages 21–23 (59–64) are made by `tools/nextion-hmi/dev/pedal-1.3/amplifire.ts`, which also drew the sheets of `menu` (0, 1) again for its eighth tile; it can be run again on its own result (`node driver.mjs amplifire.ts IN.HMI OUT_DIR` in that folder) and changes nothing then. 34 and 35 are drawn from the sheets of their pages by the build script, not by the Display pane: when the loop tiles of `loops` or the bottom row of `message` are moved or restyled, they have to be made again. 36 and 37 are drawn by the keyboard's script (see "Page 12 `keybdA`"), which then draws the keyboard's sheets over them. 44–52 and 57 are drawn over the sheets of `main`, `perfUser`, `assign` and `flow` by `tools/nextion-hmi/dev/pedal-1.2/views.ts`, which also draws 53, 54 and 58 and then the sheets of `flow` and `perfLoops` over them (as the keyboard's script does for its page), which can be run again on its own result: after the preset tiles of `main`, the tiles of `perfUser`, or the type buttons, PICK or MOMENTARY of `assign` are moved or restyled, or after a change of the theme, run it again (`node driver.mjs views.ts IN.HMI OUT_DIR` in that folder). It keeps every id and sends a picture only when its pixels changed.

71–78 are made by `tools/nextion-hmi/dev/pedal-1.5/looper.ts` (73 and 74 are the position bar's own pictures, a meter block of the Display pane); it can be run again on its own result (`node driver.mjs looper.ts IN.HMI OUT_DIR` in that folder, `WEB_EDITOR` naming the web editor whose Display pane it bundles) and changes nothing then. The red and yellow bodies are the theme's danger and warning colours part of the way from the page's ground (60 % and 50 %), not the outline toggle's own deep shade, which was too dark to tell red from yellow from standing height; the cream names keep a contrast of about 6 on red and 4 on yellow.

68–70 are drawn by `tools/nextion-hmi/dev/pedal-1.4/nam.ts`, which also draws 52 and the sheets of `assign` (42, 43) and `types` (28, 29) again; it can be run again on its own result (`node driver.mjs nam.ts IN.HMI OUT_DIR` in that folder). LEARN, its line and the three NAM tiles are not blocks of the Display pane: they lie over other parts (`bankT`, `loopsT`, the steppers), so they show pictures of their own rather than the page's sheets.

79–98 are made by `tools/nextion-hmi/dev/pedal-1.6/sliders.ts`, which also draws the sheets of `tempo` (18, 19) and `device` (20, 21) again over 79–81, and those of `ampParam` (61, 62) and its background (66, without the rows) again for its new rows; it can be run again on its own result (`node driver.mjs sliders.ts IN.HMI OUT_DIR` in that folder, `WEB_EDITOR` naming the web editor whose Display pane it bundles) and changes nothing then. The sliders are Nextion Slider components with pictures of their own (background `sta` 2, cursor `psta` 1), not blocks of the Display pane, which can draw a slider but not yet build one. A slider's two pictures are its piece of its tile on the page's normal sheet with the art code's slider track drawn over it, so when the tiles of `numT` or `valT` (`message`), the rows of `ampParam`, or the BPM or BRIGHTNESS tile are moved or restyled, or the theme changes, run it again. The pictures of `ampParam`'s row sliders and knobs serve all five rows, so they are quantised without the dither pattern. Each slider lies on a piece of its tile's body that is one colour (the script refuses to draw otherwise), so the knob's picture, which is opaque, fits wherever the knob stands, and nothing of what was in the slider's place shows round it.

The firmware uses the constant names, never the numbers: they are whatever the build gave.

### Kind looks

A tile of `main` (`loop0`–`loop7`) or of `perfUser` (`fs0`–`fs7`) stands for a plain preset, a loop or a rack preset. The firmware says which with the tile's `picc`, as it already does for lit and dark: one of six numbers per page.

| the tile is | dark | lit | how it looks |
|---|---|---|---|
| a plain preset, an empty slot, a function | the page's normal sheet (`main` 2, `perfUser` 40) | the page's lit sheet (3, 41) | a raised plate; lit, an orange frame |
| a loop | `PIC_MAIN_LOOP` / `PIC_VIEW_LOOP` | `PIC_MAIN_LOOP_LIT` / `PIC_VIEW_LOOP_LIT` | a flat tile in a green frame; lit, a bright green frame around a deep green tile, as a loop that is on looks on `main` and `perfLoops` |
| a rack preset | `PIC_MAIN_RACK` / `PIC_VIEW_RACK` | `PIC_MAIN_RACK_LIT` / `PIC_VIEW_RACK_LIT` | the raised plate of a preset in a quiet cream frame; lit, a heavy cream frame (4 px, twice the others') around a lighter body |

All three use colours of the theme only: orange (accent), green (positive) and cream (text). Since revision 7 nothing in a tile takes room from its name: the icon tabs in the corner, and the cream band of a lit rack preset, are gone. Lit and dark and the three kinds are told by frame and body, which read from two metres; the icons did not. `screens/00-main-kinds.png` and `screens/18-perfUser-kinds.png` show every look side by side, `screens/00-main-demo.png` and `screens/18-perfUser-demo.png` a song.

- The live text keeps its place and its colour: the design colour (cream, 63322) reads on all six looks, so `.pco` need not be sent. Its font is the firmware's to choose (see "Fitted fonts").
- The tiles are global, so a tile keeps its picture when the user comes back to the page. Send `picc` for all eight whenever what they stand for may have changed (a bank change, another view, an edited link), not only when a state changes.
- Nothing on the display writes `loop%d.picc` or `fs%d.picc`: the tiles have no pressed look of their own.
- **Blink on `main` works with every one of the six pictures, and the firmware does nothing differently.** The blink timer writes only `loop%d.aph` (the tile's opacity, 30 to 127) and never `picc`, so a blinking tile keeps its kind. What it fades towards is the page's background, which is the normal sheet: at the low point of a pulse a loop or rack tile shows mostly the plain dark preset tile under it, and its frame comes back as it brightens. When its bit of `blink.val` is cleared the timer puts the tile back to full opacity within 50 ms (tried in the simulator with the large tiles: `get loop1.aph` answers 127).

The project has no other pictures.

Text colours (RGB565) that the firmware may set with `.pco`:

| Value | Colour | Used for |
|---|---|---|
| 63322 | cream | normal text |
| 50580 | — | label of a loop toggle, and of a loop on `main` that is clean (the design colour of `r%d` and `ls%d`) |
| 64325 | orange | label of a loop on `main` that is dirty (`r%d.pco`); accent (the design colour of `pInf1`) |
| 42161 | muted | not applicable (`-` in a field of `message`); the design colour of the captions `numL`, `valL`, `chanL` |

### Fitted fonts

On the view pages a tile's text is not in one fixed font any more. The project holds a family of eight fonts, DIN Condensed Bold from 24 to 108 pixels, and **the firmware picks, per tile and per text, the largest of them in which that text fits the tile**: it sends `NAME.font=<id>` before the text whenever the font differs from the one the tile has. `L1` fills its tile; `HUMBUCKR` is as large as eight letters can be.

| font | id | height | capitals | `L1` | `LEAD` | `DRIVE` | `CRUNCH 2` | `HUMBUCKR` | `DOWNTOWN` | eight W |
|---|---|---|---|---|---|---|---|---|---|---|
| dinc24 | 8 | 24 | 15 px | 16 | 34 | 40 | 67 | 75 | 80 | 104 |
| dinc31 | 9 | 31 | 19 px | 22 | 46 | 53 | 90 | 100 | 106 | 136 |
| dinc37 | 10 | 37 | 23 px | 26 | 54 | 62 | 105 | 117 | 123 | 160 |
| dinc44 | 11 | 44 | 28 px | 30 | 63 | 73 | 124 | 140 | 146 | 184 |
| dinc54 | 12 | 54 | 34 px | 36 | 77 | 90 | 152 | 173 | 181 | 232 |
| dinc66 | 13 | 66 | 41 px | 44 | 93 | 108 | 182 | 207 | 217 | 280 |
| dinc80 | 14 | 80 | 50 px | 53 | 111 | 130 | 221 | 249 | 262 | 336 |
| dinc108 | 15 | 108 | 68 px | 72 | 152 | 177 | 298 | 338 | 355 | 456 |

(The widths are in pixels: the sum of the characters' advances, which is how the display measures a line.)

**The two files for the firmware**, `nextion_fonts.h` and `nextion_fonts.cpp`, are written by `views.ts` from the very fonts in the project: `FIT_FONTS[]` (id, height and the advance of each character 0x20–0x7E, smallest font first), `FIT_FONT_COUNT`, and the boxes:

| box | W | H | where | so, for example |
|---|---|---|---|---|
| `FIT_MAIN_PRESET` | 106 | 81 | `main` `loop0`–`loop7` (120 × 89) | `L1` dinc80, `LEAD` dinc66, `DRIVE` dinc54, `CRUNCH 2` dinc37, `HUMBUCKR` dinc31 |
| `FIT_MAIN_BANK` | 182 | 32 | `main` `pInf1`, the bank name | always dinc31; dinc24 for a name wider than 182 px, which no name of 8 characters is |
| `FIT_LOOPS_TILE` | 106 | 109 | `perfLoops` `fs0`–`fs6` (120 × 117) | `L1` dinc108, `LEAD` dinc66, `DRIVE` dinc54, `CRUNCH 2` dinc37, `HUMBUCKR` and `DOWNTOWN` dinc31, eight W dinc24 |
| `FIT_LOOPS_HALF` | 106 | 44 | `perfLoops` `fs7`, `fs7s2` (120 × 52) | `S1`, `LEAD`, `DRIVE` dinc44, `CRUNCH 2` dinc37, `HUMBUCKR` dinc31 |
| `FIT_RACK_TILE` | 106 | 109 | `perfRack` `fs0`–`fs7` | as `FIT_LOOPS_TILE`; `012` dinc80 |
| `FIT_VIEW_TILE` | 106 | 109 | `perfUser` `fs0`–`fs7`, one line | as `FIT_LOOPS_TILE` |
| `FIT_VIEW_LINE_H` | (106) | 54 | `perfUser` `fs0`–`fs7`, each of two lines | `SAVE` over `B04 A`: dinc54 |
| (the same two) | | | `perfLooper` `fs0`–`fs7` (since 1.5): its tiles are `perfUser`'s size and also hold two lines | `LOOP`, `STOP`, `UNDO` dinc66, `CLEAR` dinc54, `RESTART` over `+DUB` dinc37 |
| (its own) | 142 | 37 | `perfLooper` `stateT` (146 × 38): the largest fitted font no taller than 37 | `PLAY`, `PLAY FULL` dinc37, `NO NAMPLIFIRE` dinc31 |

- **The rule:** a text fits a font when the font's height is not more than the box's H and the sum of its characters' widths is not more than the box's W. Take the largest font that fits; if none does, the smallest (dinc24: only a text wider than eight W can't fit it).
- **What the boxes allow for.** W is the tile's 120 px less, on each side, its margin (2), the widest frame there is (4, a rack preset that is on) and a pixel of air. H is the tile less margin and frame; a font's own line has the air: its capitals stand in the middle of the line and take five eighths of it (the fourth column of the table), with room for the descenders of g, j, p, q and y under them. Only `|` is cut by a row or two; the pedal's keyboard has no such key.
- **Two lines** (`perfUser`): one font for the whole text, the largest in which each line fits `FIT_VIEW_TILE_W` × `FIT_VIEW_LINE_H`. The display places the two lines as one block in the middle of the tile and starts both at the block's left edge: the shorter line is not centred under the longer one (`SAVE` stands 4 px left of the middle over `B04 A`). To centre it, the firmware can put spaces in front of the shorter line: the table has the width of a space.
- **The font a tile has before the firmware sent one** is its design font: dinc54 on `main` `loop%d`, dinc31 on `pInf1`, dinc44 on `perfLoops` `fs%d` and `fs7s2`, dinc80 on `perfRack` `fs%d`, dinc66 on `perfUser` `fs%d`, dinc44 on `perfLooper` `fs%d` and dinc37 on its `stateT` (both local: the page loads with them). The other tiles are global: after that a tile keeps the font it was sent, also across page changes, until the display is powered off.
- Texts outside these boxes keep their fixed fonts: the loops of `main` (`r0`–`r8`, din20 in 96 px), the strips of the view pages (but `perfLooper`'s `stateT`; its `timeT` keeps dinc31, in which `9:59.9 / 9:59.9` is 131 px of its 132), and every setup page (the name fields of `preset` and `loopNames`, `pick` and the bank name of the setup pages are din24 or din28, in which 8 capitals fit their places).

**Proved in the editor's simulator, with the real fonts** (`.font` set at run time, then the text, as the firmware does):

- on each kind of tile, `L1`, `LEAD`, `DRIVE`, `CRUNCH 2`, `HUMBUCKR` and `DOWNTOWN` in the font the table gives: every one inside its frame, centred both ways, lit and dark, on all three kind looks;
- each of them one size up: over the frame (`LEAD` in dinc80 is 111 px, `DRIVE` in dinc66 108), cut at the tile's edge (`CRUNCH 2` in dinc44, `DOWNTOWN` in dinc37 on `perfLoops`) or broken into two lines (`CRUNCH` / `2`, `DOWNTOW` / `N` on `perfUser`, whose tiles wrap);
- the widths themselves: on `perfUser`, whose tiles are 120 px and wrap, texts of exactly 119 and 120 px by the table stay on one line and texts of 121 and 122 px break, in dinc31, dinc37 and dinc54 alike.

The fonts were made with the Display pane's font generator from the DIN Condensed Bold that macOS has, by `views.ts`, which adds a font only when the project lacks one of that name. To change the family (other heights, another face), change the list there and run it; fonts are appended, and the two files follow.

Both loop label colours read on both looks of a loop toggle on `main` (contrast ratio, as on the display's RGB565 colours): orange 64325 is 6.5:1 on the dark tile and 5.2:1 on the lit (green) tile, 50580 is 9.2:1 and 7.3:1.

## Page 0 `main`: performance

The bank's eight presets along the top and the bottom, over and under their footswitches: `loop0`–`loop3` at the top, `loop4`–`loop7` at the bottom, 120 × 89 each (they were 52 high until revision 7). Between them, from top to bottom:

- the bank row, 38 px: bank down, the bank tile, bank up, tempo/tap, NEXT VIEW, Edit, menu (`↓ | 04 NEW SONG | ↑ | 120 | ▶| | ✎ | ≡`). The bank tile is one tile made of two texts: the bank number (`pInf0`) at its left and the bank name (`pInf1`) at its right;
- the 9 rack loops and Save in two rows of 28 px, five to a row (`r0`–`r4`; `r5`–`r8` and Save).

The live components are global (vscope 1), so they keep what the firmware sent when the user comes back from a setup page. `screens/00-main-demo.png` shows the page in a song.

| id | name | what | touch | firmware sends |
|---|---|---|---|---|
| 1 | pInf0 | bank number, left part of the bank tile (max 10; 40 px wide in din32, so 2 characters show) | — | `pInf0.txt="04"` |
| 2 | pInf1 | bank name, orange, right part of the bank tile (max 10; 190 px wide since revision 7, with the width LOOPS and RACK had). A fitted font: box `FIT_MAIN_BANK` | — | `pInf1.font=<id>` when it changes, then `pInf1.txt="VERSE"`. `pInf1.pco=42161` (quiet) while the active preset is in another bank than the one shown, `=64325` otherwise |
| 3 | edit | Edit button (pencil), in the bank row | none: the display opens `preset` | — |
| 4, 5 | free | (`perfL` and `perfR`, LOOPS and RACK, until revision 7) | — | — |
| 6 | bankUp | ↑ | release | — |
| 7 | bankDown | ↓ | release | — |
| 8 | perfU | NEXT VIEW (▶\|), in the bank row, between the tempo and Edit: the one button for the views | release | nothing to show: it has no lit mark any more. On a touch the firmware does what a 7 + 8 tap does: the next view of the flow, or the flow editor (`page flow`) when the flow has one block |
| 9 | free | (was PAGE_RIGHT) | — | — |
| 10 | menu | ≡ | none: the display opens `menu` | — |
| 11–15 | r0–r4 | rack loops 1–5, 96 × 28 | release (L0–L4): toggles that live loop | `r%d.picc=3` on, `r%d.picc=2` off; `r%d.pco=64325` (orange) while the loop is dirty, `r%d.pco=50580` while it is clean; `r%d.txt="DELAY"`: the loop's name (max 8, din20, not fitted: `HUMBUCKR` is 89 px of the 96; an empty name is sent as `L1`…`L7`, `S1`, `S2`) |
| 16 | save | Quick Save: database icon and SAVE side by side, 96 × 28, at the end of the second row of loops; global | release | `save.picc=3` (lit, orange: there are dirty loops and a valid save target), `save.picc=2` (dark) otherwise. See "Quick Save" |
| 17–20 | r5–r8 | rack loops 6, 7, channel 1, channel 2 | release (L5–L8) | same as r0–r4 |
| 21–28 | loop0–loop7 | the bank's presets A–H (max 8; 120 × 89). A fitted font: box `FIT_MAIN_PRESET` | release (P0–P7): fires the preset as a tap of its footswitch does | `loop%d.font=<id>` when it changes, then `loop%d.txt`: the preset's toggle name while it is an On/Off preset that is on and its toggle name is not empty, else its preset name. `loop%d.picc=3` for the active Scene preset and for every On/Off preset that is on, `loop%d.picc=2` for the others. **A linked preset** shows its target's name, and its `picc` is one of the four kind pictures: `PIC_MAIN_LOOP` / `PIC_MAIN_LOOP_LIT` for a loop that is off / on, `PIC_MAIN_RACK` / `PIC_MAIN_RACK_LIT` for a rack preset (see "Kind looks") |
| 29 | blink | mask, global | — | `blink.val=N`: bit i pulses `loop<i>` (0–7) |
| 30–33 | aphV, comp, rising, blink_timer | blink engine | — | — |
| 34 | tap_timer | beat timer (runs; `tim` 500) | — | `tap_timer.tim=<ms per beat>` (≥ 50), `tap_timer.en=0/1` |
| 35 | tapOff | ends each flash after 100 ms | — | — |
| 36 | pInf2 | tempo display and TAP pad (max 6; 50 px wide, 3 digits show) | press (TAP_BTN) | `pInf2.txt="120"` (BPM). It flashes lit for 100 ms on every `tap_timer` tick |

The components that report a touch report it on release only, except TAP (press only). `save` and the loop toggles show only what the firmware sends: touching them changes nothing on the display by itself. The buttons of the bank row are 40 px wide and 38 high. The page sets `sys1=0` when it loads.

Design texts: the presets show `Preset`, the loops `L1`…`L7`, `S1`, `S2` (the web editor's default loop names), the bank `00` / `BANK`, and the tempo `120`. Save's SAVE is drawn into the pictures.

## Presets and the rack

What page 0 shows follows these rules (the rack contract of 2026-11-29). The pedal owns the state; the display only shows what it is sent.

**Press again.** Every preset has a mode, chosen on page `preset` (`pmode`) and kept in the preset's options byte: Scene (0, the default, and what every existing preset is) or On/Off (1).

- Scene: a press fires the preset's Press messages and makes it the active preset. Pressing it again fires it again and puts the loops back to its saved scene; changes made by hand are dropped. A Scene with no Loops or Rack message on Press has no loops of its own: pressing it turns all 9 loops off, so it never keeps the loops of the preset before it. To make a Scene leave the loops alone, give it a Loops message with every loop on "keep".
- On/Off: the first press fires its Press messages and turns it on. The pedal records `before` (the loops before the press) and `changed` = `before` XOR `after`. A second press turns it off: the loops in `changed` go back to `before`, and its 2nd press messages (action 6) fire. If another preset changes one of its `changed` loops, it goes dark without sending anything. Loops touched by hand don't count.
- A rack preset message (TC PC) applies like a Loops message whose 9 entries are SET or UNSET.

**Loops.** Loop messages apply in slot order: UNCHANGED keeps a loop, SET turns it on, UNSET off, TOGGLE flips it. After all messages of a press the pedal sends one CC pair (CC 23, CC 24 on channel 15), and only if the loops changed. The pedal is the authority for the loop state. A bank change sends nothing. The live loops, the bank, the active preset and the on-flags are kept and restored at power-on, followed by one CC pair.

**Dirty loops.** `after` is the loop state right after the last fire or save of the active preset. A loop whose live state differs from `after` is dirty.

**What `main` shows:**

| What | firmware sends |
|---|---|
| a live loop on / off | `r%d.picc=3` / `r%d.picc=2` |
| a loop dirty / clean | `r%d.pco=64325` (orange) / `r%d.pco=50580` |
| the loop names | `r%d.txt="DELAY"`; an empty name as `L1`…`L7`, `S1`, `S2` |
| presets lit | `loop%d.picc=3` for the active Scene preset and for every On/Off preset that is on; `loop%d.picc=2` for the others |
| preset texts | `loop%d.txt`: the toggle name while the preset is an On/Off preset that is on and the toggle name is not empty; else the preset name |
| Save | `save.picc=3` while there are dirty loops and Save has a preset to write to (below); `save.picc=2` otherwise |

### Quick Save

`save` (id 16, release) writes the live loops into the active preset, which is always a Scene: an On/Off preset is an overlay and never becomes the active preset, so it is never the target. Save does nothing, and stays dark, when there is no active Scene or when it is in another bank than the one shown.

- What it writes: all 9 loops as SET or UNSET, except the loops that an On/Off preset which is on currently holds. Those keep their stored entry, and they are not counted as dirty.
- Where it writes, the first that applies:
  1. the Scene's first Loops (TC CC) message with action Press;
  2. the rack preset of its first Rack (TC PC) message with action Press, always all 9 loops;
  3. a new Loops message with action Press, in the first empty slot (type None);
  4. all 8 slots in use: `confirm` with only Cancel, `askT.txt="No free message on B04 A"` (see "A message with only Cancel" under page 11).
- Questions on `confirm`:
  - A Loops message that holds Keep or Toggle entries asks `Save as a full scene?` first. Holding the Save function of a user view counts as Yes to this one.
  - A rack preset that others use asks `Save rack preset 007?` with `Also changes N presets`, where N counts the other presets with a Rack message for it or linked to it, and the view slots that point to it. Holding the Save function opens this question too.
- While `confirm` is open for Save, Yes (`askB1`) saves and Cancel (`askB0`) does not; then the firmware shows the page the player was on.
- After a save no loop is dirty: `r%d.pco=50580` and `save.picc=2`.
- While an On/Off preset is on, the Scene stays lit and keeps pulsing if it is dirty; turning the overlay off afterwards puts its loops back and leaves the Scene clean.

The rack link stays on channel 15 (the rack hard-codes it; page `midi` shows it read-only). Loop names stay on the pedal.

## Firmware 1.2: message types, actions, footswitch modes

What the pages below show follows these rules (the 1.2 contract of 2026-11-30). Everything in "Presets and the rack" stays true unless changed here.

### Message types

A message is 17 bytes, as before. `omni` is the option byte of the new types; unused fields are 0.

| type | value | ccNumber | pcNumber | ccValue | channel | option (`omni`) | rackPreset |
|---|---|---|---|---|---|---|---|
| NONE | 0 | | | | | | |
| PC | 1 | | PC# | | ch | 1 = all channels | |
| CC | 2 | CC# | | value | ch | | |
| LOOPS | 3 | | | | | | (loops[9]: keep / on / off / toggle) |
| RACK | 4 | | | | | 0 and 1 Apply, 2 Toggle (Toggle is stored as 2) | rack preset 0–127 |
| NOTE | 5 | note | | velocity 1–127 | ch | 0 Note On, 1 Note Off | |
| REALTIME | 6 | | | | | 0 Start, 1 Stop, 2 Continue | |
| DELAY | 7 | | | time in 10 ms, 1–127 | | | |
| BANK | 8 | | | bank 0–15 (Jump) | | 0 Up, 1 Down, 2 Jump | |
| PRESET | 9 | | | | | 0 Engage, 1 Toggle | target preset 0–127 |
| PC_SCROLL | 10 | | low PC | | ch | 0 Up, 1 Down | high PC |
| CC_SCROLL | 11 | CC# | low value | step 1–64 | ch | 0 Up, 1 Down | high value |
| TAE | 12 | function 0–7 | | RIG 1–10 (function 0) | | 0 Off, 1 On, 2 Toggle (functions 1–7) | |
| MODE | 13 | | | | | 0 Presets, 1 Loops, 2 Rack, 3–5 View 1–3 (second round), 6 the NAMplifire view (1.4), 7 the Looper view (1.5). The player reads it as `VIEW`: the tile on `types`, and the firmware's texts |

Defaults when a type is chosen: NOTE velocity 100; DELAY 25 (250 ms); PC_SCROLL 0 to 127; CC_SCROLL 0 to 127, step 1; TAE function 4 (DELAY), Toggle, RIG 1.

TAE functions: 0 RIG, 1 FX LOOP, 2 AMP CTL, 3 COMP, 4 DELAY, 5 REVERB, 6 SPEAKER OUT EQ, 7 LINE OUT EQ. On the display: `RIG`, `LOOP`, `AMP CTL`, `COMP`, `DELAY`, `REVERB`, `SP EQ`, `LINE EQ`.

Actions: 0 none, 1 Press, 2 Release, 3 Long Press, 4 Long Press Release, 5 Tap, 6 2nd Press, 7 Double Tap, 8 On Leave.

### What the new types do

- **Send path.** NOTE, REALTIME, PC_SCROLL, CC_SCROLL and TAE follow "send to" (DIN, USB or both) like PC and CC. The rack link stays DIN, channel 15.
- **NOTE.** Note On with the velocity, or a real Note Off (0x80, velocity 0).
- **REALTIME.** Start 0xFA, Stop 0xFC, Continue 0xFB. No channel.
- **DELAY.** The messages after it in the same fire (same preset, same action, slot order) go out `time` later. Nothing blocks meanwhile. If another fire starts while messages are waiting, they are sent at once first, in order. The rack CC pair of a fire goes out after its last message.
- **BANK.** Runs after the other messages of the fire. Up and Down step the shown bank as `bankUp` and `bankDown` do (wrapping 0–15); Jump selects bank `ccValue`. Nothing is sent to the rack.
- **PRESET.** Engage: as if the target's footswitch were pressed, except that an On/Off target that is on stays on. Toggle: exactly as a press. PRESET messages inside the target are ignored. The target becomes the active preset.
- **PC_SCROLL.** The pedal remembers the last PC sent on each channel (RAM). Up sends last + 1, Down last − 1; with no last value, or outside low..high, Up sends low and Down sends high.
- **CC_SCROLL.** The pedal remembers the last value per channel and CC (RAM). Up adds the step and wraps to low past high; Down subtracts it and wraps to high below low. With no last value Up sends low and Down high.
- **TAE** (BOSS WAZA Tube Amp Expander). RIG n sends Program Change n − 1 on the TAE channel; the user maps PC#1–10 to RIG1–10 in the TAE's MIDI PROGRAM MAP. Functions 1–7 send their CC with 127 (On) or 0 (Off); Toggle flips the pedal's own record of the function (RAM, off at power-on). A function whose CC is OFF sends nothing. Channel and CC numbers are set on page `tae`. Over MIDI the TAE's delay is on/off only: BOSS documents no delay time, tap or clock over MIDI.
- **MODE.** At the end of the fire, switch the footswitch mode and show its page.
- **Double Tap.** Only presets with a Double Tap message change: their press waits up to the double-tap time (300 ms unless changed; it is set on page `device`, stepper `dtap`) for a second press of the same switch. A second press in time fires only the Double Tap messages. Without one, the first press is handled as before, just later.
- **On Leave.** When another preset becomes the active preset, the On Leave messages of the one that was active fire first. A bank change alone does not count.

### Rack toggle

RACK messages with the option Toggle and the page `perfRack` share one state, kept with the pedal state: the active toggle (none, or one rack preset) and the loops before it.

- Toggling rack preset R: if R is the active toggle, the loops go back to what they were before and no toggle is active. Otherwise the loops before are remembered (unless a toggle is active already), R's loops are applied (all 9), and R is the active toggle.
- After any other change of the live loops, if they no longer equal the active toggle's loops, no toggle is active.
- RACK with Apply works as before, and clears the active toggle unless the loops equal it.

### Footswitch modes

Presets (page `main`, as before), Loops (page `perfLoops`), Rack (page `perfRack`) and, since the second round, View 1–3 (page `perfUser`). The mode is the last of these pages that was shown, or what a MODE message set; setup pages don't change it. It is kept with the pedal state: at power-on the display shows `main` and the firmware sends the page of the stored mode.

- **Loops mode.** Switches 1–7 toggle L1–L7 on press. Switch 8, released before the long-press time, toggles S1 on release; held for the long-press time it toggles S2 at that moment. These are changes by hand, as touching a loop on `main` is.
- **Rack mode.** Switch i toggles rack preset `rackPage * 8 + i` on press (see "Rack toggle"). `rackPage` (0–15) is changed on `perfRack`.

How the display takes part:

- The views are chosen through the flow. `viewT` on the three view pages and `perfU` on `main` report their release, and the firmware does what a 7 + 8 tap does: it sends the page of the next view of the flow (`page main`, `page perfLoops`, `page perfRack`, `page perfUser`), or `page flow` when the flow has one block. Until revision 7 the view pages had a button for every view (`modeS0`–`modeS3`, `viewS0`–`viewS2`) and `main` had LOOPS and RACK; a view that is not in the flow can no longer be reached by touch from a view page, on purpose.
- Since the second round there are three more modes, View 1 to View 3 (`FOOTSWITCH_MODE` 3–5), all shown on page `perfUser`: each of the 8 switches is a preset, a preset of the shown bank, a loop, a rack preset or a function, as the view's slots say. Which of the three is shown is in `viewT` (`VIEW 2`).
- Since 1.4 the NAMplifire view (`FOOTSWITCH_MODE` 6) is a fourth view on `perfUser`; since 1.5 the Looper view (7) has a page of its own, `perfLooper` (page 24): its switches are fixed, the NAMplifire's looper.
- **The view flow** (revision 6). The player builds an ordered list of views, the flow: `PRESETS → VIEW 3 → LOOPS`. It holds 1 to 8 blocks, the first is always Presets, and a view may be in it more than once. 7 + 8 steps through it. It is built on page `flow`, by foot or by touch. This replaced "swap to the view shown before" and "hold to browse".
- **Pairs** (revision 6b). Two neighbouring switches pressed together are a pair:

  | pair | tap | held |
  |---|---|---|
  | 7 + 8 | forward: the next view of the flow, from the last to the first. With a flow of one block: opens the flow editor | 1 second: the flow editor opens (page `flow`) |
  | 5 + 6 | back: the view before in the flow, from the first to the last. With a flow of one block: nothing | 1 second: Presets, the first block of the flow |
  | 1 + 2 | bank down; rack page down in the Rack view; nothing in the Loops view, and no pair at all in the Looper view (1.5), where switch 1 is CLEAR | repeats every 400 ms |
  | 2 + 3 | bank up; rack page up; no pair in the Looper view | repeats every 400 ms |
  | 6 + 7 | no job: both switches do their own | |

  In the flow editor the pairs mean something else: 7 + 8 is DONE, 5 + 6 undoes the last block, and 1 + 2 and 2 + 3 have no job (see "Page 20 `flow`"). With pairs turned off (`pairs` on `device`) no pair does anything; the flow editor is still reached by touch.
- The display no longer says where a 7 + 8 tap goes (the text `swapT` and the lit mark on `main` went with revision 7: they only repeated what the feet do). Each view page names the view that is shown, in `viewT`.
- Home on a setup page opens the page of the view the footswitches are in (`page sys1`), and doesn't put them in Presets mode. Until revision 5 it opened `main`.
- `menu` on a performance page opens `menu` by itself, and back on `menu` returns to the performance page it came from (`page sys1`), so a visit to the setup pages keeps the mode. For a view the firmware has to send which view again when `66 12` arrives (`perfUser` is one page for all three).

## Page 1 `menu`: setup home

Nothing for the firmware except the `66 01` report. Eight tiles since the AmpliFIRE pages: Presets, Rack presets, Loop names and View flow above, MIDI, Tempo, Device and AmpliFIRE below, 120 px each. Until then the bottom row was MIDI, Tempo and Device at 160 px (seven tiles since revision 6; there were six, three to a row). `mMidi`, `mTempo` and `mDevice` kept their ids, names, looks and events: only their x and width changed: `mMidi` at x 0 is 120 wide instead of 160, `mTempo` moved from x 160 to 120 and `mDevice` from 320 to 240, both 120 wide instead of 160. `screens/01-menu.png` shows the page now; the backup of the display before this change has the old one.

| id | name | goes to |
|---|---|---|
| 1 | back | the performance page shown last: `page sys1` (main, perfLoops, perfRack or perfUser) |
| 2 | top | (header "SETUP") |
| 3 | home | the performance page shown last: `page sys1`, as back |
| 4 | mPresets | presets |
| 5 | mRack | rack |
| 6 | mLoops | loopNames |
| 7 | mMidi | midi |
| 8 | mTempo | tempo |
| 9 | mDevice | device |
| 10 | mFlow | VIEW FLOW: `flow`, the editor of the view flow. The display opens it by itself; the firmware learns of it from `66 14` |
| 11 | mAmp | NAMPLIFIRE (AMPLIFIRE until 2026-12-13): `amp`. The display opens it by itself (`page amp`); the firmware learns of it from `66 15` |

## Shared chrome of pages 2–10, 15–17 and 19

| id | name | what |
|---|---|---|
| 1 | back | ← one level up (see "Navigation"); does not report |
| 2 | top | header with the page title, drawn into the art |
| 3 | home | ⌂ to the view page shown last: `page sys1` (it was `page main` until revision 5); does not report |

On `assign` (19) back and home look the same but only report their release; the firmware sends the page.

Some headers also have live fields named `topF0` and `topF1` (max 10, din20 font; max 12 on `types` and `pick`, 16 on `assign`). The tables list them.

## Page 2 `presets`: bank and preset library

| id | name | touch | firmware sends / meaning |
|---|---|---|---|
| 5, 6 | bankM, bankP | press and release | previous / next bank. Repeat while held is the firmware's choice: it gets press and release |
| 7 | bankT | — | `bankT.txt="04"` (max 10) |
| 9 | bankName | keyboard: `23 02 09 <text>` | `bankName.txt="VERSE"` (max 8, global). The firmware writes the bank name into all 8 presets of the bank |
| 21 | bankNameK | — | the hotspot over the tile of `bankName` that opens its keyboard; reports nothing |
| 10–17 | pre0–pre7 | release | `pre%d.txt="CLEAN"` (max 8); the preset to edit or copy `pre%d.picc=5`, others `=4` |
| 18 | copy | release | copy the selected preset to the clipboard |
| 19 | paste | release | paste over the selected preset. Ask first with `confirm` |
| 20 | edit | none | the display opens `preset` for the selected preset |

## Page 3 `preset`: edit a preset

| id | name | touch | firmware sends / meaning |
|---|---|---|---|
| 4 | topF0 | — | caption PRESET: `topF0.txt="B04 A"` |
| 5 | topF1 | — | caption STATE: `topF1.txt="EDITED"`, or `""` when saved |
| 7 | pname | keyboard: `23 03 07 <text>` | `pname.txt="CLEAN"` (max 8, din24, global). Caption NAME |
| 9 | tname | keyboard: `23 03 09 <text>` | `tname.txt="BOOST"`: the toggle name (max 8, din24, global). Caption ON/OFF NAME: it is what `loop%d` shows on `main` while this preset is an On/Off preset that is on, and Scene presets don't use it. Optional: `tname.pco=42161` (dimmed) while the mode is Scene, `tname.pco=63322` while it is On/Off |
| 10–17 | msg0–msg7 | release; the display also opens `message` | `msg%d.txt="PC 12"` (max 12): a summary of message 1–8, e.g. `PC 12`, `CC 7=127`, `LOOPS`, `RACK 012`, `RACK 012 T` (toggling), `TAP`, `-`, and for the 1.2 types `NOTE 60`, `NOTE OFF 60`, `START`, `DELAY 250ms`, `BANK +`, `BANK -`, `BANK 04`, `ENG B04 A`, `TGL B04 A`, `PC SCR +`, `CC7 SCR -`, `TAE DELAY`, `TAE RIG 3`, `VIEW LOOPS`. The font is din20 since 1.2 (it was din24), so that 12 capitals fit the 120 px tile |
| 18 | revert | release | throw the edits away. Ask first |
| 19 | save | release | write the preset to FRAM (its options byte, the mode, included) |
| 21 | link | release | the link button, text half: `link.txt="NO LINK"`, `"LOOP 3 DRIVE"`, `"RACK 012"` (max 14, din24; 14 capitals fit its 176 px: `LOOP 3 HUMBUCK` is 162). On a touch the firmware opens `assign` for the edited preset's link. The link is an edit like the others: Save stores it, Revert restores it |
| 22 | linkI | — (see below) | the link button, arrow half (36 px), static |
| 20 | pmode | release | "Press again": SCENE or ON/OFF, the two drawn side by side with the chosen one lit. Each release switches the edited preset's mode (an edit like the others, kept in RAM until Save). Show it: Scene `pmode.picc=6`, On/Off `pmode.picc=7`. The display changes nothing by itself; send it on every `66 03` |
| 23, 24 | pnameK, tnameK | — | the hotspots over the tiles of `pname` and `tname` that open their keyboard; they report nothing |

The second row is NAME (`pname`), PRESS AGAIN (`pmode`) and ON/OFF NAME (`tname`), in that order. The bottom row is the link button (212 px), Revert (124 px) and Save (144 px); Revert and Save were 200 px each.

**The link button** is two components side by side that look like one button, as LOOPS / PICK on `message`: `link` and `linkI`. A touch on either half arrives as `65 03 15 00` (id 21, release): `link` reports it, and `linkI` sends the same bytes itself (`printh`), so id 22 never arrives. Both halves light while the button is touched, by themselves (`picc` 7, then 6). The firmware only sends `link.txt`.

The firmware keeps edits in RAM until Save. If a `66` arrives from another page while there are unsaved edits, it should open `confirm` ("Save changes?").

## Page 4 `message`: edit one of the 8 messages

The firmware knows which message from the `msg%d` touch on page 3. From top to bottom: the action row, the type row, three steppers with a caption each, and the bottom row (option, LOOPS / PICK, Clear).

| id | name | touch | firmware sends / meaning |
|---|---|---|---|
| 4 | topF0 | — | caption MESSAGE: `topF0.txt="B04 A M3"` (max 10 here; the same field on `types` holds 12) |
| 6–11, 33, 40 | actS0–actS5, actS6, actS7 | release | Action: 0 Off, 1 Press, 2 Release, 3 Long, 4 Long up, 5 Tap, 6 2nd press (drawn `2ND`), 7 Double Tap (drawn `2X TAP`). Eight segments in one track, in this order |
| 41 | actS8 | release | Action 8, On Leave: a button of its own at the right of the track, drawn `LEAVE` |
| 13–17 | mtypeS0–mtypeS4 | release | Type: 0 None, 1 CC, 2 PC, 3 Loops, 4 Rack. Five segments in one track |
| 34 | mtypeX | release | Every other type: a button at the right of the type track. The firmware opens `types`. `mtypeX.txt="MORE"` while the type is one of the five, else the type's label (`"NOTE"`, `"START-STOP"`, `"PC SCROLL"`, …; max 12, din20, 10 capitals fit); `mtypeX.picc=9` lit, `=8` normal |
| 19, 20 | numM, numP | press and release | first field − / + |
| 21 | numT | — | `numT.txt="12"` (max 10, din24, 96 px: `LINE EQ`, `1270ms`, `B04 A` fit); `"-"` with `numT.pco=42161` when it does not apply, `numT.pco=63322` when it does |
| 35 | numL | — | its caption: `numL.txt="NUMBER"`, `"NOTE"`, `"LOW PC"`, `"PRESET"`, `"TIME"`, `"FUNCTION"`, `"BANK"`; while `numS` shows, with the value: `"TIME 350ms"` (max 16 since 1.6, it was 10; din13, centred in 172 px: 16 of its widest character, W, are 144 px) |
| 23, 24 | valM, valP | press and release | second field − / + |
| 25 | valT | — | `valT.txt="127"` (max 10, din24, 112 px: a name of 8 capitals fits) |
| 36 | valL | — | its caption: `valL.txt="VALUE"`, `"VELOCITY"`, `"HIGH PC"`, `"STEP"`, `"NAME"`, `"RIG"`; while `valS` shows, with the value: `"VALUE 127"`, `"VELOCITY 90"`, `"STEP 4"` (max 16 since 1.6, it was 10; din13, centred in 188 px) |
| 27, 28 | chanM, chanP | press and release | MIDI channel, shown 1–16, stored 0–15 |
| 29 | chanT | — | `chanT.txt="1"` (din24, 44 px) |
| 37 | chanL | — | its caption: `chanL.txt="CHANNEL"` (max 10) |
| 30 | omni | release | the option button, icon half (44 px). Each release moves to the next option of the type. `omni.picc=9` when the option is not the first one (PC: all channels), `=8` otherwise |
| 38 | omniT | — (see below) | the option button, text half: `omniT.txt="ALL CH"`, `"APPLY"` / `"TOGGLE"`, `"NOTE ON"` / `"NOTE OFF"`, `"START"` / `"STOP"` / `"CONTINUE"`, `"UP"` / `"DOWN"` / `"JUMP"`, `"ENGAGE"` / `"TOGGLE"`, `"OFF"` / `"ON"` / `"TOGGLE"`, `"PRESETS"` / `"LOOPS"` / `"RACK"` (max 10, din24) |
| 31 | loopsBtn | release | the LOOPS / PICK button, arrow half (44 px). It no longer opens `loops` by itself. Firmware: LOOPS → `sys0=4`, then `page loops`; RACK → `pick` for rack presets; PRESET → `pick` for presets |
| 39 | loopsT | — (see below) | the LOOPS / PICK button, text half: `loopsT.txt="LOOPS"` or `"PICK"` (max 8, din24) |
| 32 | clear | release | reset this message to empty. Ask first |
| 42 | optSync | — | a timer (50 ms) that gives `omniT` the picture of `omni`. Nothing to send |
| 43 | namP | release | a NAM message's parameter (max 24, din24, 172 px; 16 capitals fit), in the place of `numM`, `numT` and `numP`: `namP.txt="DELAY WET LEVEL"`. A touch picks another (the firmware opens `amp`) |
| 44 | namA | release | its value A, or the step of a STEP message (max 24, din24, 188 px), in the place of `valM`, `valT` and `valP`: `namA.txt="30 %"`, `"+5 %"`. A touch opens `ampParam` to change it |
| 45 | namB | release | its value B (a TOGGLE message; max 24, din24, 120 px), in the place of `chanM`, `chanT` and `chanP`: `namB.txt="80 %"`, else `"-"` with `namB.pco=42161`. A touch opens `ampParam` to change it |
| 46 | numS | the slider message: `25 04 2E <event> <lo> <hi> FF FF FF` | since 1.6: a slider over `numT`'s tile, between − and + (42, 168, 88 × 44; design range 0–127, `val` 25). Shown instead of `numT` for Delay's time, 1–127 in steps of 10 ms: `numS.minval=1`, `numS.maxval=127`, `numS.val=35`, `numL.txt="TIME 350ms"`, then `vis numT,0`, `vis numS,1`. Hidden as the page loads |
| 47 | valS | the slider message: `25 04 2F <event> <lo> <hi> FF FF FF` | since 1.6: the same over `valT`'s tile (214, 168, 104 × 44; design 0–127, `val` 100), shown instead of `valT` for CC's value (0–127), a Note On's velocity (1–127; a Note Off shows `valT` `-` as before) and CC scroll's step (1–64). Hidden as the page loads |
| 5, 12, 18, 22, 26 | act, mtype, num, val, chan | — | art only |

**The action row and the type row.** The display lights the touched one and darkens the others by itself: all nine of `actS0`–`actS8`, and `mtypeS0`–`mtypeS4` (touching one of the five also darkens `mtypeX`; touching `mtypeX` changes nothing). To show a value send `.picc=9` to the chosen one and `.picc=8` to the others, `actS8` and `mtypeX` included.

**The two buttons with a live label.** Each is two components side by side that look like one button: `omni` + `omniT`, and `loopsT` + `loopsBtn`.

- A touch on either half arrives as the button's own: `65 04 1E 00` for the option button (id 30), `65 04 1F 00` for LOOPS / PICK (id 31), on release. The text halves send those bytes themselves (`printh`); ids 38 and 39 never arrive.
- Light the option button with `omni.picc` alone: the display copies it to `omniT` within 50 ms. LOOPS / PICK lights while it is touched, by itself.
- Hide a button with both names: `vis omni,0` and `vis omniT,0`; `vis loopsBtn,0` and `vis loopsT,0`. The page's background has nothing drawn there, so nothing stays on the screen. Show them again with `,1`.
- **As it loads** (`screens/04-message-loaded.png`): `omni`, `omniT`, `loopsBtn` and `loopsT` are hidden, and `numT`, `valT`, `chanT`, `numL` and `valL` are empty. The page's preinitialize code does it (`vis omni,0` … `valL.txt=""`). So after every `66 04` send `vis` with 1 or 0 for all four hideable components, and the five texts. `chanL` (`CHANNEL`), `mtypeX` (`MORE`) and the header keep their design texts. Since 1.6 `numS` and `valS` are hidden as well (`vis numS,0`, `vis valS,0` in the same code) and `numT` and `valT` show: show a slider after every `66 04` where the message has one (below).
- The texts can be sent in any order with the pictures: the halves don't overlap.

**The sliders** (since 1.6; `screens/04-message-sliders.png`, a CC message, and `screens/04-message-delay.png`, a Delay). Where a field is an amount the slider takes the place of its text, between the same − and +: `valS` for CC's value, a Note On's velocity and CC scroll's step, `numS` for Delay's time. Numbers that name something (CC number, PC, note, channel, rack preset, bank, RIG, a preset) keep their text. Before showing a slider send its `minval`, `maxval` and `val`, and put the value into the caption (`valL.txt="VALUE 100"`, `numL.txt="TIME 350ms"`); then `vis valT,0`, `vis valS,1`. A press or a move is an edit like the steppers' (the preset is edited, its summary changes); − and + change the slider's `val` with the value. The sliders' ids are higher than the NAM tiles', so a slider left shown would lie over `namP` or `namA`: hide both sliders with the steppers.

**The NAM tiles** (`screens/04-message-nam-toggle.png`). A NAM message that sets, toggles or steps a parameter shows `namP`, `namA` and `namB` in the row of the steppers, which hide: send `vis` with 0 for the nine steppers' parts (`numM`, `numT`, `numP`, `valM`, `valT`, `valP`, `chanM`, `chanT`, `chanP`; since 1.6 also `numS` and `valS`) and then 1 for the three tiles; the other way round to go back. Hidden first, shown after: the background under the tiles is the steppers', and the tiles cover their row exactly. **As it loads** the three are hidden (`vis namP,0` … in the preinitialize code) and the steppers show. The captions stay: `numL.txt="PARAMETER"`, `valL.txt="VALUE"` (SET), `"VALUE A"` (TOGGLE) or `"STEP"`, `chanL.txt="VALUE B"` (TOGGLE) or `""`.

**The steppers** are minus, a value tile and plus since 1.2, each with its caption above (they were one-body steppers with room for three characters). The ids and names are the old ones.

Shown per type (`-` with `pco=42161` where a field is not used; − and + do nothing then):

| Type | first field | second field | channel | option button | LOOPS / PICK |
|---|---|---|---|---|---|
| CC | CC number | value, on `valS` (since 1.6) | channel | hidden | hidden |
| PC | PC number | `-` | channel | `ALL CH` | hidden |
| Loops | `-` | `-` | `-` | hidden | `LOOPS` |
| Rack | rack preset `012` | its name (read-only) | `-` | `APPLY` / `TOGGLE` | `PICK` |
| Note | note | velocity, on `valS` (since 1.6; a Note Off: `-` in `valT`) | channel | `NOTE ON` / `NOTE OFF` | hidden |
| Realtime | `-` | `-` | `-` | `START` / `STOP` / `CONTINUE` | hidden |
| Delay | time `250ms` (steps of 10), on `numS` (since 1.6) | `-` | `-` | hidden | hidden |
| Bank | bank `04` for Jump, else `-` | `-` | `-` | `UP` / `DOWN` / `JUMP` | hidden |
| Preset | target `B04 A` | its name (read-only) | `-` | `ENGAGE` / `TOGGLE` | `PICK` |
| PC scroll | low PC | high PC | channel | `UP` / `DOWN` | hidden |
| CC scroll | CC number | step, on `valS` (since 1.6) | channel | `UP` / `DOWN` | hidden |
| TAE | function `DELAY` (− and + step through the 8) | RIG `1`–`10` for RIG, else `-` | `-` | `OFF` / `ON` / `TOGGLE` (hidden for RIG) | hidden |
| Mode | `-` | `-` | `-` | `PRESETS` / `LOOPS` / `RACK` / `VIEW 1` … / `NAMPLIFIRE` | hidden |
| NAMplifire, LOAD | preset `012`, 1–128 (caption `PRESET`) | its name, once the pedal has said it (`NAME`) | `-` (caption `""`) | the operation: `LOAD`, `PRESET -`, `PRESET +`, `BLOCK OFF`, `BLOCK ON`, `BLOCK TGL`, `SET`, `TOGGLE`, `STEP` | `PICK` (with the link) |
| NAMplifire, PRESET - / + | `-` | `-` | `-` | as above | hidden |
| NAMplifire, BLOCK … | the block `DELAY` (`BLOCK`; − and + step through the blocks that have an on switch) | `-` | `-` | as above | `PICK` (with the link) |
| NAMplifire, SET, TOGGLE, STEP | the NAM tiles (above) | | | as above | `PICK` (with the link) |

With the link (`AMPLIFIRE_LINK`) PICK and the NAM tiles open the NAMplifire's pages to pick for the message: the preset on `ampList`, the block on `amp`, the parameter on `amp` and then `ampParam`, a value on `ampParam` (see "Picking for another page" under page 21). Without it they do nothing and PICK is hidden.

When Action is Tap, the type does not matter and the message uses CC number and channel. A 2nd press message is sent only when an On/Off preset is turned off by a second press (see "Presets and the rack").

## Page 5 `loops`: loop states

This page sets the loop states of a message (keep / on / off) or of a rack preset (on / off).

| id | name | touch | firmware sends / meaning |
|---|---|---|---|
| 1 | back | none | the display runs `page sys0` (4 or 6) |
| 4 | topF0 | — | caption FOR: `topF0.txt="B04 A M3"` or `"RACK 012"` |
| 5–13 | ls0–ls8 | release | `ls%d.txt="DELAY"` (the 9 loop names, max 8). Each touch moves the state on |
| 15 | hint | — | `hint.txt="Tap a loop: keep > on > off"`, or `"Tap a loop: on > off"` for a rack preset (max 32) |

Show the state of each loop:

| State | firmware sends |
|---|---|
| On | `ls%d.picc=11` and `ls%d.pco=50580` |
| Off | `ls%d.picc=10` and `ls%d.pco=50580` |
| Keep (messages only) | `ls%d.picc=34` (`PIC_LOOPS_KEEP`) and `ls%d.pco=50580` |

The three looks differ at a glance: On is a green frame around a deep green tile, Off a dark tile in a thin grey frame, Keep a raised tile in a dashed cream frame with a KEEP tab in its top left corner (`screens/05-loops-keep.png`). Until 1.2 Keep was the Off picture with a dimmed name.

## Page 6 `rack`: rack presets (128)

| id | name | touch | firmware sends / meaning |
|---|---|---|---|
| 5, 6 | rpM, rpP | press and release | rack preset 0–127 |
| 7 | rpT | — | `rpT.txt="012"` |
| 9 | rpName | keyboard: `23 06 09 <text>` | `rpName.txt` (max 8, global) |
| 11 | rpBank | keyboard: `23 06 0B <text>` | `rpBank.txt`: the rack bank name (max 8, global) |
| 12 | rpSend | release | send this rack preset's loops to the rack now (try it) |
| 14 | rpLoops | — | `rpLoops.txt="1 2 4 S1"`: the loops that are on (max 20) |
| 15 | rpLoopsH | release; the display also sets `sys0=6` and opens `loops` | — (the hotspot over the loops tile: 0, 155, 480 × 62. It began at x −1 and ended at 481 before the last round) |
| 16 | rpRevert | release | throw the edits away. Ask first |
| 17 | rpSave | release | write the rack preset |
| 18, 19 | rpNameK, rpBankK | — | the hotspots over the tiles of `rpName` and `rpBank` that open their keyboard; they report nothing |

## Page 7 `loopNames`: the 9 loop names

Fields ln0–ln8 (max 8, din24, global) hold Loop 1–7, then Channel 1 and 2. Their ids are 5, 7, 9, 11, 13, 15, 17, 19, 21, so loop index = (id − 5) / 2. Ids 22–30 are `ln0K`–`ln8K`, the hotspots over the nine tiles that open the keyboard of their field; they report nothing.

- Fill: `ln%d.txt="DELAY"`.
- Keyboard: `23 07 <id> <text>`.

The firmware stores the names, uses them for `r%d.txt` on `main` and `ls%d.txt` on `loops`, and sends them to the rack if the protocol grows a message for that.

## Page 8 `midi`: MIDI and rack link

| id | name | touch | firmware sends / meaning |
|---|---|---|---|
| 5 | thru | — | `thru.txt="OFF"` / `"ON"` (DIN in to DIN out) |
| 6 | thruH | release | toggle MIDI thru |
| 8 | sendTo | — | `sendTo.txt="DIN"`, `"USB"` or `"DIN+USB"` (where preset messages go) |
| 9 | sendToH | release | next choice |
| 11, 12 | remoteM, remoteP | press and release | channel on which CC 0–5 remote-control the pedal: OFF, 1–16 |
| 13 | remoteT | — | `remoteT.txt="16"` / `"OFF"` |
| 15, 16 | rackChM, rackChP | none: they report nothing, and are drawn without − and + | — |
| 17 | rackChT | — | shows `15` by itself (its design text). Nothing needs to be sent; `rackChT.txt="15"` is harmless |
| 18 | note | — | static: "Remote: CC 0-5 move banks and tap" |
| 19 | taeBtn | release | TAE button, at the right of the note. The firmware sends `page tae` |

The rack link channel is read-only: the rack hard-codes channel 15 (1-based), so the tile says RACK CHANNEL, FIXED and shows 15. The components keep their ids. MIDI thru, send to and the remote channel are kept in the firmware's settings.

## Page 9 `tempo`

| id | name | touch | firmware sends / meaning |
|---|---|---|---|
| 4 | bpm | — | art only: the BPM tile (0, 52, 300 × 120) |
| 5, 6 | bpmM, bpmP | press and release | tempo ±1 BPM (with acceleration if held). Since 1.6 the upper part of the tile, beside the number (2, 54 and 220, 54, 78 × 69; they were 89 × 116) |
| 7 | bpmT | — | `bpmT.txt="120"` (din40; since 1.6 above the slider: 84, 71, 132 × 52) |
| 8 | tap | press | tap tempo |
| 10 | clock | — | `clock.txt="OFF"` / `"ON"` |
| 11 | clockH | release | toggle MIDI clock out |
| 13 | beat | — | `beat.txt="500 ms"`: the beat period |
| 15 | bpmS | the slider message: `25 09 0F <event> <lo> <hi> FF FF FF` | since 1.6: the tempo on a slider across the BPM tile under the number (6, 124, 288 × 44), 30–300 BPM (design `val` 120). Always shown. A press or a move sets the tempo, as − and + do: send `bpmT.txt` and `beat.txt`. Send `bpmS.val` on every `66 09`, and with every other change of the tempo while the page shows (− and +, TAP, a preset, MIDI clock in), but not between the slider's press and its release |

**The BPM tile** since 1.6 (`screens/09-tempo.png`): one body, its caption BPM and − the number + in the upper part, the slider across the lower part (− and + were the full height of the tile). The pane's stepper block is gone from the page: the tile is drawn in picture 79 (80 with − and + pressed, for the lit sheet) under the page's sheets, and `bpm`, `bpmM`, `bpmP` and `bpmT` are plain components with their ids, names and events; − and + still light while touched, by themselves. No live component overlaps another.

## Page 10 `device`

| id | name | touch | firmware sends / meaning |
|---|---|---|---|
| 5, 6 | brightM, brightP | none | **Unused since 1.6**: 2 × 2 hotspots under `brightS`, never drawn, never touched, no code; they keep their ids and names (and so `DEVICE_BRIGHT_M`, `DEVICE_BRIGHT_P` in `nextion_ids.h`). Until 1.6 they were − and + of brightness: the display set `dim` ±10 and saved it |
| 7 | brightT | — | **Display only.** The brightness in per cent (din32): the page fills it from `dim` when it loads, and `brightS` while it is moved. Since 1.6 at the tile's right end (178, 71, 56 × 48) |
| 21 | brightS | none | **Display only** (since 1.6). A slider across the tile under its caption (6, 73, 168 × 44), 10–100 (design `val` 100). The page sets `brightS.val=dim` as it loads (preinitialize); a press and each move set `dim` and `brightT`, the release also saves it (`dims=dim`). It sends nothing, and the firmware sends it nothing |
| 9, 10 | lpressM, lpressP | press and release | long-press time in ms (proposed: 300–1500, step 50) |
| 11 | lpressT | — | `lpressT.txt="500"` |
| 17 | dtap | — | art only: the body of the double-tap stepper, caption DOUBLE TAP MS |
| 18, 19 | dtapM, dtapP | press and release | double-tap time in ms: 150–600, step 25. Built as the long-press stepper is |
| 20 | dtapT | — | `dtapT.txt="300"` (max 10, din32) |
| 13 | about | — | `about.txt="1.2"`: the firmware's version (max 24). The tile is half a row wide since the second round: 190 px for the text in din24, about 17 characters |
| 16 | pairs | release | FOOT PAIRS: OFF and ON drawn side by side under the caption, the chosen one lit, beside the double-tap stepper. `pairs.picc=21` (the page's lit sheet) while pairs are on, `=20` while they are off; send it on every `66 0A` and after each touch. The display changes nothing by itself. A page that has just loaded shows ON, the default |
| 15 | reset | release | factory reset. Ask first with `confirm`, then do what SysEx `RESET` does |

The page is three rows of two since the second round: brightness and long press (as they were), double tap and FOOT PAIRS, the firmware tile and Factory reset. The firmware tile and Factory reset had a row each before (`screens/10-device.png`).

**The BRIGHTNESS tile** since 1.6: its caption, the slider and the number at its right (where the art code's slider has its readout); − and + are gone, since a slider reaches ten steps of brightness alone (it now sets any per cent from 10 to 100). The pane's stepper block is gone from the page: the tile is drawn in picture 81 under the page's sheets, and `bright` and `brightT` are plain components.

## Page 11 `confirm`: question before anything destructive

Only the firmware opens and closes this page. Quick Save on `main` uses it too (see "Quick Save"). The sequence:

1. The firmware sends `page confirm` (or `page 11`).
2. The display sends `66 0B FF FF FF`.
3. The firmware sends the texts: `askT.txt="Save changes?"` and `askD.txt="B04 A has unsaved changes."` (each max 40).
4. The user touches Cancel (`askB0`, id 2, release) or Yes (`askB1`, id 3, release).
5. The firmware acts and sends `page <where the user was or is going>`.

The Yes button is drawn red (danger). Use the page for: paste over a preset, revert, clear a message, factory reset, and leaving a preset or rack preset with unsaved edits.

**A message with only Cancel** (Quick Save's "No free message on B04 A"): after the texts, send `vis askB1,0` (Yes no longer reacts) and `fill 332,190,112,41,12645` (paints Yes's place, its shadow line included, in the dialog's colour). Cancel (`askB0`) then closes it. Both last only until the page is shown again, so the next `page confirm` has Yes back.

## Page 12 `keybdA`

Nextion's stock keyboard, in the look of the other pages (`screens/12-keybdA.png` as it opens, `-lit`, `-123`, `-lower`). **For the firmware nothing changed:** every component has the id and the name it had (51 components; a variable, `capsOn`, was appended as id 51 in revision 5), no key reports its touch, OK sends the `23` report described above, and both OK and back return with `page loadpageid.val`. Pictures: 38 normal, 39 lit; the page switches them itself.

Where things are now:

| id | name | what | where |
|---|---|---|---|
| 4 | b251 | back: cancel (was X in the top right corner). Same code | 0, 0, 56 × 48 |
| 42 | show | the typed text, din32, left-aligned in a card as the other pages' title card. `tm0` still blinks the `\|` cursor in it | card 56–368; the text 66, 4, 292 × 40 |
| 45 | b249 | **CLR** (was `^_^`, which showed or hid a password): `input.txt=""`, `show.txt=input.txt` | 368, 0, 56 × 48 |
| 5 | b210 | OK, in the accent colour. Same code | 424, 0, 56 × 48 |
| 3, 6–13, 47 | b0–b9 | q w e r t y u i o p (digits in 123 mode) | row 1 (y 52), 48 wide |
| 15–23, 48 | b20–b28, b232 | a s d f g h j k l (symbols in 123 mode), `;` | row 2 (y 107), 48 wide |
| 24, 25–31, 32, 37 | b220, b40–b46, b230, b231 | CAPS (66 wide), z x c v b n m, `,` `.` (46 wide) | row 3 (y 162) |
| 33, 35, 34, 36, 38, 14 | b240, b241, b242, b243, b244, b200 | 123 (66), `<`, SPACE (184), `>`, `?`, DEL (92, a backspace icon) | row 4 (y 217) |
| 46 | b201 | TB (two spaces): **hidden**. The page's preinitialize code ends with `vis b201,0`, and the key is parked at 476, 48, 4 × 4 | — |
| 39 | refshow | the hotspot the keyboard's code clicks to relabel the keys: moved out of the top left corner, where it would take the back key's touches | 0, 48, 4 × 4 |
| 51 | capsOn | a variable, new in revision 5: 1 while capitals are on. It is 1 whenever the page opens | — |

How it is built:

- Every key is a Text with a crop background (it was a Button), so the keyboard's own code still reads and writes the key texts (`b0.txt`, `b240.txt=="123"`). Each kept its `txt_maxl`. Letters, digits and symbols are din32, the words din20, OK din24.
- A key lights while it is touched: its press event sets `NAME.picc=39`, its release event `NAME.picc=38`.
- **CAPS always reads `CAPS`, and is lit while capitals are on** (revision 5). The stock code kept "capitals are on" in the text of the key itself (`caps` while on, `CAPS` while off), so the lit key read `caps`. The state is now the variable `capsOn` (id 51, a number, 1 = on): the key's release code flips it and sets the key's picture (39 on, 38 off), `refshow` labels the letter keys by it (`if(capsOn.val==0)` for lowercase), and nothing reads or writes `b220.txt` any more. The 123 key keeps its changing label (`123` / `abc`).
- **It opens in capitals** (revision 4; names on this pedal are capitals almost always). The page's preinitialize code sets `capsOn.val=1` and `b220.picc=39` in front of its `click refshow,0`, so the keys are labelled Q W E … and CAPS is lit when the page shows. One touch on CAPS gives lowercase.
- CAPS and 123 light when they are touched, like every key, but their release events have no line that puts the pressed look out: the state lines are the only ones that set the key's picture there, so a key that was just turned on stays lit without going dark in between.
- CAPS and 123 stay lit while they are on. Where the stock code wrote `b220.bco=21330` and `bco=b0.bco`, it now writes `b220.picc=39` and `b220.picc=38` (`b240` alike).
- The variables, `tm0`, the code of OK and the page's preinitialize code are the stock ones, apart from the lines named here (preinitialize: `capsOn.val=1`, `b220.picc=39`, and `vis b201,0` at its end).
- The keys, CLR and OK are blocks of the Display pane (the `//@block` lines at the top of the preinitialize code). Back, DEL and the card are not: their art is in pictures 36 and 37, which the sheets are drawn over.
- `tools/nextion-hmi/dev/pedal-1.2/keyboard.ts` made all of this and can be run again on the result, after a change of the theme or of its layout table: `node driver.mjs keyboard.ts IN.HMI OUT_DIR` in that folder. It changes page 12 and pictures 36–39 only. When `views.ts` is run too, run it first.

Not checked on the display itself: `vis b201,0` and the two lines before `click refshow,0` in the preinitialize code, and how fast a key lights under a finger.

## Page 13 `perfLoops`: the footswitches are the loops

A view page, laid out as the footswitches are: `fs0`–`fs3` along the top, `fs4`–`fs6` along the bottom, 120 × 117 each, and in the place of switch 8 its two loops: S1 above (`fs7`, a tap) and S2 below (`fs7s2`, a hold), 120 × 52 each, with a small HOLD ▾ mark between them. One strip of 38 px between the rows holds the rest: the name of the view, Save, menu. Pictures: 24 normal, 25 lit. `screens/13-perfLoops-demo.png` shows it in a song.

| id | name | what | touch | firmware sends |
|---|---|---|---|---|
| 1–3 | free | (`modeS0`–`modeS2` until revision 7) | — | — |
| 4–10 | fs0–fs6 | the loops of switches 1–7: L1–L7 (max 8, global). A fitted font: box `FIT_LOOPS_TILE` | release: as a short press of the footswitch | `fs%d.font=<id>` when it changes, then `fs%d.txt="DELAY"`: the loop's name (an empty name as `L1`…`L7`); `fs%d.picc=25` on, `=24` off; `fs%d.pco=64325` (orange) while the loop differs from the active Scene, `=50580` otherwise |
| 11 | fs7 | S1, the upper half of switch 8's place (max 8, global). A fitted font: box `FIT_LOOPS_HALF` | release: toggles S1 | as `fs0`–`fs6` |
| 12 | fs7s2 | S2, the lower half: what a long press of switch 8 toggles (max 8, global). Box `FIT_LOOPS_HALF` | release: toggles S2 | `fs7s2.font`, `fs7s2.txt`, `fs7s2.picc=25` / `=24`, `fs7s2.pco` |
| 13 | save | Quick Save, as on `main` (global): icon and SAVE side by side, 226 px of the strip | release | `save.picc=25` lit, `=24` dark |
| 14 | menu | ≡, at the right end of the strip | none: the display opens `menu` | — |
| 15–17 | free | (`hold`, `modeS3`, `swapT` until revision 7) | — | — |
| 18 | viewT | the name of the view, orange, at the left end of the strip (max 8, din28, global; 190 px) | release | `viewT.txt="LOOPS"`. On a touch: the next view of the flow, or `page flow` when the flow has one block |

The loop tiles look like the loops of `main`: a green frame around a deep green tile when on. The HOLD mark is not a component: it is drawn into the page's pictures (58 is under both sheets), and a touch on it does nothing. The page sets `sys1=13` when it loads.

## Page 14 `perfRack`: the footswitches are rack presets

The same layout: `fs0`–`fs7` are the eight rack presets of the shown page of eight, 120 × 117 each. The strip: the name of the view, − , the range and + , the loops that are on, menu. Pictures: 26 normal, 27 lit. `screens/14-perfRack-demo.png`.

| id | name | what | touch | firmware sends |
|---|---|---|---|---|
| 1–3 | free | (`modeS0`–`modeS2` until revision 7) | — | — |
| 4–11 | fs0–fs7 | rack presets `rackPage * 8 + 0…7` (max 8, global). A fitted font: box `FIT_RACK_TILE` | release: as the footswitch | `fs%d.font=<id>` when it changes, then `fs%d.txt="CLEAN"`: the rack preset's name (an empty name as its number, `012`); `fs%d.picc=27` while it is the active rack toggle, `=26` otherwise |
| 12, 13 | pageM, pageP | − and + , 44 px each | press and release | previous / next eight, wrapping |
| 14 | pageT | the range (max 8, din24, global; 100 px) | — | `pageT.txt="000-007"` … `"120-127"`: rack presets are numbered from 000, here and everywhere |
| 15 | loopsT | the live loops that are on (max 20, din20, global; 144 px) | — | `loopsT.txt="1 2 4 S1"` |
| 16 | menu | ≡, at the right end of the strip | none: the display opens `menu` | — |
| 17–19 | free | (`loopsI`, `modeS3`, `swapT` until revision 7) | — | — |
| 20 | viewT | the name of the view, orange, at the left end of the strip (max 8, din28, global; 100 px) | release | `viewT.txt="RACK"`. On a touch: the next view of the flow, or `page flow` when the flow has one block |

The preset tiles look like the presets of `main`: an orange frame when lit. The page sets `sys1=14` when it loads.

## Page 15 `types`: all message types

Opened by the firmware when `mtypeX` on `message` is touched. Pictures: 28 normal, 29 lit.

| id | name | touch | firmware sends / meaning |
|---|---|---|---|
| 1 | back | none: the display opens `message` | nothing was changed |
| 3 | home | none: the display runs `page sys1` (the view page shown last) | — |
| 4 | topF0 | — | caption MESSAGE: `topF0.txt="B04 A M3"` (max 12) |
| 5–18 | t0–t13 | release | the types, four to a row, labels drawn: `NONE`, `CC`, `PC`, `NOTE` / `LOOPS`, `RACK`, `TAE`, `VIEW` (the Mode message; it said `MODE` until revision 4) / `START-STOP` (Realtime), `DELAY`, `BANK`, `PRESET` / `PC SCROLL`, `CC SCROLL`, `NAMPLIFIRE`. Light the current one with `t%d.picc=29`, the others `=28`. On a touch the firmware sets the type with its defaults and sends `page message` |
| 19 | t14 | release | `NAMPLIFIRE`, the third tile of the last row (since 1.4), as the others |

Tile to type: t0 NONE (0), t1 CC (2), t2 PC (1), t3 NOTE (5), t4 LOOPS (3), t5 RACK (4), t6 TAE (12), t7 MODE (13, drawn `VIEW`), t8 REALTIME (6), t9 DELAY (7), t10 BANK (8), t11 PRESET (9), t12 PC_SCROLL (10), t13 CC_SCROLL (11), t14 NAM (14). `screens/15-types-nam.png`.

## Page 16 `pick`: pick a rack preset or a preset

Opened by the firmware from LOOPS / PICK on `message` (for the rack preset of a RACK message, or the target of a PRESET message) and from PICK on `assign` (for a rack preset or a preset as the target). **Send `sys2=<the page to come back to>` before `page pick`**: 4 from `message`, 19 from `assign`. Eight tiles at a time. Pictures: 30 normal, 31 lit.

| id | name | touch | firmware sends / meaning |
|---|---|---|---|
| 1 | back | none: the display runs `page sys2` (it was `page message`) | nothing was changed |
| 3 | home | none: the display runs `page sys1` (the view page shown last) | — |
| 4 | topF0 | — | caption FOR: `topF0.txt="RACK PRESET"` or `"PRESET"` (max 12) |
| 5, 6 | bankM, bankP | press and release | previous / next eight (rack presets) or bank (presets) |
| 7 | bankT | — | `bankT.txt="000-007"` … `"120-127"` (rack presets, numbered from 000) or `"BANK 04"` (presets); max 8, din28 |
| 8 | bankName | — | `bankName.txt="VERSE"`: the bank's name, orange (presets); `""` for rack presets. Max 8, din28 |
| 9–16 | p0–p7 | release | `p%d.txt="CLEAN"`: the names (an empty name as the number `012`, or `B04 A`; max 8, din24). `p%d.picc=31` for the current choice, `=30` for the others. On a touch the firmware takes the choice and sends the page it opened `pick` from (`page message` or `page assign`) |

The second row is − , the range and the bank name as one tile, and + , as the bank row of `main`.

## Page 17 `tae`: TAE settings

The MIDI settings for the BOSS WAZA Tube Amp Expander: its channel, and one CC number for each of the seven functions. Opened by the firmware from `taeBtn` on `midi`; back returns to `midi`. Pictures: 32 normal, 33 lit.

| id | name | touch | firmware sends / meaning |
|---|---|---|---|
| 1 | back | none: the display opens `midi` | — |
| 3 | home | none: the display runs `page sys1` (the view page shown last) | — |
| 4, 5 | chM, chP | press and release | TAE channel 1–16 |
| 6 | chT | — | `chT.txt="1"` (max 4, din24) |
| 7–27 | f0M, f0P, f0T … f6M, f6P, f6T | press and release on M and P | the CC of FX LOOP, AMP CTL, COMP, DELAY, REVERB, SP EQ, LINE EQ, in this order: OFF, 1–31, 64–95 (the numbers the TAE takes; 32–63 are skipped). `f%dT.txt="83"` or `"OFF"` (max 4, din24). Ids: `f<n>M` = 7 + 3n, `f<n>P` = 8 + 3n, `f<n>T` = 9 + 3n |
| 28, 29 | note, note2 | — | static, two lines: "Set the same CC numbers in the TAE editor (MIDI SETTING)." and "Delay: on/off only over MIDI." |
| 30–37 | cap0–cap7 | — | the captions, drawn: CHANNEL, FX LOOP, AMP CTL, COMP in the left column, DELAY, REVERB, SP EQ, LINE EQ in the right |

Defaults (firmware): channel 1; FX LOOP 80, AMP CTL 81, COMP 82, DELAY 83, REVERB 84, SP EQ 85, LINE EQ 86. The settings are kept as those of `midi` are.

## Page 18 `perfUser`: a user view

The view page of View 1, 2 and 3 and of the NAMplifire view: one page, the firmware fills it for the view that is shown. `fs0`–`fs3` along the top, `fs4`–`fs7` along the bottom, 120 × 117 each. The strip: the name of the view, the bank, the loops that are on, EDIT, menu. Pictures: 40 normal, 41 lit. `screens/18-perfUser-demo.png` shows it in a song.

| id | name | what | touch | firmware sends |
|---|---|---|---|---|
| 1–3 | free | (`modeS0`–`modeS2` until revision 7) | — | — |
| 4–11 | fs0–fs7 | the slots of switches 1–8 (max 16, global; two lines since revision 5). A fitted font: box `FIT_VIEW_TILE`, or `FIT_VIEW_TILE_W` × `FIT_VIEW_LINE_H` for each of two lines | release: as the footswitch, or, while EDIT is on, opens `assign` for that slot | `fs%d.font=<id>` when it changes, then `fs%d.txt`: the target's name (`DRIVE`, `CLEAN`, `VERSE`), a function's text (`BANK -`, `BANK +`, `PRESETS`, `TAP 120`, and on two lines `"SAVE\rB04 A"`), or `""` for an empty slot. `\r` inside the text starts the second line (the display stores it as 0D 0A, two of the 16 characters, so two lines of 8 don't both fit: 14 characters in all). `fs%d.picc`: one of six, by kind and state (see "Kind looks"): 40 / 41 for a preset, an empty slot or a function, `PIC_VIEW_LOOP` / `PIC_VIEW_LOOP_LIT` for a loop, `PIC_VIEW_RACK` / `PIC_VIEW_RACK_LIT` for a rack preset. Lit: the loop is on, the rack preset is toggled on, the preset is active or on, the function's switch is held. A preset that has a link shows as its link does |
| 12–14 | free | (`viewS0`–`viewS2` until revision 7) | — | — |
| 15 | edit | EDIT, a pencil, 52 px | release | `edit.picc=41` while assigning (an orange frame around a deep orange body), `=40` otherwise. Not global: a page that has just loaded shows it dark, so send it with every `66 12` while it is on |
| 16 | menu | ≡, at the right end of the strip | none: the display opens `menu` | — |
| 17 | bankT | the bank, orange as the bank name on `main` (max 12, din24, global; 140 px) | — | `bankT.txt="04 SONG"`: at most 11 characters, which fit (`04 HUMBUCKR` is 129 px). `bankT.pco=42161` while the active preset is in another bank than the one shown, `=64325` otherwise |
| 18 | loopsT | the live loops that are on (max 20, din20, global; 140 px) | — | `loopsT.txt="1 2 4 S1"`, as on `perfRack` |
| 19, 20 | free | (`swapT`, `loopsI` until revision 7) | — | — |
| 21 | viewT | the name of the view, orange, at the left end of the strip (max 12 since 1.4, din28, global; 100 px) | release | `viewT.txt="VIEW 2"`. On a touch: the next view of the flow, or `page flow` when the flow has one block. `NAMPLIFIRE` is too wide for din28: the firmware sends `viewT.font=8` (dinc24, the smallest fitted font) for the NAMplifire view and `viewT.font=5` for the others |
| 22 | learnB | LEARN, in the place of the right part of `loopsT` (300, 117, 80 × 38; a crop of picture 68 or 69). The NAMplifire view only | release | `learnB.picc=69` while learning, `=68` otherwise (learning also stops by itself: after 20 s with nothing learned, or once a switch took what it learned). A touch starts learning, or stops it. Leaving the view doesn't stop it |
| 23 | learnT | the NAMplifire view's line, in the place of `bankT` and the left part of `loopsT` (100, 117, 200 × 38; max 32, dinc24, cream, centred; a crop of picture 68) | — | what learning says, `learnT.txt="DELAY ON: PRESS A SWITCH"` (about 22 capitals fit; the firmware makes every text fit 196 px of dinc24), for 3 s after it what it did (`"SW 3: DELAY"`), else the pedal's preset, `"012 LEAD BOOST"` (1-128), or `"NO NAMPLIFIRE"`. `learnT.pco=64325` (orange) while learning, `=63322` (cream) otherwise. On the NAMplifire view `viewT` has the smallest fitted font (`viewT.font=8`) and says `NAMPLIFIRE` |

The design texts of the tiles are `SW 1`…`SW 8`. The page sets `sys1=18` when it loads, so back on `menu` returns here.

**The NAMplifire view** (since 1.4; `screens/18-perfUser-nam.png`, `screens/18-perfUser-nam-learn.png`). The strip has LEARN and its line where the other views have the bank and the loops: on the NAMplifire view send `vis bankT,0`, `vis loopsT,0`, then `vis learnT,1`, `vis learnB,1`; on the other views `vis learnB,0`, `vis learnT,0`, then `vis bankT,1`, `vis loopsT,1`. Hidden first, shown after: the parts lie over each other, and a part that hides leaves the page's background (the bank and the loops) behind it. **As it loads** `learnB` and `learnT` are hidden and `learnT` is empty (`screens/18-perfUser-view.png`). The tiles of the NAMplifire's kinds (a block, a preset, a function) have the look of a preset (40 / 41).

**Two lines.** The tiles have `isbr` 1 and `txt_maxl` 16 since revision 5. The two lines stand as one block in the middle of the tile (`screens/18-perfUser-two-lines.png`: `SAVE` over `B04 A`, `TAP` over `120`); see "Fitted fonts" for their font and for how the shorter line is placed. A one-line name stays one line, in the middle of the tile. Two things follow from `isbr`:

- a line that is wider than the tile's 120 px continues on the next line, where it was cut off before. A text in the font the fit gives is never that wide (its box is 106 px);
- the Display pane's blocks know one-line labels only, so the pane shows the block `fs%d` as changed by hand (eight `isbr` values). Leave it so: "regenerate" would put `isbr` back to 0. `views.ts` sets it again when it is run.

## Page 19 `assign`: a link, or a slot of a view

One page for two jobs: the link of the preset being edited (opened by the firmware from `link` on `preset`) and a slot of a view (from a tile of `perfUser` while EDIT is on). From top to bottom: the header, the six types, the NAMplifire's three types (since 1.4), the target with − and +, and a bottom row of MOMENTARY (left half) and PICK (right half). Pictures: 42 normal, 43 lit; the page's background is picture 52 (`PIC_ASSIGN_BG`).

| id | name | what | touch | firmware sends |
|---|---|---|---|---|
| 1 | back | ← | release only: the display changes no page | `page preset` or `page perfUser` |
| 2 | top | header "ASSIGN" | — | — |
| 3 | home | ⌂ | release only | the page of the view the footswitches are in (`page main`, `page perfLoops`, …) |
| 4 | topF0 | caption FOR (max 16 since 1.4, din20) | — | `topF0.txt="B04 A"`, `"VIEW 2 SW 5"` or `"NAMPLIFIRE SW 5"` |
| 5–10 | kS0–kS5 | the type: NONE, LOOP, RACK, PRESET, BANK (a preset of the shown bank), FUNC, each an icon over the word, 80 × 56 (68 high until 1.4) | release | `kS%d.picc=43` for the current type (the whole button lights orange), `=42` for the others. The display lights nothing by itself. For a link: `vis kS3,0` … `vis kS8,0`; for a slot of the Looper view (1.5): `vis kS1,0` … `vis kS5,0`. NONE (`kS0`) is never hidden |
| 16–18 | kS6–kS8 | the NAMplifire's types (since 1.4), a row of three under the six, 160 × 56: NAM BLOCK (a block of the pedal that can be switched on and off), NAM PRESET (one of its presets), NAM FUNC (PRESET −, PRESET +, and since 1.5 the looper's LOOP, LOOP STOP, RESTART+DUB, LOOP UNDO, LOOP CLEAR). For a slot of a view only | release | as `kS0`–`kS5`: `kS%d.picc=43` / `=42`; `vis` with 1 for a slot, 0 for a link; for a slot of the Looper view NAM BLOCK and NAM PRESET only (`vis kS8,0`) |
| 11, 12 | tgtM, tgtP | − and + (72 × 52) | press and release | the previous / next target. Repeat while held is the firmware's, as on the other steppers |
| 13 | tgtT | the target (max 14, din40; 336 × 52, 14 capitals fit) | — | `tgtT.txt="3 DRIVE"`, `"012 CLEAN"`, `"B04 A VERSE"`, `"BANK DOWN"`, `"TAP TEMPO"`, `"DELAY"`, `"012 LEAD BOOST"`, `"PRESET +"` |
| 14 | pickBtn | PICK, the right half of the bottom row (240 × 56) | release | for a rack preset or a preset the firmware sends `sys2=19`, then `page pick`; for the NAMplifire's types (with the link) it opens `amp` (a block) or `ampList` (a preset, a function) to pick from (see "Picking for another page" under page 21). `vis pickBtn,0` for the types none, loop, bank preset and function, and for the NAMplifire's without the link; `vis pickBtn,1` to bring it back |
| 15 | mom | MOMENTARY: OFF and ON drawn side by side under the caption, the chosen one lit, as FOOT PAIRS on `device`. The left half of the bottom row (240 × 56) | release | `mom.picc=43` while the target is momentary, `=42` otherwise; send it on every `66 13` and after each touch. The display changes nothing by itself. `vis mom,0` for every type but loop, rack preset and NAM block; `vis mom,1` to bring it back |

- **As it loads** (`screens/19-assign-loaded.png`): `kS3`–`kS8`, `pickBtn` and `mom` are hidden and `tgtT` is empty; NONE, LOOP and RACK show, dark. The page's preinitialize code does it. So after every `66 13` send `vis` with 1 or 0 for all hideable components (since 1.5 also `kS1` and `kS2`), then the texts and the lit type. (Until the last round the page loaded with everything showing and the sample `B04 A VERSE`.) `screens/19-assign-nam-block.png`, `-nam-preset.png`, `-nam-func.png` show the NAMplifire's types; `screens/19-assign-looper.png` a slot of the Looper view (NONE, NAM BLOCK, NAM PRESET).
- Hidden, `kS1`–`kS8` (`kS1` and `kS2` since 1.5), `pickBtn` and `mom` leave nothing on the screen, and a touch where they were does nothing. MOMENTARY and PICK each keep their half of the row, so both can show (a rack preset), either alone (`screens/19-assign-link.png`: a loop, MOMENTARY alone; `screens/19-assign-view.png`: a preset, PICK alone), or neither. The other components must not be hidden this way: the background has them drawn.
- back, home, − , + and PICK show a pressed look while touched, by themselves.

## Page 20 `flow`: the editor of the view flow

Where the player builds the flow: "select empty, select what comes next". The page is laid out as the view pages are, and the footswitches do here what the tiles over and under them say. Eight tiles, 120 × 80: PRESETS, LOOPS, RACK, VIEW 1 along the top (switches 1–4), VIEW 2, VIEW 3, CLEAR, DONE along the bottom (switches 5–8). Between them, from top to bottom: the instruction, the flow as blocks in two rows of four, and two quiet marks for the pairs. Pictures: 55 normal, 56 lit; the page's background is picture 57 (`PIC_FLOW_BG`). `screens/20-flow-demo.png` shows a flow of four with the empty block selected, `screens/20-flow-loaded.png` the page as it loads.

| id | name | what | touch | firmware sends |
|---|---|---|---|---|
| 1–6 | fs0–fs5 | PRESETS, LOOPS, RACK, VIEW 1, VIEW 2, VIEW 3: icon over word, the icons of the mode buttons | release | nothing to show. The view goes into the selected block. VIEW 3 again on the block it has just filled makes it the NAMplifire view (`NAM VIEW` in the block), again the Looper view (`LOOPER`, since 1.5), and again VIEW 3; the hint says what the next press makes it: `VIEW 3 AGAIN: NAM VIEW`, `VIEW 3 AGAIN: LOOPER`, `VIEW 3 AGAIN: VIEW 3` |
| 7 | fs6 | CLEAR, red, a bin | release | nothing to show. The flow is `[PRESETS]` again |
| 8 | fs7 | DONE, the whole tile orange, a tick | release | the page of the view at the flow's position (`page main`, `page perfLoops`, …). The page has no other exit |
| 9–16 | b0–b7 | the blocks of the flow, in reading order: `b0`–`b3` in the first row, `b4`–`b7` in the second (max 8, din24). Each is a slot of 120 × 33 with a body of 98 px in its middle; the arrow that leads into a block is in the block's own left 11 px (for `b4` with a hook down from the row above; `b0` has none) | release | `vis b%d,1` for every block of the flow and the empty one after it, `vis b%d,0` for the rest; `b%d.txt="PRESETS"`, `"LOOPS"`, `"RACK"`, `"VIEW 1"`…, `""` for the empty block; `b%d.picc=56` for the selected block, `=55` for the others |
| 17 | hint | the instruction, orange (max 24, din24, the whole width) | — | `hint.txt="PICK WHAT COMES NEXT"` |
| 18 | undoT | quiet text over tiles 5 and 6 (max 12, din20): what 5 + 6 together does here | — | nothing: it reads `5+6 UNDO` by itself. `undoT.txt=""` while pairs are off |
| 19 | doneT | the same over tiles 7 and 8 | — | nothing: it reads `7+8 DONE`. `doneT.txt=""` while pairs are off |

- **As it loads:** all eight blocks are hidden and their texts and `hint` are empty; the tiles and the two marks show. The page's preinitialize code does it. The firmware enters the editor on `66 14`, whoever opened the page (itself, or VIEW FLOW on `menu`), and then shows and fills the blocks.
- **Hidden, a block leaves nothing:** neither its body nor its arrow (the background has neither), and a touch where it was reports nothing. Shown again it is as dark as it was or as lit, with the text it had.
- **The tiles** show their pressed look while touched, by themselves, and report on release: `65 14 01 00` … `65 14 08 00`. **The blocks** report `65 14 09 00` … `65 14 10 00` on release: a touched block becomes the selected one. They have no pressed look: lighting is the firmware's.
- The selected block is normally the empty one at the end: an orange frame around a deep orange body with no text, the place where the next pick lands. With 8 blocks there is no empty one.
- In the editor two switches together do this: 7 + 8 DONE, 5 + 6 undo (the last block is removed, never the first). The marks `undoT` and `doneT` say so; they are the only parts of the page beyond the contract's table (ids 18 and 19, appended).
- The blocks are not blocks of the Display pane: each is a plain text that shows a piece of the sheets, and their art (body and arrow) is in pictures 53 and 54, which the sheets are drawn over. `views.ts` draws them; a block of the pane could not carry its arrow.

## Page 21 `amp`: the AmpliFIRE

The AmpliFIRE on Total Control's USB host port, edited from here (firmware built with `AMPLIFIRE_LINK`; `docs/AMPLIFIRE-LINK.md`). The header says whether a pedal is there and its firmware; the row under it is the pedal's preset: − and + load the one before and after, the number opens the list of presets, the name opens the keyboard (12 characters), STORE opens the list to store into. Under it the chain: sixteen slots in four rows, each the block's toggle (lit while the block is on; a touch switches it) and a chevron (its parameters). Which blocks there are, their names and order come from the pedal's schema (`src/amplifire_params.h`): the display knows none of them. Pictures: 59 normal, 60 lit; the page's background is picture 65 (`PIC_AMP_BG`). `screens/21-amp-demo.png` shows a pedal with seven blocks on, `screens/21-amp-loaded.png` the page as it loads (and as it stays without a pedal, or with a firmware built without the link), `screens/21-amp-stock.png` a pedal with Atomic's firmware.

| id | name | what | touch | firmware sends |
|---|---|---|---|---|
| 1 | back | ← | release only since 1.4: the display changes no page | `page menu`; while picking, the page the pick is for |
| 3 | home | `page sys1`, by itself | none | — |
| 4 | topF0 | STATE (max 14, din20) | — | `topF0.txt="READY"`; `NO PEDAL`, `CONNECTING`, `DSP SILENT`, `ATOMIC FW`, `OTHER FW`, `OTHER SCHEMA`; while picking `PICK A BLOCK` or `PICK PARAMETER` |
| 5 | topF1 | FIRMWARE (max 14) | — | `topF1.txt="0.1.0"`: the DSP firmware's version; `""` while unknown |
| 6 | presetM | − | release | nothing to show: the firmware loads the preset before (`LOAD`) and fills the page again |
| 7 | presetT | the preset's number (max 4, din28) | release | `presetT.txt="012"`, 1–128 as on the pedal (0–127 until 1.4), `"---"` while unknown. A touch opens `ampList` with the presets, to load one |
| 8 | presetP | + | release | the preset after |
| 9, 10 | pnameA, pname | PRESET NAME: a name field, max **12** (din24) | the keyboard (below) | `pname.txt="LEAD BOOST"` |
| 11 | store | STORE, orange | release | opens `ampList` with the presets, to store into |
| 12–27 | bk0–bk15 | the chain's toggles, 88 × 42, the block's name (max 8, din20) | release | `bk%d.txt="COMP"`; `bk%d.picc=60` while the block is on, `=59` while off. A block without an on switch is always dark and opens its parameters |
| 28–43 | bc0–bc15 | the chevrons, 32 × 42 | release | nothing: the firmware opens `ampParam` for the block |
| 44 | pnameK | the hotspot over the name's tile that opens the keyboard (as `pnameK` on `preset`) | none | — |
| 45 | msgT | the line in the middle while nothing can be edited (max 24, din32, cream) | — | `msgT.txt="NO NAMPLIFIRE"` |
| 46 | msgD | its second line (max 48, din20, muted) | — | `msgD.txt="Plug its USB cable into Total Control"` |

- **As it loads** the preset row (6–11, 44) and the chain (12–43) are hidden, and `msgT` and `msgD` show their design texts, NO NAMPLIFIRE and "Plug its USB cable into Total Control": what a firmware without the link leaves on the page. After `66 15` the firmware sends `vis` for each: the preset row while a pedal with our firmware is connected; the chain while its schema is the firmware's too; `msgT` and `msgD` otherwise, with the state's texts. **The two lines and the chain share their place: send `vis msgT,0` and `vis msgD,0` before any `vis bk%d,1`.**
- With more blocks than sixteen, slot 15 is `MORE 1/2` and a touch on it shows the next ones.
- **The name** goes through the keyboard as on the other pages, but with 12 characters: OK sends `23 15 0A <0–12 text bytes> FF FF FF` (page 21, `pname` id 10). The firmware's buffer holds it (24 bytes).
- The display changes no page itself but home and the keyboard; the firmware opens `ampParam` and `ampList`, and since 1.4 it follows back too (a firmware without the link sends `page menu`).

### Picking for another page

Since 1.4 the three pages also pick for `message` and `assign`: a NAM message's preset, block, parameter and values, and the NAMplifire target of a view's slot. The firmware opens them for it and goes back to the page the pick is for when something is picked, or on back where the pick opened; home ends a pick as it ends any page. A pick needs no pedal: blocks and parameters come from `src/amplifire_params.h`, presets show their numbers alone until a pedal says their names, and a value starts from what the message holds. Nothing new on the display:

- **a block** (`amp`): `topF0.txt="PICK A BLOCK"`, the preset row hidden, the chain only of the blocks that can be switched on and off, the chosen one lit (`bk%d.picc=60`). A touch on a block, body or chevron, picks it.
- **a parameter** (`amp`, then `ampParam`): `topF0.txt="PICK PARAMETER"`, every block, the one of the chosen parameter lit. A block opens `ampParam` (`topF1.txt="PICK 1/3"`), where a touch on a row picks its parameter; back there goes back to `amp`.
- **a value or a step** (`ampParam`): the parameter's block, its row selected (`topF1.txt="VALUE A 1/6"`, `"STEP 1/6"`; since 1.6 on a block with tabs `pageT.txt="VALUE A\r1/6"`, whose header has no PAGE field), and its value under the rows to change with the steps and, for a choice, `ampList`. Each value tried is set on the pedal. A step stays on the Teensy: `valT.txt="+5 %"`. Back goes back with what was set. Since 1.6 no slider shows while picking a parameter or a step, and while picking a value only the picked parameter's row shows its slider (`screens/22-ampParam-pick.png`); while picking, a tab only shows its rows.
- **a preset or a function** (`ampList`): `topF0.txt="PRESET"` (`i%d.txt="012 LEAD BOOST"`, or `"012"` without a pedal) or `"FUNCTION"` (`PRESET -`, `PRESET +`). A touch on an item picks it.

## Page 22 `ampParam`: one block's parameters

Five rows at a time, ▲ and ▼ for the rows before and after, the page count between them. Since 1.6 a row is the name's tile at the left, a slider in the middle and the value's tile at the right: every parameter of type Value has its slider (the two tiles were one joined row before). Under the rows the selected parameter's value, large and orange, between its steps: − and + a fine step, « and » a large one, held down they repeat. A touch on the value opens the list for a parameter that is a choice (an enumeration, a cabinet, an amp model) and switches a switch. Which parameters a block has, their names, ranges, steps and units come from the schema; a block's parts that apply to one alternative only (a drive model's own controls) show while it is chosen, indented by two spaces. A block whose parameters split by one mode has tabs in the header in the place of BLOCK and PAGE: COMMON and one per mode (since 1.6). Pictures: 61 normal, 62 lit; the background is picture 66 (`PIC_AMPPARAM_BG`); the tabs show 96–98, the row sliders 91–95.

Screenshots: `screens/22-ampParam-amp.png` (the Amp on its PLEXI 50 tab, a slider row selected), `-common.png` (the Amp's COMMON tab, the mode in use in orange), `-wah.png` (four tabs), `-doubler.png` (three tabs, two blank slots, MICROPITCH in din13), `-comp.png` (a block without tabs), `-demo.png` (an enumeration row selected: its value is text, `valT` shows it), `-pick.png` (picking value A on a tabbed block: the pick in `pageT`, only the picked parameter's slider), `-loaded.png` (as it loads), `22-ampParam.png` and `-lit.png` (the design, every part shown).

| id | name | what | touch | firmware sends |
|---|---|---|---|---|
| 1 | back | ← | release only since 1.4: the display changes no page | `page amp`; while picking a value, the page the pick is for |
| 3 | home | `page sys1`, by itself | none | — |
| 4 | topF0 | BLOCK (max 14), on a block without tabs | — | `topF0.txt="COMPRESSOR"`. Hidden (`vis topF0,0`) while tabs show |
| 5 | topF1 | PAGE (max 14), on a block without tabs | — | `topF1.txt="1/3"`; while picking, what for: `"VALUE A 1/3"`. Hidden while tabs show (then `pageT` says it) |
| 6–20 | n0A, n0, n0H … n4A, n4, n4H | the rows' names: the art (A, 1, 52 + 34 × row, 125 × 34 since 1.6; it was 239 wide), the text (max 16, din20, left, 105 px: `Oversampling` is 102), the touch (H, a hotspot one pixel larger) | H: release | `n%d.txt="Threshold"` (the schema's short name); the selected row `n%dA.picc=62` and `n%d.picc=62`, the others 61 |
| 21–35 | v0A, v0, v0H … v4A, v4, v4H | the rows' values (the art 286, 52 + 34 × row, 130 × 34 since 1.6; it was 184 wide), the text (max 14, din20, right, 110 px: 10 characters, `TubeScreamer` is 109), the touch | H: release | `v%d.txt="-24.5 dB"`; lit with its name |
| 36, 37 | upB, downB | ▲, ▼ (416, 52 and 416, 166, 64 × 56 since 1.6; they were 56 × 85) | release | the five rows before, after |
| 38, 39 | bigM, fineM | «, − | press and release | the selected row's value a large, a fine step down (repeats while held) |
| 40 | valT | the selected value, orange (max 16, din32). Always shown | release | `valT.txt="TubeScreamer"`; a touch opens `ampList` for a choice |
| 41, 42 | fineP, bigP | +, » | press and release | a fine, a large step up |
| 43 | valS | **retired** (it was round 1 of 1.6's slider over `valT`): a 2 × 2 hotspot under the first row's slider, never drawn, never reporting; its name and id stay (`AMP_PARAM_VAL_S`) | none | nothing, never |
| 44–48 | s0–s4 | the rows' sliders (128, 52 + 34 × row, 156 × 34), on the ground between the two tiles; 0–1000 by design (`val` 500) | the slider message: `25 16 <2C…30> <event> <lo> <hi> FF FF FF` | `s%d.val=0`…`1000`: a position along the parameter's travel by its taper (log when the schema says log and min > 0 and max > min, else linear; the web editor's `position` / `fromPosition`). Shown (`vis s%d,1`) while the row's parameter is a Value; hidden for a switch, an enumeration, a reference, a cabinet or model slot, and for an empty row. The selected row's slider lit, the others not (below) |
| 49–53 | t0–t4 | the tabs, five chips across the header between ← and ⌂ (56, 130, 203, 277, 350; 74, 73, 74, 73, 74 × 48): a text (max 10, dinc24, centred) over pictures of their own | release | `t%d.txt="PLEXI 50"`, `t%d.picc=` `PIC_AMPPARAM_TABS` (dark), `PIC_AMPPARAM_TABS_LIT` (the tab shown) or `PIC_AMPPARAM_TABS_NONE` (a blank slot), `t%d.pco=63322` (cream) or `64325` (orange: the mode in use, while COMMON shows); `t%d.font` (below) |
| 54 | pageT | between ▲ and ▼ (416, 108, 64 × 58): the page count, and on a tabbed block what is being picked; two lines of dinc24 (cream, centred, max 16: 14 characters and the line break) | none | `pageT.txt="1/2"` on a tabbed block, `""` on others (the PAGE field says it there); while picking on a tabbed block `"VALUE A\r1/2"`, `"STEP\r1/3"`, `"PICK\r1/2"` (the caption and the count on two lines: `VALUE B` is 56 px of the 64) |

- **As it loads** the rows (6–35), the sliders (44–48) and the tabs (49–53) are hidden, `valT` and `pageT` are empty, and `topF0` / `topF1` show (`screens/22-ampParam-loaded.png`). The firmware shows the rows that have a parameter (`vis n%dA,1`, `vis n%d,1`, `vis n%dH,1`, the same for `v`, and `vis s%d,1` for a Value), and either the tabs or BLOCK and PAGE.
- The touches of a row come from its H parts: `65 16 08 00` … `65 16 14 00` (names), `65 16 17 00` … `65 16 23 00` (values); its slider sends the slider message (under "Rules that hold on every page"), `25 16 2C …` for `s0` to `25 16 30 …` for `s4`. A press on a slider selects its row. In the editor's simulator `s1` pressed, moved and released sent `25 16 2D 01 9C 00 FF FF FF`, `25 16 2D 02 C7 01 …`, `… 02 F2 02 …`, `… 02 3D 03 …`, `25 16 2D 00 3D 03 FF FF FF` (156, 455, 754, 829).
- **The selected row** is lit as before (`n%dA`, `n%d`, `v%dA`, `v%d` to 62), and its slider with it: a slider's pictures can be changed at run time (tried in the simulator: the slider redraws at once), so send `s%d.pic1=PIC_SLIDER_ROW_PASSED_LIT` and `s%d.pic2=PIC_SLIDER_ROW_KNOB_LIT` for the selected row's slider, and `PIC_SLIDER_ROW_PASSED`, `PIC_SLIDER_ROW_KNOB` for the others (the design's). The part passed is then orange and the knob has an orange dot; on the other rows the part passed is quiet (muted) and the knob plain cream. `s%d.pic` stays `PIC_SLIDER_ROW` (the empty track). Each assignment redraws the slider. The knob's picture is 22 px wide: its centre stands from 11 px inside the slider's left edge to 11 px inside its right edge.
- **Tabs.** For a tabbed block: `vis topF0,0`, `vis topF1,0`, then **all five** tabs shown: COMMON and the modes with their texts, the slots beyond the modes blank (`t%d.txt=""`, `t%d.picc=PIC_AMPPARAM_TABS_NONE`, which is the header's ground: a block with 2 modes shows three chips and an empty header to their right). Hiding the unused tabs instead would bring back the BLOCK and PAGE art of the header in their place. A blank slot still reports its touch (`65 16 34 00`, `65 16 35 00`): ignore it. For a block without tabs: the tabs hidden first (`vis t%d,0`; the header's art comes back), then `topF0` and `topF1`. The design's texts are the Amp's (COMMON, NAM, PLEXI 50, SUPER 40, AC30 TB).
- **A tab's font.** dinc24 (font 8, the design's) when the label fits: up to about 66 px of it, which every label of today's schema does (`COMMON` 61, `SUPER 40` 64, `SPRING` 51) but `MICROPITCH` (83). For such a label send `t%d.font=7` (din13: `MICROPITCH` 60 px) and `t%d.font=8` again for the next one. The widths of dinc24 are `FIT_FONTS[0]` of `nextion_fonts.h`.
- In the simulator a touch on `t1` sent `65 16 32 00 FF FF FF` on its release and nothing on its press.

## Page 23 `ampList`: choose one

Eight at a time, two columns of four, each up to 16 characters: the pedal's presets (to load, or to store into), an enumeration's values, the cabinets or the amp models stored in the pedal. The current one is lit. − and + page through. Pictures: 63 normal, 64 lit; the background is picture 67 (`PIC_AMPLIST_BG`). `screens/23-ampList-demo.png` (cabinets), `screens/23-ampList-enum.png` (four values of an enumeration).

| id | name | what | touch | firmware sends |
|---|---|---|---|---|
| 1 | back | ← | release | the page the list was opened from: `page amp` or `page ampParam`; for a pick of a preset or a function, the page the pick is for |
| 3 | home | `page sys1`, by itself | none | — |
| 4 | topF0 | FOR (max 14) | — | `topF0.txt="PRESET"`; `STORE TO`, `CABINET`, `AMP MODEL`, or the parameter's name |
| 5, 6 | pageM, pageP | −, + | press and release | the eight before, after (round) |
| 7 | pageT | the range (max 16, din28) | — | `pageT.txt="001-008"` (presets, 1–128 since 1.4), `"00-07 OF 64"` (cabinets, models), `"1-4 OF 4"` (values, functions) |
| 8–31 | i0A, i0, i0H … i7A, i7, i7H | the items, 239 × 41: the art, the text (max 16, din24, left), the touch | H: release | `i%d.txt="012 LEAD BOOST"` (`"012 -"` an empty slot); the current one `i%dA.picc=64` and `i%d.picc=64`, the others 63 |

- **As it loads** the items are hidden and `pageT` is empty; the firmware shows those there are.
- A touch on an item: a preset to load is loaded and `amp` comes back; a preset to store into is asked about first (`confirm`: "Store preset?", then `amp`); a value, a cabinet or a model is set and `ampParam` comes back.

## Page 24 `perfLooper`: the Looper view

The view page of the Looper view (since 1.5; `FOOTSWITCH_MODE` 7, `LOOPER`): the NAMplifire's looper (its firmware 1.5) from the footswitches, over Total Control's link to it (`docs/AMPLIFIRE-LINK.md`, "The looper"). Laid out as the other view pages: `fs0`–`fs3` along the top, `fs4`–`fs7` along the bottom, 120 × 117 each, outline toggles as on `perfLoops` (dark; lit, an orange frame around a deep orange body), and one strip of 38 px between the rows: the looper's state (`stateT`, 146 px), the playback's place in the loop (`posBar`, 106 px), its place and the loop's length (`timeT`, 136 px), EDIT (`edit`, 44 px), menu (48 px). Until EDIT came (the second round of 1.5) the state was 160 px and the bar 136. Switches 2–4 are slots: each a NAMplifire preset or block, or empty, set as a user view's slots are (EDIT, then the tile: `assign`). Pictures: 71 normal, 72 lit, and the four looks of the LOOP and UNDO lights, 75–78. `screens/24-perfLooper-play.png` shows it playing, its slots set (a preset that is the pedal's, a block on, a block off); `-empty`, `-rec`, `-dub`, `-stop`, `-clear` (CLEAR held, a full loop), `-edit` (EDIT on), `-none` (no NAMplifire) and `-loaded` the others.

| id | name | what | touch | firmware sends |
|---|---|---|---|---|
| 1 | fs0 | CLEAR, switch 1 (max 16, local). A fitted font: the boxes of `perfUser` | release: as a short press of the switch, which does nothing (CLEAR acts when held 0.6 s) | `fs0.font`, `fs0.txt="CLEAR"`; `fs0.picc=72` while switch 1 is held, `=71` otherwise; `fs0.pco=63322`, `=42161` (dim) while the looper can't be used |
| 2–4 | fs1–fs3 | switches 2–4: the Looper view's slots (since the second round of 1.5), a NAMplifire preset or block, or empty | release: as the switch (a block is toggled, a preset loaded; an empty slot nothing), or while EDIT is on opens `assign` for that slot | as a NAMplifire tile of `perfUser`: `fs%d.txt` the block (`DELAY`) or the preset (`012 LEAD`), `""` empty; `fs%d.picc=72` while the block is on or the preset is the pedal's, `=71` otherwise; `fs%d.pco=63322` |
| 5 | fs4 | LOOP, switch 5: the looper's one-button control | release: a tap (Press, Release) | `fs4.txt="LOOP"`; `fs4.picc`, as the NAMplifire's LOOP light: `75` red recording, `77` red and yellow overdubbing or on a provisional press, `76` yellow playing, `78` (a yellow frame) stopped, `71` empty; `fs4.pco` as `fs0` |
| 6 | fs5 | STOP, switch 6 | release: Stop | `fs5.txt="STOP"`, `fs5.picc=71`; `fs5.pco=42161` while it would do nothing (empty, stopped, no looper) |
| 7 | fs6 | RESTART+DUB, switch 7: the loop again from its start, overdubbing | release: as the switch | `fs6.txt="RESTART\r+DUB"` (two lines, the shorter one centred with spaces), `fs6.picc=71`; `fs6.pco=42161` while it would do nothing (empty, recording, no looper) |
| 8 | fs7 | UNDO / REDO, switch 8 | release: Undo/Redo | `fs7.txt="UNDO"`, `"REDO"` once the last overdub is undone; `fs7.picc=76` (yellow) while an undo is offered, `=75` (red) once undone, `=71` otherwise; `fs7.pco` as `fs0` |
| 9 | stateT | the state (max 16, local; a crop of the sheet, a tile of the strip). A fitted font: the largest no taller than 37 in which the text fits 142 px | release: the next view of the flow, or `page flow` when the flow has one block, as `viewT` on the other view pages | `stateT.font` with every text, then `stateT.txt`: `EMPTY` (`.pco=42161`), `REC` (red, 63943), `PLAY` (yellow, 65030), `DUB` (orange, 64325; also on a provisional press), `STOP` (cream), with ` FULL` (the recording reached the memory's end) or ` WAIT` (an overdub refused for want of a free generation) after it; `NO NAMPLIFIRE` without a ready link, `NO LOOPER` when its DSP 2 has none (or its firmware no request LOOPER), `SDRAM BAD` (red) when DSP 2's memory failed its check; `""` until the first answer. As it loads: `LOOPER` |
| 10 | posBar | the playback's place in the loop: a progress bar (sta 1) between pictures 73 (empty) and 74 (full) | — | `posBar.val=0`…`100`: the place in per cent of the loop's length; 0 while recording, empty and without a looper |
| 11 | timeT | the place and the length, m:ss.t (max 16, dinc31, local) | — | `timeT.txt="0:03.1 / 0:08.0"` with a loop; the length so far while recording (`"0:05.2"`); `""` empty, and without a looper |
| 12 | menu | ≡ | none: the display opens `menu` | — |
| 13 | edit | EDIT, a pencil, 44 px (since the second round of 1.5) | release | as on `perfUser`: `edit.picc=72` while assigning, `=71` otherwise; not global, so send it with every `66 18`. While it is on, a touch on `fs1`–`fs3` opens `assign` for that slot (the firmware sends `page assign`), and the other tiles do nothing. It stays on over `assign` and its picks |

- **As it loads** the tiles have their design texts (CLEAR, LOOP, STOP, RESTART, UNDO) in dinc44, `stateT` says `LOOPER` and `timeT` is empty; nothing is hidden. The page sets `sys1=24` when it loads. The firmware fills everything on `66 18`, and while the page shows sends only what changes (the place about ten times a second while a loop plays).
- The texts and colours the firmware sends need nothing else of the display: all four tile looks keep the cream names readable.
- No part of the page can be hidden, and no live component lies over another.

## Nothing leaves the screen

A tile with a caption or an icon is touched through a hotspot one pixel larger than the tile all round. For six tiles at an edge of the screen that put the hotspot at x −1, or its end at 481 or 273: `rack.rpLoopsH`, `midi.thruH`, `midi.sendToH`, `tempo.clockH`, `tempo.beatH`, `device.aboutH`. Those six tiles are one pixel smaller on the sides at the edge since the last round, so their hotspots end at the edge (`rpLoopsH` 0, 155, 480 × 62; `thruH` 0, 51, 241 × 74; `sendToH` 239, 51, 241 × 74; `clockH` 0, 171, 241 × 101; `beatH` 239, 171, 241 × 101; `aboutH` 0, 199, 241 × 73). Ids, names and reports are unchanged. No component of any page reaches outside 480 × 272 now; `views.ts` checks it.

## Navigation the display does by itself

```
main --edit--> preset            main --menu--> menu
perfLoops --menu--> menu         perfRack --menu--> menu         perfUser --menu--> menu         perfLooper --menu--> menu
menu --> presets | rack | loopNames | flow | midi | tempo | device | amp
menu back --> page sys1 (main, perfLoops, perfRack, perfUser or perfLooper: the one shown last);   menu home --> page sys1, the same
presets --edit--> preset;  preset --msg0..7--> message
rack --rpLoopsH (sys0=6)--> loops;  loops back --> page sys0
back: presets/rack/loopNames/midi/tempo/device --> menu;  preset --> presets;  message --> preset
back: types --> message;  pick --> page sys2 (message or assign: the firmware sets it);  tae --> midi
home on every setup page but assign --> page sys1 (the view page shown last)
```

Page changes the firmware makes, each on a reported touch:

```
main --perfU--> the page of the next view of the flow (or flow, when the flow has one block)
perfLoops / perfRack / perfUser --viewT--> the same;  perfLooper --stateT--> the same
message --mtypeX--> types;  types --t0..t13--> message
message --loopsBtn--> loops (send sys0=4 first) | pick (send sys2=4 first);  pick --p0..p7--> message
preset --link--> assign;  perfUser --fs0..7 while EDIT is on--> assign
assign --pickBtn--> pick (send sys2=19 first);  pick --p0..p7--> assign
assign --back--> preset | perfUser;  assign --home--> the view's page
flow --fs7 (DONE)--> the page of the view at the flow's position;  7 + 8 held --> flow
midi --taeBtn--> tae
amp --bc0..15 (or bk0..15 of a block without an on switch)--> ampParam;  amp --presetT, store--> ampList
ampParam --valT (a choice)--> ampList;  ampList --i0..7--> amp (load) | confirm (store) | ampParam (a value);  ampList --back--> amp | ampParam
amp --back--> menu;  ampParam --back--> amp   (since 1.4 reported; the display used to do these two by itself)
perfUser --learnB--> nothing: learning starts or stops
picks: message --loopsBtn, namP--> ampList (a preset) | amp (a block, a parameter);  message --namA, namB--> ampParam (a value)
       assign --pickBtn--> amp (a NAM block) | ampList (a NAM preset, a NAM function)
       amp --bk/bc--> the page the pick is for (a block) | ampParam (a parameter);  ampParam --n%dH, v%dH--> the page the pick is for (a parameter)
       ampList --i0..7--> the page the pick is for (a preset, a function);  back where the pick opened --> the page the pick is for
```

The firmware also opens and closes `confirm`, sends the page of the stored footswitch mode after power-on, and may send `page main` at any time (for example after a footswitch press while a setup page is open).

## Which firmware works with this display

**Sliders** (1.6, 2026-12-18; made by `tools/nextion-hmi/dev/pedal-1.6/sliders.ts`, two rounds) need the firmware of 1.6 on `message`, `tempo` and `ampParam`. On `message`, `tempo` and `device` four Slider components were appended (`message.numS` 46, `message.valS` 47, `tempo.bpmS` 15, `device.brightS` 21), the captions `numL` and `valL` hold 16 characters, the BPM tile is laid out again (− and + and the number in its upper part) and the BRIGHTNESS tile lost − and + (`brightM`, `brightP` are unused hotspots under their names). On `ampParam` (the second round) every row is a name, a slider and a value (`s0`–`s4`, 44–48, appended; the rows' tiles narrower and no longer joined), the header has tabs for a block's modes (`t0`–`t4`, 49–53), the page count moved between ▲ and ▼ (`pageT`, 54), and the first round's slider over `valT` is retired (`valS`, 43, an unused hotspot under its name). Pictures 79–98 are new; the sheets of `tempo`, `device` and `ampParam` and the background of `ampParam` (66) were drawn again at their ids. No existing page, component, picture or font id moved (`hmi ids OLD --diff NEW`); `src/nextion_ids.h` gains the names of the new components and of pictures 79–98 and nothing else changes in it. `hmi ids display/TotalControl.HMI --firmware` reports no mismatch against the firmware sources of this round as they stood when it was made (25 page ids, 588 touch ids, 166 commands). It compiles in Nextion Editor 1.68.2 with 0 errors and 0 warnings (`TotalControl.tft`, 5,566,600 bytes). In the editor's simulator, touched with a real mouse press, moves and release, each reporting slider sent the bytes above (`numS` `25 04 2E 01 0A 00 FF FF FF` … `25 04 2E 00 52 00 FF FF FF`, `valS` `25 04 2F …`, `bpmS` `25 09 0F 01 71 00 …` to `25 09 0F 00 D9 00 …`, `ampParam.s1` `25 16 2D 01 9C 00 …` to `25 16 2D 00 3D 03 …`), a tab its release (`65 16 32 00 FF FF FF`), and `brightS` set `dim` (and `brightT`) on the press and while moved, `dims` on the release, sending nothing; the slider's pictures changed at run time (`s%d.pic1`, `pic2`) redrew it at once; the simulator draws the pages as `screens/` shows them. Nothing of it has run on the pedal.

With an older firmware on this display: on `message` the sliders stay hidden (the page hides them as it loads and only a firmware of 1.6 shows them), so it works as before; on `ampParam` the sliders and tabs stay hidden in the same way and the rows show text, as before, in narrower tiles (a name has 105 px of din20, a value 110; ▲ and ▼ are shorter); on `tempo` the slider shows the design's 120 BPM whatever the tempo, and its `25` messages are ignored (the receive loop of 1.5 drops a message whose first byte it doesn't know), so it does nothing, while − and +, the number and TAP work as before; on `device` the brightness slider works by itself, as − and + did. A firmware of 1.6 on an older display addresses sliders and tabs that aren't there: the display answers those commands with an error and shows nothing, so a field whose text it hides first (`vis valT,0`, then `vis valS,1`; `vis topF0,0` before the tabs) is left empty.

**The Looper view's slots** (the second round of 1.5, 2026-12-17; the same script) need the firmware of that round: `perfLooper` has EDIT (`edit`, 13, appended), its strip is narrower in the state and the bar (pictures 71–78 drawn again at their ids), and picture 52 (`assign`'s background) has no LOOP and RACK any more, so that a firmware can hide them. No id moved; it compiles in Nextion Editor 1.68.2 with 0 errors and 0 warnings (`TotalControl.tft`, 5,404,740 bytes). With the first round's firmware EDIT does nothing and switches 2–4 stay empty; a firmware of this round on the first round's display has no EDIT to set the slots with, and LOOP and RACK, hidden for a Looper slot, leave their art on `assign`.

**The Looper view** (1.5, 2026-12-17; made by `tools/nextion-hmi/dev/pedal-1.5/looper.ts`) needs the firmware of 1.5 for page 24 `perfLooper` and pictures 71–78, all appended: no existing page, component or picture id moved (`hmi ids OLD --diff NEW`). `hmi ids display/TotalControl.HMI --firmware` reports no mismatch against the firmware of 1.5 (25 page ids, 572 touch ids, 151 commands, with its slots). An older firmware never opens page 24 and works with this display as before. Its first round runs on the pedal since 2026-12-17. A firmware of 1.5 on an older display falls back to `main` and Presets when it asks for page 24 (the display answers that it has no such page).

**The NAMplifire switches** (1.4, 2026-12-13; made by `tools/nextion-hmi/dev/pedal-1.4/nam.ts`) need the firmware of 1.4: `assign` has the NAMplifire's three types (`kS6`–`kS8`, 16–18) and a new layout, `types` has NAMPLIFIRE (`t14`, 19), `perfUser` has LEARN and its line (`learnB`, `learnT`, 22–23), `message` has the NAM tiles (`namP`, `namA`, `namB`, 43–45), and back on `amp` and `ampParam` reports instead of changing the page. No existing id moved (`hmi ids OLD --diff NEW`). With an older firmware back on `amp` and `ampParam` does nothing: home still leaves.

**The AmpliFIRE pages** (pages 21–23, 2026-12-02) need a firmware built with `AMPLIFIRE_LINK` (`docs/AMPLIFIRE-LINK.md`) to show anything but their loading state. Nothing else changed for the firmware: `menu` has the AMPLIFIRE tile (`mAmp`, 11), which the display follows by itself, and its bottom row is four tiles of 120 px. A firmware without the link, or with it and no pedal, shows `amp` as it loads: NO AMPLIFIRE, back and home. `hmi ids display/TotalControl.HMI --firmware` reports no mismatch against the sources with the pages (24 page ids, 550 touch ids, 131 commands). Nothing of it has run on the pedal or with an AmpliFIRE.

**Firmware 1.2** (written 2026-11-30, at the same time as this display and against these tables) is the firmware for it: pages 13–17, the changed `message` page, the Keep picture, the mode buttons and the TAE button all need it. Whether it follows every line here was not checked from the display's side; `hmi ids display/TotalControl.HMI --firmware` compares the two. The display compiles with 0 errors and 0 warnings. Nothing of 1.2 has run on the pedal yet; the last round's changes (names, name fields, load states, edge hotspots) and the keyboard were tried in Nextion Editor's simulator.

**The second round of 1.2** (links, user views, foot pairs; written 2026-11-30 against the contract `CONTRACT-LINKS.md`, revision 5) needs this display for pages 18 and 19 and for everything in the list below. `hmi ids display/TotalControl.HMI --firmware` reports no mismatch against that firmware as it stood when revision 5 of the display was made (20 page ids, 415 touch ids, 123 commands). Nothing of it has run on the pedal.

What the second round changed for the firmware on pages that existed:

- `main`: `perfU` (8) in a free id; `perfL`, `perfR` and `perfU` lit as the 7 + 8 mark; `loop%d.picc` takes the four kind pictures; the bank name is din24 in 110 px.
- `preset`: `link` (21) and `linkI` (22); Revert and Save are narrower.
- `device`: `pairs` (16) and the double-tap stepper `dtap`, `dtapM`, `dtapP`, `dtapT` (17–20); the firmware tile and Factory reset are half as wide and share the bottom row.
- `types`: the tile of the Mode message is drawn `VIEW`.
- `keybdA`: it opens in capitals, and CAPS always reads `CAPS`. Nothing to send.
- every setup page but `assign`: home runs `page sys1`, so the `66` after it names the view's page.
- `assign` and `message` load with their hideable parts hidden and their values blank: send `vis NAME,1` for what applies after every load.
- name fields open the keyboard from anywhere on their tile; 14 hotspots that report nothing were appended (`presets` 21, `preset` 23–24, `rack` 18–19, `loopNames` 22–30).
- names were a font size smaller where 8 capitals did not fit (din24 on the tiles, din20 on the loops of `main`). On the four view pages revision 7 replaced this with the fitted fonts.
- `preset`: the link button is 212 px, Revert 124, Save 144. `perfUser`: `bankT` is 142 px, `swapT` 126.

**Readable from the floor** (revision 7) changed the four view pages for good; a firmware from before it does not fit this display any more:

- `main`: `perfL` (4) and `perfR` (5) are gone and their ids free; `perfU` (8) is NEXT VIEW and has no lit mark; the tiles are 89 high, the bank row 38, the loops 28 a row; `pInf1` and `loop%d` take fitted fonts.
- `perfLoops`: `modeS0`–`modeS3` (1–3, 16), `hold` (15) and `swapT` (17) are gone; `viewT` (18) is new; `fs7` and `fs7s2` are half tiles.
- `perfRack`: `modeS0`–`modeS3` (1–3, 18), `loopsI` (17) and `swapT` (19) are gone; `viewT` (20) is new.
- `perfUser`: `modeS0`–`modeS2` (1–3), `viewS0`–`viewS2` (12–14), `swapT` (19) and `loopsI` (20) are gone; `viewT` (21) is new.
- fonts 8–15 (the fitted family) and the two files `nextion_fonts.h` / `nextion_fonts.cpp`; picture 58.

A firmware that still sends `swapT.txt`, `modeS%d.picc`, `viewS%d.picc` or `perfL.picc` addresses components that no longer exist (the display answers such a command with an error code and shows nothing). When this was made, `hmi ids --firmware` listed exactly those names, from the header installed before this revision (`src/nextion_ids.h`): 22 ids that are free now.

**The view flow** (revisions 6 and 6b) added page 20 `flow` and changed these:

- `menu`: `mFlow` (10); seven tiles, four above and three below.
- `perfLoops`, `perfRack`, `perfUser`: a touch on `swapT` opened `flow`, until revision 7 took `swapT` away.
- pictures 53–57. The firmware uses two of them, by name: `PIC_GEN_FLOW_SHEET_NORMAL` (55) and `PIC_GEN_FLOW_SHEET_LIT` (56).

When this was made the firmware's own provisional header (`src/nextion_ids_pending.h`) had every page and component id of `flow` and `menu` as they are here, and the two picture constants as 53 and 54: they are 55 and 56. `hmi ids --firmware` reports mismatches for that header only because it can't tell which page its enum belongs to.
- `perfUser`: `fs%d` hold two lines (max 16, `\r` between them).
- the four rack-preset pictures (46, 47, 50, 51) are cream, not blue. Same numbers, same use.
- `perfLoops`: `modeS3` (16), `swapT` (17). `perfRack`: `modeS3` (18), `swapT` (19). The mode buttons are 60 × 44.
- `pick`: back runs `page sys2`; `sys2` starts at 4.
- `menu`: nothing changed, but `sys1` can be 18.

With the first round's firmware on this display nothing breaks: no id moved, `pick` still returns to `message` (`sys2` starts at 4), and `perfU`, `modeS3`, `link` and `pairs` do nothing. `swapT` and `link` keep their design texts (`7+8 PRESETS`, `NO LINK`), and `pairs` shows ON.

What the first round of 1.2 changed for the firmware on pages that existed:

- `main`: `perfL` (4) and `perfR` (5) in the free ids; narrower buttons in the bank row.
- `menu`: back runs `page sys1`.
- `preset`: `msg%d` in din20.
- `message`: `actS7` (40), `actS8` (41), `mtypeX` (34), the live captions `numL`, `valL`, `chanL` (35–37), the option button and LOOPS / PICK with live texts (`omniT` 38, `loopsT` 39), `loopsBtn` reports instead of opening `loops`, wider value fields.
- `loops`: Keep is picture 34.
- `midi`: `taeBtn` (19).

**Firmware 1.1** (the rack integration of 2026-11-29) still shows `main` and the setup pages with this display, since no id moved, but:

- LOOPS on `message` does nothing (1.1 leaves opening `loops` to the display), so the loops of a message can't be edited;
- the captions, the option button's text and `MORE` keep their design texts, and Keep still shows as the Off picture with a dimmed name;
- `perfL`, `perfR`, `taeBtn`, `mtypeX`, `actS7` and `actS8` do nothing.

Where 1.1 differed from, or added to, the tables (still true in 1.2 unless the tables above say otherwise):
- The rack-preset target of Quick Save also needs a Rack message with action Press.
- Save stays lit when all 8 messages of the preset are used, so that a press can say why nothing was saved (the Cancel-only message).
- Remote control (CC 0, 2, 5 on the remote channel) defaults to channel 16. CC 1, 3 and 4, which moved between the old pages, now show `main`.
- Preset messages and the clock follow "send to" (DIN, USB or both); the rack link always goes out on DIN, channel 15.
- A footswitch pressed while a setup page is open fires its preset; the display stays on that page.
- `about` on `device` shows the firmware's version only.

**Older firmware** (before 2026-11-29) shows `main` only in part and must not be used with this display:
- it never fills the setup pages (it ignores `66` and `23`);
- its touch handlers act on any page, so touches on setup pages toggle rack loops or change pages;
- its `page %d` redraws open `menu` or `presets` in place of the old performance pages;
- its `"Bank %d"` text does not fit the bank number tile, and it ignores Save (16).

## C enums (`tools/nextion-hmi/hmi ids display/TotalControl.HMI --format c`)

This is `src/nextion_ids.h`. The list includes components that do not report touches (crops of the art, headers, captions) and the pictures the firmware never sends (`PIC_MESSAGE_BG`, `PIC_KEYBD_BG`, `PIC_ASSIGN_BG`). For the ones that do, see the tables above. Timers and variables are left out (`optSync` on `message`).

```c
// Nextion display ids of TotalControl.HMI. Generated by `hmi ids --format c`; do not edit by hand.
// An id is a position: of the page among the pages, of the component in its page.

enum NEXTION_PAGE {
  MAIN_PAGE = 0,
  MENU_PAGE = 1,
  PRESETS_PAGE = 2,
  PRESET_PAGE = 3,
  MESSAGE_PAGE = 4,
  LOOPS_PAGE = 5,
  RACK_PAGE = 6,
  LOOP_NAMES_PAGE = 7,
  MIDI_PAGE = 8,
  TEMPO_PAGE = 9,
  DEVICE_PAGE = 10,
  CONFIRM_PAGE = 11,
  KEYBD_A_PAGE = 12,
  PERF_LOOPS_PAGE = 13,
  PERF_RACK_PAGE = 14,
  TYPES_PAGE = 15,
  PICK_PAGE = 16,
  TAE_PAGE = 17,
  PERF_USER_PAGE = 18,
  ASSIGN_PAGE = 19,
  FLOW_PAGE = 20,
  AMP_PAGE = 21,
  AMP_PARAM_PAGE = 22,
  AMP_LIST_PAGE = 23,
  PERF_LOOPER_PAGE = 24
};

// Page main (id 0)
enum NEXTION_MAIN_IDS {
  MAIN_P_INF0 = 1,
  MAIN_P_INF1 = 2,
  MAIN_EDIT = 3,
  MAIN_BANK_UP = 6,
  MAIN_BANK_DOWN = 7,
  MAIN_PERF_U = 8,
  MAIN_MENU = 10,
  MAIN_R0 = 11,
  MAIN_R1 = 12,
  MAIN_R2 = 13,
  MAIN_R3 = 14,
  MAIN_R4 = 15,
  MAIN_SAVE = 16,
  MAIN_R5 = 17,
  MAIN_R6 = 18,
  MAIN_R7 = 19,
  MAIN_R8 = 20,
  MAIN_LOOP0 = 21,
  MAIN_LOOP1 = 22,
  MAIN_LOOP2 = 23,
  MAIN_LOOP3 = 24,
  MAIN_LOOP4 = 25,
  MAIN_LOOP5 = 26,
  MAIN_LOOP6 = 27,
  MAIN_LOOP7 = 28,
  MAIN_P_INF2 = 36
};

// Page menu (id 1)
enum NEXTION_MENU_IDS {
  MENU_BACK = 1,
  MENU_TOP = 2,
  MENU_HOME = 3,
  MENU_M_PRESETS = 4,
  MENU_M_RACK = 5,
  MENU_M_LOOPS = 6,
  MENU_M_MIDI = 7,
  MENU_M_TEMPO = 8,
  MENU_M_DEVICE = 9,
  MENU_M_FLOW = 10,
  MENU_M_AMP = 11
};

// Page presets (id 2)
enum NEXTION_PRESETS_IDS {
  PRESETS_BACK = 1,
  PRESETS_TOP = 2,
  PRESETS_HOME = 3,
  PRESETS_BANK = 4,
  PRESETS_BANK_M = 5,
  PRESETS_BANK_P = 6,
  PRESETS_BANK_T = 7,
  PRESETS_BANK_NAME_A = 8,
  PRESETS_BANK_NAME = 9,
  PRESETS_PRE0 = 10,
  PRESETS_PRE1 = 11,
  PRESETS_PRE2 = 12,
  PRESETS_PRE3 = 13,
  PRESETS_PRE4 = 14,
  PRESETS_PRE5 = 15,
  PRESETS_PRE6 = 16,
  PRESETS_PRE7 = 17,
  PRESETS_COPY = 18,
  PRESETS_PASTE = 19,
  PRESETS_EDIT = 20,
  PRESETS_BANK_NAME_K = 21
};

// Page preset (id 3)
enum NEXTION_PRESET_IDS {
  PRESET_BACK = 1,
  PRESET_TOP = 2,
  PRESET_HOME = 3,
  PRESET_TOP_F0 = 4,
  PRESET_TOP_F1 = 5,
  PRESET_PNAME_A = 6,
  PRESET_PNAME = 7,
  PRESET_TNAME_A = 8,
  PRESET_TNAME = 9,
  PRESET_MSG0 = 10,
  PRESET_MSG1 = 11,
  PRESET_MSG2 = 12,
  PRESET_MSG3 = 13,
  PRESET_MSG4 = 14,
  PRESET_MSG5 = 15,
  PRESET_MSG6 = 16,
  PRESET_MSG7 = 17,
  PRESET_REVERT = 18,
  PRESET_SAVE = 19,
  PRESET_PMODE = 20,
  PRESET_LINK = 21,
  PRESET_LINK_I = 22,
  PRESET_PNAME_K = 23,
  PRESET_TNAME_K = 24
};

// Page message (id 4)
enum NEXTION_MESSAGE_IDS {
  MESSAGE_BACK = 1,
  MESSAGE_TOP = 2,
  MESSAGE_HOME = 3,
  MESSAGE_TOP_F0 = 4,
  MESSAGE_ACT = 5,
  MESSAGE_ACT_S0 = 6,
  MESSAGE_ACT_S1 = 7,
  MESSAGE_ACT_S2 = 8,
  MESSAGE_ACT_S3 = 9,
  MESSAGE_ACT_S4 = 10,
  MESSAGE_ACT_S5 = 11,
  MESSAGE_MTYPE = 12,
  MESSAGE_MTYPE_S0 = 13,
  MESSAGE_MTYPE_S1 = 14,
  MESSAGE_MTYPE_S2 = 15,
  MESSAGE_MTYPE_S3 = 16,
  MESSAGE_MTYPE_S4 = 17,
  MESSAGE_NUM = 18,
  MESSAGE_NUM_M = 19,
  MESSAGE_NUM_P = 20,
  MESSAGE_NUM_T = 21,
  MESSAGE_VAL = 22,
  MESSAGE_VAL_M = 23,
  MESSAGE_VAL_P = 24,
  MESSAGE_VAL_T = 25,
  MESSAGE_CHAN = 26,
  MESSAGE_CHAN_M = 27,
  MESSAGE_CHAN_P = 28,
  MESSAGE_CHAN_T = 29,
  MESSAGE_OMNI = 30,
  MESSAGE_LOOPS_BTN = 31,
  MESSAGE_CLEAR = 32,
  MESSAGE_ACT_S6 = 33,
  MESSAGE_MTYPE_X = 34,
  MESSAGE_NUM_L = 35,
  MESSAGE_VAL_L = 36,
  MESSAGE_CHAN_L = 37,
  MESSAGE_OMNI_T = 38,
  MESSAGE_LOOPS_T = 39,
  MESSAGE_ACT_S7 = 40,
  MESSAGE_ACT_S8 = 41,
  MESSAGE_NAM_P = 43,
  MESSAGE_NAM_A = 44,
  MESSAGE_NAM_B = 45,
  MESSAGE_NUM_S = 46,
  MESSAGE_VAL_S = 47
};

// Page loops (id 5)
enum NEXTION_LOOPS_IDS {
  LOOPS_BACK = 1,
  LOOPS_TOP = 2,
  LOOPS_HOME = 3,
  LOOPS_TOP_F0 = 4,
  LOOPS_LS0 = 5,
  LOOPS_LS1 = 6,
  LOOPS_LS2 = 7,
  LOOPS_LS3 = 8,
  LOOPS_LS4 = 9,
  LOOPS_LS5 = 10,
  LOOPS_LS6 = 11,
  LOOPS_LS7 = 12,
  LOOPS_LS8 = 13,
  LOOPS_HINT_A = 14,
  LOOPS_HINT = 15
};

// Page rack (id 6)
enum NEXTION_RACK_IDS {
  RACK_BACK = 1,
  RACK_TOP = 2,
  RACK_HOME = 3,
  RACK_RP = 4,
  RACK_RP_M = 5,
  RACK_RP_P = 6,
  RACK_RP_T = 7,
  RACK_RP_NAME_A = 8,
  RACK_RP_NAME = 9,
  RACK_RP_BANK_A = 10,
  RACK_RP_BANK = 11,
  RACK_RP_SEND = 12,
  RACK_RP_LOOPS_A = 13,
  RACK_RP_LOOPS = 14,
  RACK_RP_LOOPS_H = 15,
  RACK_RP_REVERT = 16,
  RACK_RP_SAVE = 17,
  RACK_RP_NAME_K = 18,
  RACK_RP_BANK_K = 19
};

// Page loopNames (id 7)
enum NEXTION_LOOP_NAMES_IDS {
  LOOP_NAMES_BACK = 1,
  LOOP_NAMES_TOP = 2,
  LOOP_NAMES_HOME = 3,
  LOOP_NAMES_LN0_A = 4,
  LOOP_NAMES_LN0 = 5,
  LOOP_NAMES_LN1_A = 6,
  LOOP_NAMES_LN1 = 7,
  LOOP_NAMES_LN2_A = 8,
  LOOP_NAMES_LN2 = 9,
  LOOP_NAMES_LN3_A = 10,
  LOOP_NAMES_LN3 = 11,
  LOOP_NAMES_LN4_A = 12,
  LOOP_NAMES_LN4 = 13,
  LOOP_NAMES_LN5_A = 14,
  LOOP_NAMES_LN5 = 15,
  LOOP_NAMES_LN6_A = 16,
  LOOP_NAMES_LN6 = 17,
  LOOP_NAMES_LN7_A = 18,
  LOOP_NAMES_LN7 = 19,
  LOOP_NAMES_LN8_A = 20,
  LOOP_NAMES_LN8 = 21,
  LOOP_NAMES_LN0_K = 22,
  LOOP_NAMES_LN1_K = 23,
  LOOP_NAMES_LN2_K = 24,
  LOOP_NAMES_LN3_K = 25,
  LOOP_NAMES_LN4_K = 26,
  LOOP_NAMES_LN5_K = 27,
  LOOP_NAMES_LN6_K = 28,
  LOOP_NAMES_LN7_K = 29,
  LOOP_NAMES_LN8_K = 30
};

// Page midi (id 8)
enum NEXTION_MIDI_IDS {
  MIDI_BACK = 1,
  MIDI_TOP = 2,
  MIDI_HOME = 3,
  MIDI_THRU_A = 4,
  MIDI_THRU = 5,
  MIDI_THRU_H = 6,
  MIDI_SEND_TO_A = 7,
  MIDI_SEND_TO = 8,
  MIDI_SEND_TO_H = 9,
  MIDI_REMOTE = 10,
  MIDI_REMOTE_M = 11,
  MIDI_REMOTE_P = 12,
  MIDI_REMOTE_T = 13,
  MIDI_RACK_CH = 14,
  MIDI_RACK_CH_M = 15,
  MIDI_RACK_CH_P = 16,
  MIDI_RACK_CH_T = 17,
  MIDI_NOTE = 18,
  MIDI_TAE_BTN = 19
};

// Page tempo (id 9)
enum NEXTION_TEMPO_IDS {
  TEMPO_BACK = 1,
  TEMPO_TOP = 2,
  TEMPO_HOME = 3,
  TEMPO_BPM = 4,
  TEMPO_BPM_M = 5,
  TEMPO_BPM_P = 6,
  TEMPO_BPM_T = 7,
  TEMPO_TAP = 8,
  TEMPO_CLOCK_A = 9,
  TEMPO_CLOCK = 10,
  TEMPO_CLOCK_H = 11,
  TEMPO_BEAT_A = 12,
  TEMPO_BEAT = 13,
  TEMPO_BEAT_H = 14,
  TEMPO_BPM_S = 15
};

// Page device (id 10)
enum NEXTION_DEVICE_IDS {
  DEVICE_BACK = 1,
  DEVICE_TOP = 2,
  DEVICE_HOME = 3,
  DEVICE_BRIGHT = 4,
  DEVICE_BRIGHT_M = 5,
  DEVICE_BRIGHT_P = 6,
  DEVICE_BRIGHT_T = 7,
  DEVICE_LPRESS = 8,
  DEVICE_LPRESS_M = 9,
  DEVICE_LPRESS_P = 10,
  DEVICE_LPRESS_T = 11,
  DEVICE_ABOUT_A = 12,
  DEVICE_ABOUT = 13,
  DEVICE_ABOUT_H = 14,
  DEVICE_RESET = 15,
  DEVICE_PAIRS = 16,
  DEVICE_DTAP = 17,
  DEVICE_DTAP_M = 18,
  DEVICE_DTAP_P = 19,
  DEVICE_DTAP_T = 20,
  DEVICE_BRIGHT_S = 21
};

// Page confirm (id 11)
enum NEXTION_CONFIRM_IDS {
  CONFIRM_ASK = 1,
  CONFIRM_ASK_B0 = 2,
  CONFIRM_ASK_B1 = 3,
  CONFIRM_ASK_T = 4,
  CONFIRM_ASK_D = 5
};

// Page keybdA (id 12)
enum NEXTION_KEYBD_A_IDS {
  KEYBD_A_B0 = 3,
  KEYBD_A_B251 = 4,
  KEYBD_A_B210 = 5,
  KEYBD_A_B1 = 6,
  KEYBD_A_B2 = 7,
  KEYBD_A_B3 = 8,
  KEYBD_A_B4 = 9,
  KEYBD_A_B5 = 10,
  KEYBD_A_B6 = 11,
  KEYBD_A_B7 = 12,
  KEYBD_A_B8 = 13,
  KEYBD_A_B200 = 14,
  KEYBD_A_B20 = 15,
  KEYBD_A_B21 = 16,
  KEYBD_A_B22 = 17,
  KEYBD_A_B23 = 18,
  KEYBD_A_B24 = 19,
  KEYBD_A_B25 = 20,
  KEYBD_A_B26 = 21,
  KEYBD_A_B27 = 22,
  KEYBD_A_B28 = 23,
  KEYBD_A_B220 = 24,
  KEYBD_A_B40 = 25,
  KEYBD_A_B41 = 26,
  KEYBD_A_B42 = 27,
  KEYBD_A_B43 = 28,
  KEYBD_A_B44 = 29,
  KEYBD_A_B45 = 30,
  KEYBD_A_B46 = 31,
  KEYBD_A_B230 = 32,
  KEYBD_A_B240 = 33,
  KEYBD_A_B242 = 34,
  KEYBD_A_B241 = 35,
  KEYBD_A_B243 = 36,
  KEYBD_A_B231 = 37,
  KEYBD_A_B244 = 38,
  KEYBD_A_REFSHOW = 39,
  KEYBD_A_SHOW = 42,
  KEYBD_A_B249 = 45,
  KEYBD_A_B201 = 46,
  KEYBD_A_B9 = 47,
  KEYBD_A_B232 = 48
};

// Page perfLoops (id 13)
enum NEXTION_PERF_LOOPS_IDS {
  PERF_LOOPS_FS0 = 4,
  PERF_LOOPS_FS1 = 5,
  PERF_LOOPS_FS2 = 6,
  PERF_LOOPS_FS3 = 7,
  PERF_LOOPS_FS4 = 8,
  PERF_LOOPS_FS5 = 9,
  PERF_LOOPS_FS6 = 10,
  PERF_LOOPS_FS7 = 11,
  PERF_LOOPS_FS7S2 = 12,
  PERF_LOOPS_SAVE = 13,
  PERF_LOOPS_MENU = 14,
  PERF_LOOPS_VIEW_T = 18
};

// Page perfRack (id 14)
enum NEXTION_PERF_RACK_IDS {
  PERF_RACK_FS0 = 4,
  PERF_RACK_FS1 = 5,
  PERF_RACK_FS2 = 6,
  PERF_RACK_FS3 = 7,
  PERF_RACK_FS4 = 8,
  PERF_RACK_FS5 = 9,
  PERF_RACK_FS6 = 10,
  PERF_RACK_FS7 = 11,
  PERF_RACK_PAGE_M = 12,
  PERF_RACK_PAGE_P = 13,
  PERF_RACK_PAGE_T = 14,
  PERF_RACK_LOOPS_T = 15,
  PERF_RACK_MENU = 16,
  PERF_RACK_VIEW_T = 20
};

// Page types (id 15)
enum NEXTION_TYPES_IDS {
  TYPES_BACK = 1,
  TYPES_TOP = 2,
  TYPES_HOME = 3,
  TYPES_TOP_F0 = 4,
  TYPES_T0 = 5,
  TYPES_T1 = 6,
  TYPES_T2 = 7,
  TYPES_T3 = 8,
  TYPES_T4 = 9,
  TYPES_T5 = 10,
  TYPES_T6 = 11,
  TYPES_T7 = 12,
  TYPES_T8 = 13,
  TYPES_T9 = 14,
  TYPES_T10 = 15,
  TYPES_T11 = 16,
  TYPES_T12 = 17,
  TYPES_T13 = 18,
  TYPES_T14 = 19
};

// Page pick (id 16)
enum NEXTION_PICK_IDS {
  PICK_BACK = 1,
  PICK_TOP = 2,
  PICK_HOME = 3,
  PICK_TOP_F0 = 4,
  PICK_BANK_M = 5,
  PICK_BANK_P = 6,
  PICK_BANK_T = 7,
  PICK_BANK_NAME = 8,
  PICK_P0 = 9,
  PICK_P1 = 10,
  PICK_P2 = 11,
  PICK_P3 = 12,
  PICK_P4 = 13,
  PICK_P5 = 14,
  PICK_P6 = 15,
  PICK_P7 = 16
};

// Page tae (id 17)
enum NEXTION_TAE_IDS {
  TAE_BACK = 1,
  TAE_TOP = 2,
  TAE_HOME = 3,
  TAE_CH_M = 4,
  TAE_CH_P = 5,
  TAE_CH_T = 6,
  TAE_F0_M = 7,
  TAE_F0_P = 8,
  TAE_F0_T = 9,
  TAE_F1_M = 10,
  TAE_F1_P = 11,
  TAE_F1_T = 12,
  TAE_F2_M = 13,
  TAE_F2_P = 14,
  TAE_F2_T = 15,
  TAE_F3_M = 16,
  TAE_F3_P = 17,
  TAE_F3_T = 18,
  TAE_F4_M = 19,
  TAE_F4_P = 20,
  TAE_F4_T = 21,
  TAE_F5_M = 22,
  TAE_F5_P = 23,
  TAE_F5_T = 24,
  TAE_F6_M = 25,
  TAE_F6_P = 26,
  TAE_F6_T = 27,
  TAE_NOTE = 28,
  TAE_NOTE2 = 29,
  TAE_CAP0 = 30,
  TAE_CAP1 = 31,
  TAE_CAP2 = 32,
  TAE_CAP3 = 33,
  TAE_CAP4 = 34,
  TAE_CAP5 = 35,
  TAE_CAP6 = 36,
  TAE_CAP7 = 37
};

// Page perfUser (id 18)
enum NEXTION_PERF_USER_IDS {
  PERF_USER_FS0 = 4,
  PERF_USER_FS1 = 5,
  PERF_USER_FS2 = 6,
  PERF_USER_FS3 = 7,
  PERF_USER_FS4 = 8,
  PERF_USER_FS5 = 9,
  PERF_USER_FS6 = 10,
  PERF_USER_FS7 = 11,
  PERF_USER_EDIT = 15,
  PERF_USER_MENU = 16,
  PERF_USER_BANK_T = 17,
  PERF_USER_LOOPS_T = 18,
  PERF_USER_VIEW_T = 21,
  PERF_USER_LEARN_B = 22,
  PERF_USER_LEARN_T = 23
};

// Page assign (id 19)
enum NEXTION_ASSIGN_IDS {
  ASSIGN_BACK = 1,
  ASSIGN_TOP = 2,
  ASSIGN_HOME = 3,
  ASSIGN_TOP_F0 = 4,
  ASSIGN_K_S0 = 5,
  ASSIGN_K_S1 = 6,
  ASSIGN_K_S2 = 7,
  ASSIGN_K_S3 = 8,
  ASSIGN_K_S4 = 9,
  ASSIGN_K_S5 = 10,
  ASSIGN_TGT_M = 11,
  ASSIGN_TGT_P = 12,
  ASSIGN_TGT_T = 13,
  ASSIGN_PICK_BTN = 14,
  ASSIGN_MOM = 15,
  ASSIGN_K_S6 = 16,
  ASSIGN_K_S7 = 17,
  ASSIGN_K_S8 = 18
};

// Page flow (id 20)
enum NEXTION_FLOW_IDS {
  FLOW_FS0 = 1,
  FLOW_FS1 = 2,
  FLOW_FS2 = 3,
  FLOW_FS3 = 4,
  FLOW_FS4 = 5,
  FLOW_FS5 = 6,
  FLOW_FS6 = 7,
  FLOW_FS7 = 8,
  FLOW_B0 = 9,
  FLOW_B1 = 10,
  FLOW_B2 = 11,
  FLOW_B3 = 12,
  FLOW_B4 = 13,
  FLOW_B5 = 14,
  FLOW_B6 = 15,
  FLOW_B7 = 16,
  FLOW_HINT = 17,
  FLOW_UNDO_T = 18,
  FLOW_DONE_T = 19
};

// Page amp (id 21)
enum NEXTION_AMP_IDS {
  AMP_BACK = 1,
  AMP_TOP = 2,
  AMP_HOME = 3,
  AMP_TOP_F0 = 4,
  AMP_TOP_F1 = 5,
  AMP_PRESET_M = 6,
  AMP_PRESET_T = 7,
  AMP_PRESET_P = 8,
  AMP_PNAME_A = 9,
  AMP_PNAME = 10,
  AMP_STORE = 11,
  AMP_BK0 = 12,
  AMP_BK1 = 13,
  AMP_BK2 = 14,
  AMP_BK3 = 15,
  AMP_BK4 = 16,
  AMP_BK5 = 17,
  AMP_BK6 = 18,
  AMP_BK7 = 19,
  AMP_BK8 = 20,
  AMP_BK9 = 21,
  AMP_BK10 = 22,
  AMP_BK11 = 23,
  AMP_BK12 = 24,
  AMP_BK13 = 25,
  AMP_BK14 = 26,
  AMP_BK15 = 27,
  AMP_BC0 = 28,
  AMP_BC1 = 29,
  AMP_BC2 = 30,
  AMP_BC3 = 31,
  AMP_BC4 = 32,
  AMP_BC5 = 33,
  AMP_BC6 = 34,
  AMP_BC7 = 35,
  AMP_BC8 = 36,
  AMP_BC9 = 37,
  AMP_BC10 = 38,
  AMP_BC11 = 39,
  AMP_BC12 = 40,
  AMP_BC13 = 41,
  AMP_BC14 = 42,
  AMP_BC15 = 43,
  AMP_PNAME_K = 44,
  AMP_MSG_T = 45,
  AMP_MSG_D = 46
};

// Page ampParam (id 22)
enum NEXTION_AMP_PARAM_IDS {
  AMP_PARAM_BACK = 1,
  AMP_PARAM_TOP = 2,
  AMP_PARAM_HOME = 3,
  AMP_PARAM_TOP_F0 = 4,
  AMP_PARAM_TOP_F1 = 5,
  AMP_PARAM_N0_A = 6,
  AMP_PARAM_N0 = 7,
  AMP_PARAM_N0_H = 8,
  AMP_PARAM_N1_A = 9,
  AMP_PARAM_N1 = 10,
  AMP_PARAM_N1_H = 11,
  AMP_PARAM_N2_A = 12,
  AMP_PARAM_N2 = 13,
  AMP_PARAM_N2_H = 14,
  AMP_PARAM_N3_A = 15,
  AMP_PARAM_N3 = 16,
  AMP_PARAM_N3_H = 17,
  AMP_PARAM_N4_A = 18,
  AMP_PARAM_N4 = 19,
  AMP_PARAM_N4_H = 20,
  AMP_PARAM_V0_A = 21,
  AMP_PARAM_V0 = 22,
  AMP_PARAM_V0_H = 23,
  AMP_PARAM_V1_A = 24,
  AMP_PARAM_V1 = 25,
  AMP_PARAM_V1_H = 26,
  AMP_PARAM_V2_A = 27,
  AMP_PARAM_V2 = 28,
  AMP_PARAM_V2_H = 29,
  AMP_PARAM_V3_A = 30,
  AMP_PARAM_V3 = 31,
  AMP_PARAM_V3_H = 32,
  AMP_PARAM_V4_A = 33,
  AMP_PARAM_V4 = 34,
  AMP_PARAM_V4_H = 35,
  AMP_PARAM_UP_B = 36,
  AMP_PARAM_DOWN_B = 37,
  AMP_PARAM_BIG_M = 38,
  AMP_PARAM_FINE_M = 39,
  AMP_PARAM_VAL_T = 40,
  AMP_PARAM_FINE_P = 41,
  AMP_PARAM_BIG_P = 42,
  AMP_PARAM_VAL_S = 43,
  AMP_PARAM_S0 = 44,
  AMP_PARAM_S1 = 45,
  AMP_PARAM_S2 = 46,
  AMP_PARAM_S3 = 47,
  AMP_PARAM_S4 = 48,
  AMP_PARAM_T0 = 49,
  AMP_PARAM_T1 = 50,
  AMP_PARAM_T2 = 51,
  AMP_PARAM_T3 = 52,
  AMP_PARAM_T4 = 53,
  AMP_PARAM_PAGE_T = 54
};

// Page ampList (id 23)
enum NEXTION_AMP_LIST_IDS {
  AMP_LIST_BACK = 1,
  AMP_LIST_TOP = 2,
  AMP_LIST_HOME = 3,
  AMP_LIST_TOP_F0 = 4,
  AMP_LIST_PAGE_M = 5,
  AMP_LIST_PAGE_P = 6,
  AMP_LIST_PAGE_T = 7,
  AMP_LIST_I0_A = 8,
  AMP_LIST_I0 = 9,
  AMP_LIST_I0_H = 10,
  AMP_LIST_I1_A = 11,
  AMP_LIST_I1 = 12,
  AMP_LIST_I1_H = 13,
  AMP_LIST_I2_A = 14,
  AMP_LIST_I2 = 15,
  AMP_LIST_I2_H = 16,
  AMP_LIST_I3_A = 17,
  AMP_LIST_I3 = 18,
  AMP_LIST_I3_H = 19,
  AMP_LIST_I4_A = 20,
  AMP_LIST_I4 = 21,
  AMP_LIST_I4_H = 22,
  AMP_LIST_I5_A = 23,
  AMP_LIST_I5 = 24,
  AMP_LIST_I5_H = 25,
  AMP_LIST_I6_A = 26,
  AMP_LIST_I6 = 27,
  AMP_LIST_I6_H = 28,
  AMP_LIST_I7_A = 29,
  AMP_LIST_I7 = 30,
  AMP_LIST_I7_H = 31
};

// Page perfLooper (id 24)
enum NEXTION_PERF_LOOPER_IDS {
  PERF_LOOPER_FS0 = 1,
  PERF_LOOPER_FS1 = 2,
  PERF_LOOPER_FS2 = 3,
  PERF_LOOPER_FS3 = 4,
  PERF_LOOPER_FS4 = 5,
  PERF_LOOPER_FS5 = 6,
  PERF_LOOPER_FS6 = 7,
  PERF_LOOPER_FS7 = 8,
  PERF_LOOPER_STATE_T = 9,
  PERF_LOOPER_POS_BAR = 10,
  PERF_LOOPER_TIME_T = 11,
  PERF_LOOPER_MENU = 12,
  PERF_LOOPER_EDIT = 13
};

// Pictures (the numbers pic and picc attributes take)
enum NEXTION_PICTURE {
  PIC_GEN_MENU_SHEET_NORMAL = 0,
  PIC_GEN_MENU_SHEET_LIT = 1,
  PIC_GEN_MAIN_SHEET_NORMAL = 2,
  PIC_GEN_MAIN_SHEET_LIT = 3,
  PIC_GEN_PRESETS_SHEET_NORMAL = 4,
  PIC_GEN_PRESETS_SHEET_LIT = 5,
  PIC_GEN_PRESET_SHEET_NORMAL = 6,
  PIC_GEN_PRESET_SHEET_LIT = 7,
  PIC_GEN_MESSAGE_SHEET_NORMAL = 8,
  PIC_GEN_MESSAGE_SHEET_LIT = 9,
  PIC_GEN_LOOPS_SHEET_NORMAL = 10,
  PIC_GEN_LOOPS_SHEET_LIT = 11,
  PIC_GEN_RACK_SHEET_NORMAL = 12,
  PIC_GEN_RACK_SHEET_LIT = 13,
  PIC_GEN_LOOP_NAMES_SHEET_NORMAL = 14,
  PIC_GEN_LOOP_NAMES_SHEET_LIT = 15,
  PIC_GEN_MIDI_SHEET_NORMAL = 16,
  PIC_GEN_MIDI_SHEET_LIT = 17,
  PIC_GEN_TEMPO_SHEET_NORMAL = 18,
  PIC_GEN_TEMPO_SHEET_LIT = 19,
  PIC_GEN_DEVICE_SHEET_NORMAL = 20,
  PIC_GEN_DEVICE_SHEET_LIT = 21,
  PIC_GEN_CONFIRM_SHEET_NORMAL = 22,
  PIC_GEN_CONFIRM_SHEET_LIT = 23,
  PIC_GEN_PERF_LOOPS_SHEET_NORMAL = 24,
  PIC_GEN_PERF_LOOPS_SHEET_LIT = 25,
  PIC_GEN_PERF_RACK_SHEET_NORMAL = 26,
  PIC_GEN_PERF_RACK_SHEET_LIT = 27,
  PIC_GEN_TYPES_SHEET_NORMAL = 28,
  PIC_GEN_TYPES_SHEET_LIT = 29,
  PIC_GEN_PICK_SHEET_NORMAL = 30,
  PIC_GEN_PICK_SHEET_LIT = 31,
  PIC_GEN_TAE_SHEET_NORMAL = 32,
  PIC_GEN_TAE_SHEET_LIT = 33,
  PIC_LOOPS_KEEP = 34,
  PIC_MESSAGE_BG = 35,
  PIC_KEYBD_BG = 36,
  PIC_KEYBD_BG_LIT = 37,
  PIC_GEN_KEYBD_A_SHEET_NORMAL = 38,
  PIC_GEN_KEYBD_A_SHEET_LIT = 39,
  PIC_GEN_PERF_USER_SHEET_NORMAL = 40,
  PIC_GEN_PERF_USER_SHEET_LIT = 41,
  PIC_GEN_ASSIGN_SHEET_NORMAL = 42,
  PIC_GEN_ASSIGN_SHEET_LIT = 43,
  PIC_MAIN_LOOP = 44,
  PIC_MAIN_LOOP_LIT = 45,
  PIC_MAIN_RACK = 46,
  PIC_MAIN_RACK_LIT = 47,
  PIC_VIEW_LOOP = 48,
  PIC_VIEW_LOOP_LIT = 49,
  PIC_VIEW_RACK = 50,
  PIC_VIEW_RACK_LIT = 51,
  PIC_ASSIGN_BG = 52,
  PIC_FLOW_UNDER = 53,
  PIC_FLOW_UNDER_LIT = 54,
  PIC_GEN_FLOW_SHEET_NORMAL = 55,
  PIC_GEN_FLOW_SHEET_LIT = 56,
  PIC_FLOW_BG = 57,
  PIC_LOOPS_UNDER = 58,
  PIC_GEN_AMP_SHEET_NORMAL = 59,
  PIC_GEN_AMP_SHEET_LIT = 60,
  PIC_GEN_AMP_PARAM_SHEET_NORMAL = 61,
  PIC_GEN_AMP_PARAM_SHEET_LIT = 62,
  PIC_GEN_AMP_LIST_SHEET_NORMAL = 63,
  PIC_GEN_AMP_LIST_SHEET_LIT = 64,
  PIC_AMP_BG = 65,
  PIC_AMPPARAM_BG = 66,
  PIC_AMPLIST_BG = 67,
  PIC_PERFUSER_NAM = 68,
  PIC_PERFUSER_NAM_LIT = 69,
  PIC_MESSAGE_NAM = 70,
  PIC_GEN_PERF_LOOPER_SHEET_NORMAL = 71,
  PIC_GEN_PERF_LOOPER_SHEET_LIT = 72,
  PIC_GEN_PERF_LOOPER_POS_BAR_NORMAL = 73,
  PIC_GEN_PERF_LOOPER_POS_BAR_ON = 74,
  PIC_LOOPER_RED = 75,
  PIC_LOOPER_YELLOW = 76,
  PIC_LOOPER_DUB = 77,
  PIC_LOOPER_STOP = 78,
  PIC_TEMPO_UNDER = 79,
  PIC_TEMPO_UNDER_LIT = 80,
  PIC_DEVICE_UNDER = 81,
  PIC_SLIDER_KNOB = 82,
  PIC_SLIDER_MESSAGE_NUM = 83,
  PIC_SLIDER_MESSAGE_NUM_LIT = 84,
  PIC_SLIDER_MESSAGE_VAL = 85,
  PIC_SLIDER_MESSAGE_VAL_LIT = 86,
  PIC_SLIDER_TEMPO_BPM = 87,
  PIC_SLIDER_TEMPO_BPM_LIT = 88,
  PIC_SLIDER_DEVICE_BRIGHT = 89,
  PIC_SLIDER_DEVICE_BRIGHT_LIT = 90,
  PIC_SLIDER_ROW = 91,
  PIC_SLIDER_ROW_PASSED = 92,
  PIC_SLIDER_ROW_PASSED_LIT = 93,
  PIC_SLIDER_ROW_KNOB = 94,
  PIC_SLIDER_ROW_KNOB_LIT = 95,
  PIC_AMPPARAM_TABS = 96,
  PIC_AMPPARAM_TABS_LIT = 97,
  PIC_AMPPARAM_TABS_NONE = 98
};
```

## The fitted fonts, for the firmware

`nextion_fonts.h`, as `views.ts` writes it (`nextion_fonts.cpp` beside it holds `FIT_FONTS[]`: for each font its id, its height and 95 widths):

```c
// The fitted fonts of TotalControl.HMI. Generated by tools/nextion-hmi/dev/pedal-1.2/views.ts; do not edit by hand.
// DIN Condensed Bold at 8 heights (dinc24, dinc31, dinc37, dinc44, dinc54, dinc66, dinc80, dinc108). A tile's text is drawn in the largest of them
// in which it fits the tile's box: narrower than the box's width by the widths below, not taller than its height.
#pragma once
#include <stdint.h>

// One entry per fitted font, smallest first.
struct NextionFitFont {
  uint8_t id;          // the font's number in the display project
  uint8_t height;      // pixels
  uint8_t widths[95];  // advance of each character 0x20..0x7E, as the display draws it
};
extern const NextionFitFont FIT_FONTS[];
const uint8_t FIT_FONT_COUNT = 8;

// The box a text may fill, per kind of tile: inner width and height in pixels.
// One pair per place the firmware fits a text.
enum : uint16_t {
  FIT_MAIN_PRESET_W = 106, FIT_MAIN_PRESET_H = 81,    // main loop0..loop7
  FIT_MAIN_BANK_W = 182, FIT_MAIN_BANK_H = 32,        // main pInf1
  FIT_LOOPS_TILE_W = 106, FIT_LOOPS_TILE_H = 109,     // perfLoops fs0..fs6
  FIT_LOOPS_HALF_W = 106, FIT_LOOPS_HALF_H = 44,      // perfLoops fs7, fs7s2
  FIT_RACK_TILE_W = 106, FIT_RACK_TILE_H = 109,       // perfRack fs0..fs7
  FIT_VIEW_TILE_W = 106, FIT_VIEW_TILE_H = 109,       // perfUser fs0..fs7, one line
  FIT_VIEW_LINE_H = 54,                               // perfUser fs0..fs7, each of two lines
};
```
