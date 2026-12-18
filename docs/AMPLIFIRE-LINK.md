# Total Control as AmpliFIRE controller and editor

Decided 2026-12-02. Total Control becomes both a control extension and the full editor for an
Atomic AmpliFIRE 12 running our own NAM firmware (project: `~/projects/amplifire-nam`).

## Link: USB host on the Teensy's second port

The AmpliFIRE's USB port is a device (its front-panel PIC, `04D8:003F`, HID, 64-byte reports),
so Total Control is the host. Teensy 4.0's micro-USB socket stays the device port (USB MIDI to
the computer, flashing); the host port is the second USB controller, on two pads on the
underside of the Teensy, which USBHost_t36 drives.

| Panel USB-A socket on Total Control | Connect to |
|---|---|
| D+ | Teensy 4.0 underside "USB host D+" pad |
| D- | Teensy 4.0 underside "USB host D-" pad |
| VBUS (+5 V) | Total Control's 5 V, through a small polyfuse |
| GND | ground |

D+/D- short and twisted. The AmpliFIRE is self-powered; VBUS only signals a host. A normal
USB A-to-B cable goes to the AmpliFIRE. The MIDI DIN ports stay available.

## Protocol

The AmpliFIRE's PIC handles USB commands B1-B5 itself (DSP firmware update, ping, version) and
relays everything else, unchanged and in order, to DSP 1 as `cmd len payload sum` frames on its
100,000-baud UART; DSP 1's replies with commands C0-CF come back as USB IN reports. Our firmware
defines its own C0-CF command set (parameters, presets, names), generated from one parameter
schema shared by the DSP code and this editor. Details: `amplifire-nam/docs/notes/pic-usb.md`.

Why not MIDI: the stock PIC passes only CC/PC/clock and keeps incoming CCs in a per-controller
table (latest value only, scan order), so NRPN or SysEx editing would need a PIC firmware change.

## Who talks to the pedal: Total Control's display, or the web editor, never both

Decided 2026-12-02 (the user): **the web editor edits the AmpliFIRE straight over the pedal's own
USB (WebHID), never through Total Control.** Total Control's link to the pedal exists only so that
the AmpliFIRE can be edited from Total Control's own display. The pedal has one USB socket, so it
is plugged either into Total Control (editing from Total Control's display, away from the
computer) or into the computer (the web editor, and everything that needs files: new cabinets
and NAM models, backups), not both. Total Control is then the only host on its cable to the
pedal and carries nothing for the computer: no AmpliFIRE traffic on its USB MIDI, debug or
Nextion ports.

## In the firmware

### Build flag

`AMPLIFIRE_LINK`, in `platformio.ini` `build_flags`. Without it no line of the link is compiled:
every `src/amplifire_*.cpp` is wrapped in `#ifdef AMPLIFIRE_LINK`, and the hooks in
`src/main.cpp` are too. With it the firmware takes USBHost_t36 (part of the Teensy framework,
no `lib_deps` entry needed).

### Files

| File | |
|---|---|
| `src/amplifire_params.h` | the AmpliFIRE's generated header, **copied, never edited**: `amplifire-nam/build/gen/amplifire_params.h` (made there by `tools/gen_params.py` from the schema). When the schema changes, copy the new one over it, keeping the three comment lines at the top: `{ head -4 src/amplifire_params.h; cat ~/projects/amplifire-nam/build/gen/amplifire_params.h; } > /tmp/p.h && mv /tmp/p.h src/amplifire_params.h`. Total Control's own pages check the pedal's schema hash against this file's `kSchemaHash` |
| `src/amplifire_usb.*` | the USB host driver (USBHost_t36): claims the HID interface of `04D8:003F`, 64-byte reports both ways, a ring of 8 input reports filled in the USB interrupt, plug and unplug at any time |
| `src/amplifire_client.*` | the protocol client, free of Arduino: handshake, queue, sequence numbers, CRC, stop-and-wait, time-outs, repeats, POLL |
| `src/amplifire_link.*` | the glue on the Teensy and the API below |
| `src/amplifire_pages.*` | the display pages 21-23 (below), driven by the schema through the client |
| `test/amplifire/` | `run.sh` builds the client for this Mac and runs it against a scripted AmpliFIRE (lost, repeated and damaged frames, time-outs, unplugging, Atomic's firmware, a silent DSP, another schema, the whole state read through a lossy link) |

### Hooks in existing files

- `src/main.cpp`: includes `amplifire_link.h` and `amplifire_pages.h`; in `setup()`, after
  `usbMIDI.setHandleSysEx(onSysexUSB)`, `setupAmplifire()`; at the top of `loop()`,
  `processAmplifire()`, before the rack and Nextion pass-throughs, so the link keeps its
  time-outs while those hold the loop; at the end of `loop()`, `processAmplifirePages()`, which
  draws, so nothing goes to the display while a pass-through holds it. All inside
  `#ifdef AMPLIFIRE_LINK`.
- `src/nextion_main.cpp`: includes `amplifire_pages.h`; a `default:` case in each of the three
  dispatch switches, for the pages they don't know: `onAmplifireTouch` (touches),
  `onAmplifirePageShown` (`66` reports), `onAmplifireText` (the keyboard's `23`). All inside
  `#ifdef AMPLIFIRE_LINK`.
- `src/nextion_ids.h`: generated again from the display (`hmi ids display/TotalControl.HMI
  --format c`), as `nextion_main.h` says to after a change of the display. Only additions: the
  pages 21-23, `MENU_M_AMP`, the pictures 59-67.
- `platformio.ini`: `-DAMPLIFIRE_LINK` in `build_flags`.

### API (`src/amplifire_link.h`)

```cpp
void setupAmplifire();                    // once, in setup()
void processAmplifire();                  // every loop(); never waits

amp::LinkState amplifireState();          // LINK_NONE, _CONNECTING, _SILENT, _STOCK, _PROTOCOL, _READY
const char *amplifireStateName(amp::LinkState state);
bool amplifireConnected();                // our firmware answered HELLO (any schema)
bool amplifireSchemaMatches();            // ... built from this amplifire_params.h: editable by index
bool amplifireFirmware(uint8_t version[3]);   // DSP firmware major, minor, patch
int16_t amplifirePreset();                // the pedal's preset from POLL, -1 unknown
uint16_t amplifireFlags();                // POLL's flags (afp::FLAG_*)

// Requests: false = not queued; otherwise done(ctx, reply) later, from processAmplifire().
bool amplifireRequest(uint8_t op, const uint8_t *args, uint8_t length, amp::Done done, void *ctx);
bool amplifireGet(uint16_t index, amp::Done done, void *ctx);
bool amplifireSet(uint16_t index, int16_t value, amp::Done done, void *ctx);
bool amplifireGetN(uint16_t first, uint8_t count, amp::Done done, void *ctx);
bool amplifireLoad(uint8_t preset, amp::Done done, void *ctx);
bool amplifireStore(uint8_t preset, amp::Done done, void *ctx);
bool amplifireMeters(amp::Done done, void *ctx);
amp::Client &amplifireClient();

// One listener: link state changes and POLL's events (afp::EV_*).
void amplifireListen(void (*onState)(amp::LinkState), amp::EventHandler onEvent, void *ctx);
```

`amp::Reply` carries `op`, `result`, `len` and `data`. `result` is the pedal's status (0 ok,
1 bad_op, 2 bad_len, 3 bad_arg, 4 invalid, 5 refused, 6 empty, 7 newer, 8 locked;
`docs/protocol.md` section 6) or one of the client's own: `0x10` no pedal (or not connected yet),
`0x11` time-out (no reply after 4 tries: the link is down and connects again), `0x12` the queue
(12 requests) is full, `0x13` Atomic's firmware or another protocol version (nothing is sent),
`0x14` malformed, `0x15` cancelled (queued, then the pedal or the link went away). Requests by
parameter index (GET, SET, GETN, SETN) are refused while the pedal's schema is not this header's.
The debug output (`Serial`, while a terminal holds it) prints
every change of the link's state, for example
`amplifire: ready, firmware 1.5.0, protocol 1, schema 1 efb0c3cf (ours)`.

Preset changes and expression pedals can still go to the AmpliFIRE as ordinary MIDI program and
control changes on the MIDI cable. Since 2026-12-13 Total Control's presets and views can also act
on the pedal over the link: see "Switches" below; since 1.5 its looper too: "The looper".

## The AmpliFIRE on Total Control's display

Built 2026-12-02. The link is there for these pages: everything a player wants to change away
from the computer. Loading new cabinets and amp models from files, backups and restores stay with
the web editor, on the pedal's own USB.

**The way in: SETUP (`menu`, page 1), the eighth tile, NAMPLIFIRE** (`mAmp`, id 11, bottom row at
the right). The display opens page `amp` by itself, as VIEW FLOW opens `flow`. To make room the
bottom row became four tiles of 120 px like the top row: MIDI, TEMPO and DEVICE kept their ids,
names, looks and events and are 120 instead of 160 px wide (`display/screens/01-menu.png`; the
old one is in the backup, `/Users/andrei/projects/totalcontrol_teensy/backups/2026-12-02-before-amplifire-pages/screens/01-menu.png`).
The tile is always there. Without a pedal, and with a firmware built without `AMPLIFIRE_LINK`, the
page says NO NAMPLIFIRE and has only back and home.

| Page | id | |
|---|---|---|
| `amp` | 21 | state and firmware in the header; the preset row: - / + load the one before / after, the number opens the list of presets, the name opens the keyboard (12 characters, NAME_SET), STORE opens the list to store into (asked first on `confirm`); the chain: a toggle per block (lit = on, a touch switches it: SET of the block's `.on` switch) and a chevron (its parameters). With more than 16 blocks the last slot is MORE |
| `ampParam` | 22 | one block's parameters, five rows at a time (name, value with unit), the parts that apply to the chosen alternative indented; the selected one's value large, with fine (- +) and large (<< >>) steps that repeat while held; a touch on the value opens the list for an enumeration, a cabinet or an amp model and switches a switch |
| `ampList` | 23 | eight at a time, 16 characters each: presets (to load, to store into), an enumeration's values, the cabinets or amp models stored in the pedal (BIG_LIST), the current one lit |

Nothing in the pages knows an effect: blocks, their parts and when a part applies, parameter
names, types, ranges, steps, units and enumerations all come from `src/amplifire_params.h`; the
values, preset names and stored cabinets and models from the pedal. The chain is every block that
is no part of another, in the schema's order; a block's on switch is its parameter whose id ends
in `.on`. The cabinet and the amp model are recognised by the parameter ids `cab.ir` and
`nam.model` (`docs/protocol.md` names them). Steps: an enumeration 1 / 4 values, a switch off /
on, a number 1 raw step / 1/20 of its range, a number on a log taper about 2 % / 12 %. Labels on
the chain's tiles are the block's name when it has 8 characters or fewer, else its id (`Noise
gate` is GATE, `Amp (NAM)` NAM); when the generated header gains the schema's short names, use
them in `blockLabel()` (`src/amplifire_pages.cpp`).

While one of the pages shows, the client polls 10 times a second, so a knob turned on the pedal
shows at once; a preset changed on the pedal reloads the page. A pedal built from another schema
gets the preset row but no chain (OTHER SCHEMA): its indices are not the firmware's.

The display's side: `display/FIRMWARE-INTERFACE.md`, pages 21-23; the script that made them,
`tools/nextion-hmi/dev/pedal-1.3/amplifire.ts` (run again on its own result it changes nothing).

## Switches: the NAMplifire from Total Control's footswitches

Decided 2026-12-13 (the user): "a quick way to have a switch do any action on the amplifire, like
preset change, block on/off, change block params, so that the Teensy can be used as an extension
of the NAMplifire". Built the same day: a message type of its own, three link kinds for the views,
a fourth view (the NAMplifire view) and LEARN. The firmware's side is `src/nam_actions.{h,cpp}`;
everything goes over the link above, by parameter index, so it needs a pedal whose schema is
`amplifire_params.h`'s. Without the link (or another schema, or a firmware built without
`AMPLIFIRE_LINK`) nothing goes out: the tiles show their labels, dark, and a press does nothing.

### What a player can do

- **A NAM message in a Total Control preset** (type 14, NAMPLIFIRE), with any trigger (press,
  release, long press, double tap, 2nd press, leave) beside any other message: load a preset;
  the preset before / after the pedal's; a block off, on or toggled; a parameter set to a value,
  toggled between two values (A and B), or stepped by +n / -n. So one click can do several things
  on the NAMplifire and elsewhere. A preset whose messages are all NAMplifire messages (with
  Bank, View, Preset and Delay messages) is a utility preset: it leaves the loops and the
  active preset alone.
- **NAM links in a view**: a slot of any view can be a NAMplifire block (lit while it is on; a
  press toggles it; momentary: the release puts it back), a NAMplifire preset (lit while it is the
  pedal's; a press loads it) or a function (PRESET - / PRESET +, never lit).
- **The NAMplifire view**, the fourth view (FOOTSWITCH_MODE 6, NAMPLIFIRE), on page `perfUser`
  like Views 1-3: in the view flow and in a Mode message. It starts as Preset -, Preset +, Comp,
  Drive, Mod, Delay, Reverb, Tuner, and is set slot by slot as the other views are (EDIT, or the
  web editor). Its header says NAMPLIFIRE (`viewT`); where the other views have the bank and the
  loops it has LEARN (`learnB`) and a line (`learnT`) with the pedal's preset, `012 CLEAN TONE`
  (NO NAMPLIFIRE without a ready link), or what learn says. In the flow editor it has no tile of
  its own: VIEW 3 pressed again on the block it has just filled makes that block the NAMplifire
  view (NAM VIEW in the block, which holds 8 characters; the hint says so), and again VIEW 3. The
  assign page names its slots `NAMPLIFIRE SW 5`.
- **LEARN** on the NAMplifire view: change something on the pedal, then press the switch that
  should do it (below).

Tiles: a block in capitals, its short name (`kBlocks[b].shortName`) when that fits the tile in a
font larger than the smallest, else its name on the pedal's own display (`lcd`); a preset as
`012 CLEAN`, numbered 1-128 as the pedal's display numbers them, with its name once it has been
read; the functions as `PRESET -` and `PRESET +`.

### Data

**A NAM message** (`Message.type` 14). Every byte stays below 0x80, so SysEx carries the message
as it is.

| Byte | Holds |
|---|---|
| `omni` | `NAM_OP`: 0 LOAD, 1 PRESET_DOWN, 2 PRESET_UP, 3 BLOCK_OFF, 4 BLOCK_ON, 5 BLOCK_TOGGLE, 6 PARAM_SET, 7 PARAM_TOGGLE, 8 PARAM_STEP |
| `pcNumber` | LOAD's preset, 0-127 |
| `loops[0..2]` | the parameter's `id16` (the same in every firmware version): bits 0-6, 7-13, 14-15 |
| `loops[3..5]` | value A (the raw `int16_t`, as 16 bits), split the same |
| `loops[6..8]` | value B (TOGGLE) or the signed step (STEP), split the same |
| `ccNumber`, `ccValue`, `midiChannel`, `rackPreset` | 0 |

- The block operations name the block by its "on" parameter (`gate.on`, `comp.on`, ...,
  `tuner.on`).
- A parameter whose `id16` is not in `amplifire_params.h` is skipped.
- SET holds the value to the parameter's range. STEP holds a number at its ends and goes round an
  enumeration. TOGGLE: when the value is A it goes to B, else to A.
- TOGGLE and STEP need the value: one that is not known is read first (GETN), then set.
- PRESET_DOWN / PRESET_UP go round 127 and 0, and pass the slots that can't be loaded (empty,
  damaged, newer).

**Links** (two bytes as before: the type with the momentary bit 0x40, and the target):

| Type | Target | A press | Lit |
|---|---|---|---|
| `LINK_NAM_BLOCK` (6) | a block of `afp::kBlocks` with an "on" parameter | toggles it; momentary: the release puts it back | while the block is on |
| `LINK_NAM_PRESET` (7) | 0-127 | loads it | while it is the pedal's preset |
| `LINK_NAM_FUNCTION` (8) | 0 Preset -, 1 Preset +; since 1.5 the looper's: 2 Loop, 3 Loop stop, 4 Loop restart+dub, 5 Loop undo, 6 Loop clear (below, "The looper") | the preset before / after the pedal's; the looper's as the Looper view's switches | never |

A slot that can't be (another type, a target out of range, a block without "on") is stored empty.
Only views have NAM links; a preset's own link stays a loop or a rack preset.

**The views in FRAM**: four views of 8 slots, 23504-23567, the NAMplifire view after the three
user views and before the flow (23600). Their marker went from `TVW1` to `TVW2`: a pedal that comes
from `TVW1` keeps its three views and gets the starting NAMplifire view; a pedal without views,
and a factory reset, get the default View 1, empty Views 2 and 3, and the starting NAMplifire
view. SysEx REQUEST_VIEW_STATE and SEND_VIEW_STATE take views 0-3 (3 the NAMplifire view); the
payload per view is unchanged. The view flow and the Mode message (`omni`) can name mode 6.

A `LINK_NAM_BLOCK` names its block by its number in `amplifire_params.h`'s `kBlocks`, which a new
table can shift: the NAMplifire's table 1.5 put the Drop in front as block 0 (and the looper last),
so every block of table 1.4 is one higher (comp 2 -> 3, delay 27 -> 28, tuner 43 -> 44). Since
Total Control 1.5 the marker is `TVW3` (blocks numbered as table 1.5, as the web editor of
2026-12-17 numbers them too); views behind `TVW2` (firmware 1.4, table 1.4) have each NAMplifire
block slot moved one up once, at power-on, and are written back. Since the Looper view's slots
(the second round of 1.5) the views are five, 23504-23583, behind `TVW4`: views behind `TVW3` are
read as they are (no second move), those behind `TVW2` moved as above, those behind `TVW1` get
the NAMplifire view as it starts; each then gets empty Looper slots and is written behind `TVW4`. A Total Control that
ran a build with table 1.5 but the marker `TVW2` (origin/main from 5b4f141 to bd7c4a9, 2026-12-17)
and had NAMplifire block slots set with it would have those moved one too far.

### What Total Control knows of the pedal

A cache of its values: what GETN and GET answer, the value each own SET answers with (and,
until it does, the value asked for), POLL's param events (knobs and switches on the pedal), and
what Total Control's own NAMplifire pages set (`namNoteChange`). A preset event, an own LOAD
or a change of POLL's preset makes the values of the preset unknown; a change of the link's
state, all of them. Only what is needed is read: the "on" of the blocks the tiles show (again
after each preset change), what a toggle or a step waits for, and everything while learning; two
reads at a time, so that the link's queue stays free for the pages. The preset names come from
LIST, four at a time, as the tiles and the header ask for them; they are read again each time the
NAMplifire view shows (a name may have changed on the pages). While the NAMplifire view shows,
the link polls 10 times a second. The tiles and the header are drawn again when what they show
changes.

### LEARN

1. On the NAMplifire view, LEARN (`learnB`) starts it; a second touch, or 20 s without anything
   learned, stops it. LEARN is lit while it learns. Leaving the view doesn't stop it: a value
   set on Total Control's NAMplifire pages is learned too.
2. When it starts, every value is read again (GETN), so that what each one was before a change is
   known.
3. Meanwhile it watches POLL's events (1, a parameter changed on the pedal; 2, a preset) and
   `namNoteChange` (Total Control's own NAMplifire pages changed a value): the last of these is
   what it learned. A parameter that changes again and again (a knob turned) keeps what it was
   before the first change. The line (`learnT`, orange meanwhile) says what to do (`CHANGE A
   VALUE OR PRESET`) and then what it learned: `DELAY ON: PRESS A SWITCH`, `012 LEAD: PRESS A
   SWITCH`, `DELA WET LEV: PRESS A SW`. Every text is made to fit the line, 32 characters and
   196 px of dinc24: the first of a title's forms that fits is taken (`DELAY WET LEVEL`, `DELA
   WET LEVEL`, `DELA WET LEV`; `PRESET 012 LEAD`, `012 LEAD`, `PRESET 012`), with the end
   shortened to `: PRESS A SW` if need be, and the last cut when none fits.
4. A footswitch pressed in the NAMplifire view then gets it (`namLearnPress`):
   - a block's "on": the slot becomes `LINK_NAM_BLOCK` of that block;
   - a preset: `LINK_NAM_PRESET` of it;
   - any other parameter: a Total Control preset that toggles it. The highest-numbered empty
     preset (no messages, no link, not On/Off, no view slot to it, and no name or the one a factory
     reset gives it, `P3`) gets one Press message: PARAM_TOGGLE with A the value before and B the
     value after, or PARAM_SET to the value after when the one before is not known; it is named
     from the parameter, 8 characters (`DELA WET`), and the slot becomes `LINK_PRESET` of it.
     Without an empty preset nothing is assigned and the line says so (`NO EMPTY PRESET: NOT SET`).
5. The press is learn's: it fires nothing, also while nothing is learned yet. A touch on a tile
   of the view is the same as its footswitch. Learn then stops, and the line says for 3 s what
   the switch does now (`SW 3: DELAY`, `SW 4: B15 H DELA WET`); then the preset again.

### For the tests

`src/nam_link.h` is the seam between the actions and the link: with `AMPLIFIRE_LINK` it is
`amplifire_link.h`, without it there is none, and the simulator (`test/sim`, built without the
link) puts a stand-in there that records the requests and answers them as a scenario says
(`test/sim/scenarios/20_namplifire.cpp`).

## The looper (Total Control 1.5)

Decided 2026-12-17 (the user): a Looper view for NAMplifire 1.5's looper (amplifire-nam
`docs/notes/looper.md`; request LOOPER, `docs/protocol.md`), and its controls as NAM functions of
any view. The firmware's side is `src/looper.{h,cpp}`; it goes over the same seam as the switches
(`nam_link.h`), so it needs a pedal whose schema is `amplifire_params.h`'s (0x00340834, firmware
1.5.0), and without a ready link nothing goes out.

### The Looper view

`FOOTSWITCH_MODE` 7 (`LOOPER_MODE`, LOOPER), on a page of its own, `perfLooper` (24;
`display/FIRMWARE-INTERFACE.md`). Not a user view: its switches 1 and 5-8 are fixed, and are the
NAM functions below; 2-4 are slots of a NAMplifire preset or block (below, "Its slots").

| Switch | Tile | Does |
|---|---|---|
| 5 | LOOP | the NAMplifire's one-button control: `looper.cmd` Press when the press counts, Release when the switch is let go. The pedal itself makes a press or a hold (undo, clear) of them; from firmware 1.5.1 every press does the next step (a second press within 0.1 s is its bounce; before, one within 0.4 s stopped the loop) |
| 6 | STOP | `looper.cmd` Stop |
| 7 | RESTART+DUB | the loop again from its start, overdubbing: `looper.cmd` Stop, Play (from the start), Rec/Dub (PLAY -> DUB), each sent when the one before is acknowledged, at once. Only while a loop plays, overdubs (or waits on a provisional press) or is stopped; nothing while empty or recording, or while one is on its way |
| 8 | UNDO / REDO | `looper.cmd` Undo/Redo |
| 1 | CLEAR | `looper.cmd` Clear, once held 0.6 s (from the switch going down); lit while held |
| 2-4 | a slot | a NAMplifire preset (loaded) or block (toggled; momentary if set so), or empty (nothing) |

- **Pairs.** 5 + 6 (back in the flow; held: Presets) and 7 + 8 (forward; held: the flow editor)
  are as in every view, so 5-8 wait the 50 ms pair window before they act. 1 + 2 and 2 + 3 have no
  job here (switch 1 is CLEAR, 2-4 slots): they are off, and switches 1-4 act without the window.
- **Entering the view** (and a link that becomes ready while it shows): `looper.on` is read
  (GETN) and set to 1 when it is 0, as the NAMplifire's own Looper footswitch mode does.
- **The state**: request LOOPER (32) about 10 times a second while the view shows and the link is
  ready, and at once after a command is acknowledged; nothing while it doesn't show. Its two words:
  the state (bits 24-31 'L' while DSP 2 has the looper; 0-2 empty, recording, playing,
  overdubbing, stopped; 3 a provisional press; 4 an undo offered, 5 undone; 6 FULL; 7 the SDRAM
  failed its check; 12 WAIT) and the loop's length and the playback's place, in 10 ms. A state
  word of 0, or `bad_op` (a firmware without the request), is no looper.
- **What it shows.** LOOP as the pedal's LOOP light: red recording, red and yellow overdubbing or
  on a provisional press, yellow playing, a yellow frame stopped, dark empty. UNDO reads REDO once
  undone; yellow while an undo is offered, red undone, dark otherwise. STOP and RESTART+DUB are dim
  while they would do nothing, every tile while the looper can't be used. The strip: the state in
  the largest font that fits (`EMPTY`, `REC`, `PLAY`, `DUB`, `STOP`, with ` FULL` or ` WAIT`;
  `NO NAMPLIFIRE`, `NO LOOPER`, `SDRAM BAD`), a bar of the playback's place, and the place and the
  length as m:ss.t (the length so far while recording). A touch on a tile is a tap of its switch;
  a touch on the state goes on in the flow.
- **In the flow** it has no tile of its own in the flow editor: VIEW 3 pressed again on the block
  it has just filled makes it the NAMplifire view, again the Looper view (`LOOPER` in the block),
  and again VIEW 3, the hint saying what the next press gives. So the NAMplifire view is reached
  as before (VIEW 3 twice), and both AmpliFIRE views are behind the one tile. A Mode message can
  name it (7, `VIEW LOOPER`), made on the pedal's own message page: the web editor of 2026-12-17
  lists the modes 0-6 only.

### Its slots

Switches 2-4 (decided 2026-12-17, the second round of 1.5): each a NAMplifire preset or a
NAMplifire block, or empty, with the user views' machinery: a `Link` of `LINK_NAM_PRESET` or
`LINK_NAM_BLOCK` (a block may be momentary), kept as a fifth view (`LOOPER_VIEW`; only its slots
1-3 count, any other slot or type is stored empty). They are set on the pedal as a user view's
slots are: EDIT on the page (`edit`), then a touch on the tile opens `assign`, which offers NONE,
NAM BLOCK and NAM PRESET only (LOOP, RACK and the rest hidden); PICK picks from the NAMplifire's
pages with the link. They act at once (no pair window here), a touch on the tile as a tap; the
tiles are drawn as a user view's NAMplifire tiles: the block's name, lit while it is on; the
preset as `012 LEAD`, lit while it is the pedal's; an empty slot dark and without text. The web
editor neither reads nor writes them (SysEx views stay 0-3).

### The loop functions

`LINK_NAM_FUNCTION` targets 2-6 (Loop, Loop stop, Loop restart+dub, Loop undo, Loop clear): a slot
of any view (the assign page's NAM FUNC, `LOOP` ... `LOOP CLEAR`; the tiles `LOOP`, `LOOP` over
`STOP` ...) does what the Looper view's switch does: Loop sends Press and, when let go, Release;
Loop clear acts once held 0.6 s. Outside the Looper view the state is not polled: Loop
restart+dub asks for it first (one LOOPER request) and then decides. They do not switch
`looper.on` on (the pedal's own footswitch functions don't either). The web editor of 2026-12-17
knows targets 0 and 1 only and shows the others as `Function 2` ... `Function 6`; a view it sends
back keeps them.

### The link's time

Each command is one SET of `looper.cmd`, one request and its reply over the link: 2-3 ms by
amplifire-nam's simulator of the PIC (`docs/protocol.md` section 10). RESTART+DUB's three go one
after the other, each as soon as the one before is answered (in the same pass of `loop()`, the
simulator shows), and no poll goes between them: about 6-9 ms for the three, plus up to one
exchange already on its way (a LOOPER poll or the client's POLL) before Stop, and, before all of
it, switch 7's 50 ms pair window and its 10 ms debounce. The NAMplifire gives each command the time
it arrives, so Play's start of the loop and Rec/Dub's start of the overdub are one exchange apart.
Measured on the pedal: not yet.

### For the tests

`test/sim/scenarios/21_looper.cpp`: the view in the flow, `looper.on`, the poll's rate and when it
stops, every switch's `looper.cmd`, RESTART+DUB's sequence and the states it refuses, CLEAR's hold,
the tiles and the strip for every state the request can give, and the functions in a user view.
The stand-in names request 32 `LOOPER`.
