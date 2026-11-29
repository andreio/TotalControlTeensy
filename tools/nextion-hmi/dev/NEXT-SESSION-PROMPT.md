# Task: blocks and a flow view for the Nextion Display editor

You are continuing a project that already works end to end. Andrei builds a MIDI foot controller ("Total Control", Teensy 4.0) with a Nextion Intelligent 4.3" display (NX4827P043_011, 480×272). We wrote our own editor for Nextion `.HMI` project files; the official Nextion Editor 1.68.2, running headless under Wine, compiles what we save into a `.tft`.

This session adds two things on top of it:

1. **Blocks**: reusable, good-looking, high-level components (a button, a toggle, a preset tile, …) that the user places and configures once. The editor translates each block into Nextion's built-in components, the pictures they need and the code they need.
2. **A flow view**: a visual map of pages and what touching each control does, where the user links a button to a page (or another action) by dragging, instead of typing `page 2` into a touch event.

The reason for both is the same. Nextion's own components are low-level and ugly, so anything that looks modern is assembled by hand from pictures, crops, hotspots, text and repeated event code. The editor we built makes that assembly comfortable, but the user still does the assembly. The goal now is that they describe what they want and the editor does it.

## Read first

- `tools/nextion-hmi/README.md`, `dev/README.md`, `dev/CONTRACT.md` (this folder's parent is `tools/nextion-hmi/` in the firmware repo, `~/projects/totalcontrol_teensy/Total Control`). They are the truth about the library, the server, the headless editor and how to test.
- The pane: `~/projects/totalcontrol/src/editor/displayEditor/` (React 18, TypeScript strict, Tailwind, shadcn/Radix, CodeMirror 6; about 19k lines). Start with `displayPane.tsx`, `document.ts`, `useDisplayEditor.ts`, then `shell/`, `canvas/`, `inspector/`, `code/`, `idmap/`, `assets/`.
- The memory notes for this project, if your session has them.

## How the real project is built today

Look at this before designing anything, because the blocks have to replace exactly this work. Copy `~/Documents/TotalTotalController.HMI` to a scratch folder and run `tools/nextion-hmi/hmi dump` on the copy.

- Three near-identical pages (`main`, `performance`, `performance2`, 40 components each) plus the stock keyboard page `keybdA`.
- The whole screen is drawn in an outside image tool and imported twice: picture 2 shows every button in its normal state, picture 3 shows every button lit. The page uses picture 2 as its background.
- Each button is a `crop` component placed by pixel coordinates over its spot (`edit`, `copy`, `paste`, `bankUp`, `bankDown`, `pageLeft`, `pageRight`, `r0`…`r8`), with `picc = 2`. To light a button the firmware sends `r3.picc=3`.
- Preset tiles are `text` components (`loop0`…`loop7`) over the art. The firmware fills them with `loop%d.txt="…"`.
- A 90-line `blink_timer` event, copied onto every page, fades eight tiles in and out by bit mask (`blink.val`, `loopN.aph`).
- One `hotspot` (`m0`) plus a radio and two timers make the tap-tempo control.
- Navigation is done by the firmware: the buttons only report their touch (`sendkey`), and the firmware answers with `page %d`. The pages also set the Intelligent series' swipe targets (`left`, `right`, `up`, `down` page attributes).

What the firmware depends on (`src/nextion_main.h`, `src/nextion_main.cpp`, `src/ui.cpp`, `src/rack.cpp`, `src/tap.cpp`):

- **Component ids** for touches: `enum NEXTION_BUTTONS { EDIT = 3, … TAP_BTN = 36 }`, and the same enum is used for all three pages, so the ids must also stay aligned across those pages.
- **Component names** for everything it sets: `r%d.picc`, `loop%d.txt`, `pInf0.txt`, `blink.val`, `tap_timer.tim`.
- **Picture ids**: it sends `picc=2` and `picc=3` as literals.
- **Page ids**: `enum NEXTION_PAGE`.

## Hard requirements

These come from the user and from what the firmware depends on. None of them is negotiable.

- **Nothing the firmware addresses may move without the user saying so.** On the display a component's id is its position in the page, so deleting leaves a `_free<N>` placeholder and inserting appends; the server refuses a save that moves an id unless `allowIdChanges` is set. Blocks must live inside this rule: creating, editing, regenerating or deleting a block never shifts an existing id, never renames a part the firmware uses, and never renumbers an existing picture or page. Picture ids need the same care as component ids; today only component and page ids are guarded, so extend the guard and the Ids view to pictures.
- **An existing component can become a block and keep its id and name.** The real project must be convertible in place: select `r0` (crop, id 11) and say "this is a toggle", and afterwards id 11 is still called `r0` and still answers `r0.picc=3`, or the editor tells the user precisely which firmware line has to change. Without this the feature is useless to the one project that exists.
- **The `.HMI` stays a normal project.** The official editor must open and compile everything we write, and the user may still edit the file there. A block is extra knowledge on top of ordinary components. If the components were changed elsewhere so they no longer match the block, show the block as detached and keep the user's changes; never overwrite them silently.
- **Don't copy the official editor's layout or habits.** The user's words: usable, nice, modern, "the UI tells the story". The existing pane sets the tone (pipeline Edited → Saved → Compiled → On display, plain-language properties). New views should feel like part of it.
- Never modify `~/Documents/TotalTotalController.HMI`; work on copies outside `~/Documents`, `~/Downloads` and `~/Desktop`.
- Never upload to the display. Only the user does that.
- Don't change the Teensy firmware unless asked. Reading it is fine and useful.
- Commit only when asked. Nothing is committed in either repo yet; the web repo also holds the user's own unfinished work (the Firmware pane, `src/lib/firmwareUpdater.ts` with type errors that are not ours). Add to it, don't tidy it.
- Use the editor only through the in-process agent (`compile/NxHook.cs`, `dev/nxed`, `nextion-compile`). Analyse file formats; don't decompile the editor or call its compiler internals. Wine only, no VM. Don't attach `winedbg` to a running editor, and keep `ANTHROPIC_API_KEY` out of Wine's environment.
- The user usually has their own `hmi-server` (port 8377) and Vite dev server running, and often the official editor. Use your own `NEXTION_COMPILE_HOME`, `NEXTION_HMI_HOME` and ports for tests (`dev/README.md` shows how). Kill only processes you started, by PID. Their dev server hot-reloads the pane as you save, so every save must leave it working: add an export and its use in one edit, not two. If a change needs their server restarted, say so.

## Part 1: blocks

A block has a design-time description (kind, label, icon, style, states, behaviour, action) and a translation into built-in components, generated pictures and generated code. Design the model first; the questions below decide whether it holds up.

**Where the block description is stored.** It has to travel with the `.HMI`, survive a save in the official editor, and cost nothing on the display. Candidates: marker comments in event code (we already do this for linked code, `//@shared NAME` … `//@end`); an extra entry in the container (check with the headless editor whether it keeps unknown entries on save; I expect it drops them); a sidecar file (awkward, because the browser holds a handle for one file only). Test before choosing: do comments reach the `.tft` or add to its size, and what does the editor preserve. My expectation is that comment markers win.

**How a block gets its look.** A modern button needs rounded corners, soft shadows, icons and antialiased type, which Nextion can only show as pictures. Two ways to deliver them, and the block model should allow both:

- State sheets, as the real project does by hand: the editor composes one full-screen picture per state from all the blocks on the page, and each block becomes a `crop`. This is cheap in flash and it is what the firmware already expects (`picc=2`, `picc=3`). The editor replaces the outside image tool.
- Per-block pictures on a built-in button or dual-state button (`pic`, `pic2`), for blocks that move or appear on their own.

Generated pictures must be recognisable as generated, be rebuilt deterministically, be removed when nothing uses them, and never take or shift an id that existed before. The picture encoder (`nextion_hmi/pictures.py`) is byte-identical to the editor's; only PNG input has been tested.

**Text.** A label is either baked into the art (any typeface, but fixed) or a live `text` component that the firmware or event code can change (drawn with a Nextion `.zi` bitmap font). Each label needs that choice, with a sensible default. We can decode `.zi` fonts pixel-exactly (`nextion_hmi/fonts.py`, `fonts/` in the pane) but cannot create them yet. A `.zi` generator from a TTF/OTF would let live text match the baked art; treat it as a stretch goal, and if you build it, prove it against the editor (the editor accepts the font and the rendering matches).

**Colour.** The display is RGB565. Preview what the user will actually get, including banding in gradients, and consider dithering generated art.

**The firmware interface.** Every block exposes named parts with pinned names and ids: the touch target, the state the firmware can set, the text it can fill. Show that interface in the inspector in the firmware's terms ("lights up when the firmware sends `r3.picc=3`", "reports touch as id 14"), and feed it to the existing Ids view and `hmi ids --format c`.

**Which blocks.** Start from what the real project needs, then add what any touch UI needs. My list, in the order I would build it; change it if reading the project shows something better:

1. Button: momentary, with label and/or icon, a pressed look, and an action.
2. Toggle: stays lit; the state can be set by touch, by event code or by the firmware. This is `r0`…`r8`.
3. Tile with live text: art with a text field the firmware fills. This is `loop0`…`loop7`.
4. Repeater or grid: N copies of a block laid out in rows and columns with numbered names (`loop0`…`loop7`), because the firmware addresses them with `loop%d`.
5. Behaviours that attach to a block instead of being hand-written: blink or pulse (generates what `blink_timer` does today, once, with the mask logic), long press, repeat while held.
6. Shared page layout: the three performance pages are the same layout with the same ids. Edit the shared part once and keep every page that uses it aligned, ids included.
7. Header or status bar with info fields (`pInf0`…`pInf2`); page switcher with position dots.
8. Segmented control (one of N), stepper (− value +), slider with a readout, meter or progress bar.
9. Settings list (rows with label, value and chevron), confirm dialog, short banner message.
10. Text or number field that opens a keyboard page. The rules are known and fiddly (`key` number, `vscope` global, keyboard page name and fonts; see README), so the block should apply them.
11. A theme: colours, corner radius, spacing and typeface chosen once per project, with every block redrawn when it changes; and a built-in icon set.

Go deep on items 1 to 6 and prove the model with them before widening. A block kind should be cheap to add once the model is right; if it isn't, the model is wrong.

## Part 2: flow view

The question this view answers is "what happens when I touch this?", for the whole project at a glance.

- Pages are nodes with live thumbnails. Links come from everything that changes the page or reacts to a touch: `page X` in event code (by name, by number, or through a variable such as the keyboard pages' `page loadpageid.val`, which means "back to the caller"), the page swipe attributes, keyboard bindings (`key`), and touches reported to the firmware.
- In this project the firmware does all the navigation, so "reports to the firmware" has to be a first-class destination, not an absence of links. The firmware sources sit in the same repo as the server: read the enums and the `switch` in `src/nextion_main.cpp`, and the `NEXTION_PRINT` calls, to show which ids the firmware handles, under which name, and which pages it opens. Flag enum entries that no longer match a component. Read only.
- Dragging from a control to a page creates the link. So does choosing from a list, for people who don't drag. Removing the link removes only what creating it added.
- Navigation is one action among several. The same model should cover: go to a page, go back, show or hide a component, set a value or text, start or stop a timer, call a macro, report to the firmware. The inspector's event section and the flow view are two views of that one model.
- **Event code stays the source of truth.** Actions are read out of the code and written back into it, so a project edited in the official editor shows the same links, and code we don't recognise appears as "custom code" with a way into the code editor, untouched. Decide how generated lines are marked so that hand-written code around them is safe. Check what the display does with statements after a `page` instruction, and show a link that sits inside an `if` as conditional.
- Say what is wrong with the flow: pages nothing leads to, pages with no way out, links to a page that no longer exists.
- Node positions are a convenience. Lay the graph out automatically so it is useful with nothing stored; remembering a manual arrangement in the browser is enough.
- Stretch: a click-through preview that follows the links.

## How to work

- Before building, write the block model and the action model down briefly and check them against the real project: can every component on `main` be described by a block or left as it is, with ids and names unchanged? Ask the user only what is theirs to decide (for example whether the editor should take over drawing the page art, or whether hand-drawn art stays and blocks only wrap it), in one round, then drive to completion. They prefer finished work to check-ins.
- For parallel work the user wants Fable agents at high effort. What worked before: disjoint file ownership, the written contract in `dev/CONTRACT.md` updated first, a separate environment and ports per agent. Clean up per-agent editor environments afterwards (about 1.7 GB each).
- The compiler is the judge. Every file the library writes must open and compile in the headless editor (`nextion-compile`, with your own `NEXTION_COMPILE_HOME`). Rules in the code checker are only added when checked against it.
- Test the pane in headless Chrome through `dev/cdp.mjs`. Library tests: `cd tools/nextion-hmi && python3 -m unittest discover tests` (131 pass today). The pane must stay clean under `tsc` and `eslint` for our files.

## Done means

- On a copy of the real project: the buttons, toggles, tiles and the blink behaviour of `main` are converted to blocks; `hmi ids --diff` against the original shows no component, page or picture id moved and no firmware-used name changed; the result compiles with 0 errors.
- A new page built only from blocks and links, with no hand-placed crop, hotspot or typed `page` instruction, compiles and looks in the editor's own rendering (`nxed` `shot`) like our canvas shows it.
- Opening the block-built file in the official editor, saving it there and reopening it in ours keeps every block, or shows it as detached where it was changed.
- The flow view shows the real project's story correctly: which touches go to the firmware and under which enum name, where swipes lead, and how the keyboard page returns.
- Report what was verified and how, and what was not. Nothing so far has been checked on the physical display, so say plainly which claims rest on the compiler and the editor's rendering alone.

## State you should know about

- Upload from the pane (`/api/upload`, which runs `scripts/nextion_upload.py`, the same code the Nextion Uploader app uses) failed at the end of the last session: the display answered no handshake at any baud, from the command line as well. The cause was not found. Since then the user has changed the firmware themselves (`src/nextion_main.h` now fixes the display link at 921600 baud and expects the project's start-up code to set it; the old in-firmware display updater is gone). It is not part of this task; don't investigate it or upload unless asked.
- Text is handled as Latin-1 throughout. `p[dp].name` inside macros compiles but has not been run on a display.
