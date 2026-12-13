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
`amplifire: ready, firmware 1.3.1, protocol 1, schema 1 15ec129a (ours)`.

Preset changes and expression pedals still go to the AmpliFIRE as ordinary MIDI program and
control changes on the MIDI cable; nothing in Total Control's presets changed for the link.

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

## Not built: an AmpliFIRE view among the performance views

A view whose eight tiles switch the AmpliFIRE's blocks by foot (with tap tempo and a tuner mute)
is a real question for this pedal. What it would take, for the user to decide:

- **Without any change, today:** a user view whose slots are presets with an On/Off CC message
  each, if the pedal's firmware maps CCs to its blocks' on switches. The tiles then show
  Total Control's own on/off, not the pedal's: a block switched on the pedal itself is not seen.
  Tap tempo already goes out as MIDI clock, which the pedal follows (its `beat` event).
- **A link type "AmpliFIRE block"** in the user views (the light way): a slot shows a block,
  lit from the link's state (POLL's events), and a press sends SET over USB (2-3 ms). It changes
  the stored link format (`Link` is type + one byte of target: a new type value, and the target
  as the block's place in the chain, which changes when the schema reorders blocks unless a
  table of block ids is stored beside it), the `assign` page (a seventh type: a picture and a
  page change), the kind looks of `perfUser` (a new kind picture) and the SysEx view state the
  web editor reads. The stored flow and the existing views stay as they are.
- **A fixed view of its own** (like Loops and Rack): a new footswitch mode, a new view number in
  the stored flow (an older firmware reading a flow with it would have to skip it), a new
  performance page (its eight tiles, as `perfLoops`), and room on the `flow` page, whose eight
  tiles are taken (PRESETS, LOOPS, RACK, VIEW 1-3, CLEAR, DONE): that page's layout would change.
  Which eight blocks it shows (the first eight with an on switch, or a choice stored on Total
  Control) is a further decision.
- A tuner mute needs a parameter the schema does not have yet.

The link type is the smaller change and keeps the flow untouched; the fixed view is the more
predictable gesture (always the same eight blocks under the same switches).
