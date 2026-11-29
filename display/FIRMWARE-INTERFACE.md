# Display interface: TotalControl.HMI

For whoever writes the controller firmware. Display: NX4827P043_011, 480 × 272, direction 0, iso-8859-1. Serial at 921600 baud; the startup script sets the baud. Every command and every message ends in `FF FF FF`.

The display has 13 pages. Page 0 (`main`) keeps the ids of the original firmware and adds Quick Save (`save`, id 16); what it shows follows "Presets and the rack" below. Pages 1–11 are setup pages and a confirmation page. Page 12 is Nextion's stock keyboard.

## Rules that hold on every page

- **Ids are positions.** Ids marked "free" in the tables are placeholder variables that are never drawn and never report a touch. No id listed here may move.
- **Page reports.** Every page runs `sendme` when it has finished loading ("After the page shows"). The display then sends `66 <page id> FF FF FF`. This happens:
  - when the display navigates by itself;
  - when the firmware sends `page N`;
  - on the first page after power-on;
  - when a page comes back from the keyboard.

  **The firmware fills a page when it receives this message.** A page that has just loaded shows only its design texts, except for the global components listed below.
- **Touch reports.** These are Nextion's standard `65 <page> <component id> <event> FF FF FF`, with event `01` = press and `00` = release. The tables say which events each component sends. A touch carries no page context of its own, so the firmware must check the page id before acting on any touch.
- **Navigation.** The display does all page changes listed under "Navigation" by itself. The firmware only needs to open the `confirm` page and close it again.
- **Text.**
  - All live texts use ASCII fonts (0x20–0x7E), so do not send `·`, `—` or accented characters.
  - Escape a `"` in a text as `\"`.
  - A text longer than its maximum (txt_maxl, given in the tables as "max") is cut off by the display.
- **State by picture.** A component that has a lit state is a crop of one of its page's two full-screen pictures, the normal sheet and the lit sheet.
  - Light it with `NAME.picc=<lit>`; darken it with `NAME.picc=<normal>`.
  - The picture numbers are per page (see "Picture numbers").
  - Never use another page's numbers.
- **Keyboard (page 12, `keybdA`).** Touching a name field opens the keyboard. When the user presses OK:
  1. The keyboard writes the text into the field, which keeps it because fields are global.
  2. It sends `23 <page id> <component id> <text bytes…> FF FF FF`. The text is 0–8 ASCII bytes and may be empty.
  3. It returns to the page, and that page then sends `66 <page id> FF FF FF`.

  The firmware should store the text when it receives `23` and refill the page when `66` arrives. X (cancel) sends nothing.
  - The field touch itself is not reported.
  - The message is 3 + 8 + 3 = 14 bytes at most, so the original 10-byte receive buffer was too small (firmware 1.1 uses 24 bytes).
- **Power-on.** The startup script does the following, in order:
  1. sets `baud=921600`;
  2. sets `dim=dims`, the brightness last saved on the display;
  3. sends `00 00 00 FF FF FF 88 FF FF FF`;
  4. shows page 0, which then sends `66 00 FF FF FF`.
- **Return page for `loops`.** `sys0` (a global int) holds the page that `loops` returns to: 4 when it was opened from `message`, 6 when it was opened from `rack`. The firmware can read it with `get sys0`, but it also knows from the previous `66`.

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

The project has no other pictures.

Text colours (RGB565) that the firmware may set with `.pco`:

| Value | Colour | Used for |
|---|---|---|
| 63322 | cream | normal text |
| 50580 | — | label of a loop toggle, and of a loop on `main` that is clean (the design colour of `r%d` and `ls%d`) |
| 64325 | orange | label of a loop on `main` that is dirty (`r%d.pco`); accent (the design colour of `pInf1`) |
| 42161 | muted | "keep" / not applicable |

Both loop label colours read on both looks of a loop toggle on `main` (contrast ratio, as on the display's RGB565 colours): orange 64325 is 6.5:1 on the dark tile and 5.2:1 on the lit (green) tile, 50580 is 9.2:1 and 7.3:1.

## Page 0 `main`: performance

Preset names sit along the top and bottom edges: loop0–3 at the top and loop4–7 at the bottom, next to their footswitches (the original layout). Between them, from top to bottom:

- the bank row: bank down, the bank tile, bank up, tempo/tap, Edit, menu (`↓ | 04 VERSE | ↑ | 120 | ✎ | ≡`). The bank tile is one tile made of two texts: the bank number (`pInf0`) at its left and the bank name (`pInf1`) at its right;
- 9 rack loops in two rows, and Save (a database icon over SAVE) at the end of the second row, where the original design had it.

The live components are global (vscope 1), so they keep what the firmware sent when the user comes back from a setup page.

| id | name | what | touch | firmware sends |
|---|---|---|---|---|
| 1 | pInf0 | bank number, left part of the bank tile (max 10; 52 px wide in din32, so 2 or 3 characters show) | — | `pInf0.txt="04"` |
| 2 | pInf1 | bank name, orange, right part of the bank tile (max 10; 140 px wide in din32, 8 characters show) | — | `pInf1.txt="VERSE"` |
| 3 | edit | Edit button (pencil), in the bank row | none: the display opens `preset` | — |
| 4, 5 | free | (today COPY, PASTE) | — | — |
| 6 | bankUp | ↑ | release | — |
| 7 | bankDown | ↓ | release | — |
| 8, 9 | free | (today PAGE_LEFT, PAGE_RIGHT) | — | — |
| 10 | menu | ≡ | none: the display opens `menu` | — |
| 11–15 | r0–r4 | rack loops 1–5 | release (L0–L4): toggles that live loop | `r%d.picc=3` on, `r%d.picc=2` off; `r%d.pco=64325` (orange) while the loop is dirty, `r%d.pco=50580` while it is clean; `r%d.txt="DELAY"`: the loop's name (max 8; an empty name is sent as `L1`…`L7`, `S1`, `S2`) |
| 16 | save | Quick Save: database icon and SAVE, global | release | `save.picc=3` (lit, orange: there are dirty loops and a valid save target), `save.picc=2` (dark) otherwise. See "Quick Save" |
| 17–20 | r5–r8 | rack loops 6, 7, channel 1, channel 2 | release (L5–L8) | same as r0–r4 |
| 21–28 | loop0–loop7 | the bank's presets A–H (max 8) | release (P0–P7): fires the preset as a tap of its footswitch does | `loop%d.picc=3` for the active Scene preset and for every On/Off preset that is on, `loop%d.picc=2` for the others; `loop%d.txt`: the preset's toggle name while it is an On/Off preset that is on and its toggle name is not empty, else its preset name |
| 29 | blink | mask, global | — | `blink.val=N`: bit i pulses `loop<i>` (0–7) |
| 30–33 | aphV, comp, rising, blink_timer | blink engine | — | — |
| 34 | tap_timer | beat timer (runs; `tim` 500) | — | `tap_timer.tim=<ms per beat>` (≥ 50), `tap_timer.en=0/1` |
| 35 | tapOff | ends each flash after 100 ms | — | — |
| 36 | pInf2 | tempo display and TAP pad (max 6) | press (TAP_BTN) | `pInf2.txt="120"` (BPM). It flashes lit for 100 ms on every `tap_timer` tick |

The components that report a touch report it on release only, except TAP (press only). `save` and the loop toggles show only what the firmware sends: touching them changes nothing on the display by itself.

Design texts: the presets show `Preset`, the loops `L1`…`L7`, `S1`, `S2` (the web editor's default loop names), the bank `00` / `BANK`, and the tempo `120`. Save's SAVE is drawn into the pictures.

## Presets and the rack

What page 0 shows follows these rules (the rack contract of 2026-11-29). The pedal owns the state; the display only shows what it is sent.

**Press again.** Every preset has a mode, chosen on page `preset` (`pmode`) and kept in the preset's options byte: Scene (0, the default, and what every existing preset is) or On/Off (1).

- Scene: a press fires the preset's Press messages and makes it the active preset. Pressing it again fires it again and puts the loops back to its saved scene; changes made by hand are dropped.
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

`save` (id 16, release) writes the live loops to the active preset. It does nothing, and stays dark, when there is no active preset, when the active preset is in another bank than the one shown, or when it is an On/Off preset that is off.

- What it writes. Scene: all 9 loops, as SET or UNSET. On/Off (on): only the dirty loops become SET or UNSET; the others keep their entries.
- Where it writes, the first that applies:
  1. the preset's first Loops (TC CC) message with action Press;
  2. the rack preset that the preset's rack preset (TC PC) message points to, always all 9 loops. If other presets point to that rack preset as well, ask first on `confirm`: `askT.txt="Also changes 3 presets"`, with what they are in `askD`;
  3. a new Loops message with action Press, in the first empty slot (type None);
  4. all 8 slots in use: `confirm` with only Cancel, `askT.txt="No free message on B04 A"` (see "A message with only Cancel" under page 11).
- If a Scene preset's stored loop message holds UNCHANGED or TOGGLE entries, ask once on `confirm` before it becomes a full scene (for example `askT.txt="Save all 9 loops?"`, `askD.txt="B04 A keeps some loops as they are."`).
- While `confirm` is open for Save, Yes (`askB1`) saves and Cancel (`askB0`) does not; then the firmware sends `page main`.
- After a save no loop is dirty: `r%d.pco=50580` and `save.picc=2`.

The rack link stays on channel 15 (the rack hard-codes it; page `midi` shows it read-only). Loop names stay on the pedal.

## Page 1 `menu`: setup home

Nothing for the firmware except the `66 01` report.

| id | name | goes to |
|---|---|---|
| 1 | back | main |
| 2 | top | (header "SETUP") |
| 3 | home | main |
| 4 | mPresets | presets |
| 5 | mRack | rack |
| 6 | mLoops | loopNames |
| 7 | mMidi | midi |
| 8 | mTempo | tempo |
| 9 | mDevice | device |

## Shared chrome of pages 2–10

| id | name | what |
|---|---|---|
| 1 | back | ← one level up (see "Navigation"); does not report |
| 2 | top | header with the page title, drawn into the art |
| 3 | home | ⌂ to `main`; does not report |

Some headers also have live fields named `topF0` and `topF1` (max 10, din20 font). The tables list them.

## Page 2 `presets`: bank and preset library

| id | name | touch | firmware sends / meaning |
|---|---|---|---|
| 5, 6 | bankM, bankP | press and release | previous / next bank. Repeat while held is the firmware's choice: it gets press and release |
| 7 | bankT | — | `bankT.txt="04"` (max 10) |
| 9 | bankName | keyboard: `23 02 09 <text>` | `bankName.txt="VERSE"` (max 8, global). The firmware writes the bank name into all 8 presets of the bank |
| 10–17 | pre0–pre7 | release | `pre%d.txt="CLEAN"` (max 8); the preset to edit or copy `pre%d.picc=5`, others `=4` |
| 18 | copy | release | copy the selected preset to the clipboard |
| 19 | paste | release | paste over the selected preset. Ask first with `confirm` |
| 20 | edit | none | the display opens `preset` for the selected preset |

## Page 3 `preset`: edit a preset

| id | name | touch | firmware sends / meaning |
|---|---|---|---|
| 4 | topF0 | — | caption PRESET: `topF0.txt="B04 A"` |
| 5 | topF1 | — | caption STATE: `topF1.txt="EDITED"`, or `""` when saved |
| 7 | pname | keyboard: `23 03 07 <text>` | `pname.txt="CLEAN"` (max 8, global). Caption NAME |
| 9 | tname | keyboard: `23 03 09 <text>` | `tname.txt="BOOST"`: the toggle name (max 8, global). Caption ON/OFF NAME: it is what `loop%d` shows on `main` while this preset is an On/Off preset that is on, and Scene presets don't use it. Optional: `tname.pco=42161` (dimmed) while the mode is Scene, `tname.pco=63322` while it is On/Off |
| 10–17 | msg0–msg7 | release; the display also opens `message` | `msg%d.txt="PC 12"` (max 12): a summary of message 1–8, e.g. `PC 12`, `CC 7=127`, `LOOPS`, `RACK 12`, `TAP`, `-` |
| 18 | revert | release | throw the edits away. Ask first |
| 19 | save | release | write the preset to FRAM (its options byte, the mode, included) |
| 20 | pmode | release | "Press again": SCENE or ON/OFF, the two drawn side by side with the chosen one lit. Each release switches the edited preset's mode (an edit like the others, kept in RAM until Save). Show it: Scene `pmode.picc=6`, On/Off `pmode.picc=7`. The display changes nothing by itself; send it on every `66 03` |

The second row is NAME (`pname`), PRESS AGAIN (`pmode`) and ON/OFF NAME (`tname`), in that order.

The firmware keeps edits in RAM until Save. If a `66` arrives from another page while there are unsaved edits, it should open `confirm` ("Save changes?").

## Page 4 `message`: edit one of the 8 messages

The firmware knows which message from the `msg%d` touch on page 3.

| id | name | touch | firmware sends / meaning |
|---|---|---|---|
| 4 | topF0 | — | caption MESSAGE: `topF0.txt="B04 A MSG 3"` |
| 6–11, 33 | actS0–actS5, actS6 | release | Action: 0 Off, 1 Press, 2 Release, 3 Long, 4 Long up, 5 Tap, 6 2nd press (`SECOND_PRESS`). The seven segments sit in one row in this order; `actS6` (2ND PRESS) is the last one but has id 33, after `clear`. The display lights the touched one and darkens the other six by itself. To show a value: `actS<n>.picc=9`, the others `=8` (all seven) |
| 13–17 | mtypeS0–mtypeS4 | release | Type: 0 None, 1 CC, 2 PC, 3 Loops (TC change), 4 Rack (TC program change). Same picc numbers |
| 19, 20 | numM, numP | press and release | number: CC 0–127, PC 0–127, rack preset 0–127 |
| 21 | numT | — | `numT.txt="12"` (max 10); `"-"` when it does not apply (send `numT.pco=42161`) |
| 23, 24 | valM, valP | press and release | CC value 0–127 |
| 25 | valT | — | `valT.txt="127"` |
| 27, 28 | chanM, chanP | press and release | MIDI channel, shown 1–16, stored 0–15 |
| 29 | chanT | — | `chanT.txt="1"` |
| 30 | omni | release | "All ch" (the omni flag). On: `omni.picc=9`, off: `omni.picc=8` |
| 31 | loopsBtn | none | the display sets `sys0=4` and opens `loops` |
| 32 | clear | release | reset this message to empty. Ask first |

Shown per type, as the web editor does:

| Type | number | value | channel | omni |
|---|---|---|---|---|
| CC | CC number | value | channel | — |
| PC | PC number | `-` | channel | omni |
| Loops | `-` | `-` | `-` | — (the loop states are on `loops`) |
| Rack | rack preset | `-` | `-` | — |

When Action is Tap, the type does not matter and the message uses CC number and channel. A 2nd press message is sent only when an On/Off preset is turned off by a second press (see "Presets and the rack").

## Page 5 `loops`: loop states

This page sets the loop states of a message (keep / on / off) or of a rack preset (on / off).

| id | name | touch | firmware sends / meaning |
|---|---|---|---|
| 1 | back | none | the display runs `page sys0` (4 or 6) |
| 4 | topF0 | — | caption FOR: `topF0.txt="B04 A MSG 3"` or `"RACK 012"` |
| 5–13 | ls0–ls8 | release | `ls%d.txt="DELAY"` (the 9 loop names, max 8). Each touch moves the state on |
| 15 | hint | — | `hint.txt="Tap a loop: keep > on > off"`, or `"Tap a loop: on > off"` for a rack preset (max 32) |

Show the state of each loop:

| State | firmware sends |
|---|---|
| On | `ls%d.picc=11` and `ls%d.pco=50580` |
| Off | `ls%d.picc=10` and `ls%d.pco=50580` |
| Keep (messages only) | `ls%d.picc=10` and `ls%d.pco=42161`: a dimmed name |

## Page 6 `rack`: rack presets (128)

| id | name | touch | firmware sends / meaning |
|---|---|---|---|
| 5, 6 | rpM, rpP | press and release | rack preset 0–127 |
| 7 | rpT | — | `rpT.txt="012"` |
| 9 | rpName | keyboard: `23 06 09 <text>` | `rpName.txt` (max 8, global) |
| 11 | rpBank | keyboard: `23 06 0B <text>` | `rpBank.txt`: the rack bank name (max 8, global) |
| 12 | rpSend | release | send this rack preset's loops to the rack now (try it) |
| 14 | rpLoops | — | `rpLoops.txt="1 2 4 S1"`: the loops that are on (max 20) |
| 15 | rpLoopsH | release; the display also sets `sys0=6` and opens `loops` | — |
| 16 | rpRevert | release | throw the edits away. Ask first |
| 17 | rpSave | release | write the rack preset |

## Page 7 `loopNames`: the 9 loop names

Fields ln0–ln8 (max 8, global) hold Loop 1–7, then Channel 1 and 2. Their ids are 5, 7, 9, 11, 13, 15, 17, 19, 21, so loop index = (id − 5) / 2.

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

The rack link channel is read-only: the rack hard-codes channel 15 (1-based), so the tile says RACK CHANNEL, FIXED and shows 15. The components keep their ids. MIDI thru, send to and the remote channel are kept in the firmware's settings.

## Page 9 `tempo`

| id | name | touch | firmware sends / meaning |
|---|---|---|---|
| 5, 6 | bpmM, bpmP | press and release | tempo ±1 BPM (with acceleration if held) |
| 7 | bpmT | — | `bpmT.txt="120"` (din40) |
| 8 | tap | press | tap tempo |
| 10 | clock | — | `clock.txt="OFF"` / `"ON"` |
| 11 | clockH | release | toggle MIDI clock out |
| 13 | beat | — | `beat.txt="500 ms"`: the beat period |

## Page 10 `device`

| id | name | touch | firmware sends / meaning |
|---|---|---|---|
| 5, 6 | brightM, brightP | none | **Display only.** The display sets `dim` ±10 (10–100), saves it with `dims=dim` and shows it in `brightT`. The page fills `brightT` from `dim` when it loads |
| 9, 10 | lpressM, lpressP | press and release | long-press time in ms (proposed: 300–1500, step 50) |
| 11 | lpressT | — | `lpressT.txt="500"` |
| 13 | about | — | `about.txt="1.0 / HMI 1.0"`: firmware and display versions (max 24) |
| 15 | reset | release | factory reset. Ask first with `confirm`, then do what SysEx `RESET` does |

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

This is Nextion's stock keyboard (grey). Its only change is the OK button's `23` report described above. It returns with `page loadpageid.val`.

## Navigation the display does by itself

```
main --edit--> preset            main --menu--> menu
menu --> presets | rack | loopNames | midi | tempo | device;   menu back/home --> main
presets --edit--> preset;  preset --msg0..7--> message;  message --loopsBtn (sys0=4)--> loops
rack --rpLoopsH (sys0=6)--> loops;  loops back --> page sys0
back: presets/rack/loopNames/midi/tempo/device --> menu;  preset --> presets;  message --> preset
home on every setup page --> main
```

The firmware opens and closes `confirm`. It may also send `page main` (for example after a footswitch press while a setup page is open).

## Which firmware works with this display

**Firmware 1.1** (`src/`, written with the rack integration of 2026-11-29) implements the tables above: every page, the `66` and `23` messages, presets fired from the footswitches, the loop state, Quick Save and the settings. `hmi ids display/TotalControl.HMI --firmware` reports no mismatch. It compiles and its logic passes tests on a computer; it has not yet run on the pedal.

Where it differs from, or adds to, the tables:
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

The list includes components that do not report touches (crops of the art, headers). For the ones that do, see the tables above.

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
  KEYBD_A_PAGE = 12
};

// Page main (id 0)
enum NEXTION_MAIN_IDS {
  MAIN_P_INF0 = 1,
  MAIN_P_INF1 = 2,
  MAIN_EDIT = 3,
  MAIN_BANK_UP = 6,
  MAIN_BANK_DOWN = 7,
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
  MENU_M_DEVICE = 9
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
  PRESETS_EDIT = 20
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
  PRESET_PMODE = 20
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
  MESSAGE_ACT_S6 = 33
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
  RACK_RP_SAVE = 17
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
  LOOP_NAMES_LN8 = 21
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
  MIDI_NOTE = 18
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
  TEMPO_BEAT_H = 14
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
  DEVICE_RESET = 15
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
  PIC_GEN_CONFIRM_SHEET_LIT = 23
};
```
