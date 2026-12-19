// Total Control 1.6: sliders on the setup pages, for amounts (a level, a time, a tempo, a parameter's value), never
// for numbers that name something. Made with the pane's block engine and the real art code in headless Chrome; run
// through driver.mjs, as the scripts of pedal-1.2 to pedal-1.5:
//
//   WEB_EDITOR=~/projects/totalcontrol HMI_SERVER=http://127.0.0.1:8613 HTTP_PORT=5323 \
//     node driver.mjs sliders.ts IN.HMI OUT_DIR ['{"save":false}']
//
// It can be run again on its own result: every step says what a page should hold. No existing page, component,
// picture or font changes its id; the sliders and their pictures are appended.
//
// The contract with the firmware is display/FIRMWARE-INTERFACE.md ("The slider message", pages 4, 9, 10 and 22).
//
// What it makes:
// - five Nextion Slider components (type 1, horizontal), each 44 px high, with pictures of their own: the track
//   (`pic`, the tile under it with an empty track), the part already passed (`pic1`, the same track lit in the
//   accent orange) and a cream knob (`pic2`, the cursor, shared by all five). Every slider lies on a flat piece of
//   its tile's body, so the knob's picture, which is opaque, fits wherever it stands: it carries the body, the lit
//   track at its left and the empty track at its right, and the knob covers the track's whole height.
// - message: `numS` (46) over the tile of `numT`, `valS` (47) over the tile of `valT`, both hidden as the page
//   loads; the captions `numL` and `valL` hold 16 characters (din13: 16 W are 144 px, the captions 172 and 188).
// - tempo: the BPM tile in two parts: caption, − the number + at the top, `bpmS` (15) across the whole tile under
//   them. The stepper block is gone from the page's blocks: its art is in a picture under the page's sheets
//   (`tempo_under.png`, and `tempo_under_lit.png` with − and + pressed), and `bpm`, `bpmM`, `bpmP`, `bpmT` are plain
//   components with their ids, names and code.
// - device: the BRIGHTNESS tile is its caption, `brightS` (21) and the number at its right (the art code's place for
//   a slider's readout). − and + are gone: `brightM` and `brightP` (5, 6) are 2 x 2 hotspots under the slider that
//   never report and are never drawn. The tile's art is under the page's sheets (`device_under.png`). The slider is
//   the display's own: a move sets `dim` and `brightT`, the release also `dims=dim`; the page sets `brightS.val=dim`
//   as it loads.
// - ampParam (round 2; round 1's `valS` over `valT` is retired): a page of sliders with tabs for a block's modes.
//   - Every row is the name's tile at the left, a slider `s0`-`s4` (44-48) on the page's ground in the middle and
//     the value's tile at the right (the two tiles were one joined row before). The sliders are hidden as the page
//     loads; a row's slider has a lit look for the selected row that the firmware switches (`pic1`, `pic2`: the
//     part passed orange instead of quiet, the knob with an orange dot), since a slider's pictures can be changed
//     at run time (tried in the editor's simulator).
//   - `valS` (43) is a 2 x 2 hotspot under the first row's slider, never drawn, never reporting, under its name.
//   - The tabs `t0`-`t4` (49-53): five chips across the header between ← and ⌂, texts with pictures of their own
//     (`ampparam_tabs.png`, `_lit`, and `_none`, the header's ground, for the slots a block with fewer modes leaves
//     empty: the firmware shows those blank), hidden as the page loads, reporting their release.
//   - `pageT` (54): the page count between ▲ and ▼ (which are shorter for it, and with it 64 px wide), and on a
//     tabbed block, whose header has no PAGE field, what is being picked: two lines of dinc24 ("VALUE A" over "1/2").
import { DisplayComponent, DisplayPage, DisplayProject, getCatalog, getProjectFile, openProject, pictureUrl, putPicture, saveProject } from "@pane/api";
import { Doc, docOf, newComponent, pagesToSave, withComponents } from "@pane/document";
import { componentName, rectOf, TYPE, withValues } from "@pane/model";
import { applyPictureIds, assertIdsStable, BlockSpec, canvasRenderer, checkPage, genRegions, moveBlock, planPictures, readPageBlocks, updateBlock, updatePageBlocks } from "@pane/blocks";
import { ART, blockContext, materialiseOnServer } from "@pane/blocks/browser";
import * as art from "@pane/blocks/art";
import { fontStoreFor } from "@pane/fonts/fontStore";
import { drawPage, PictureImages } from "@pane/render";

declare global {
  interface Window {
    run: (session: string, args: { save?: boolean }) => Promise<unknown>;
  }
}

type Rect = { x: number; y: number; w: number; h: number };

const base64 = (bytes: Uint8Array | Uint8ClampedArray) => {
  let text = "";
  for (let i = 0; i < bytes.length; i += 0x8000) text += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
  return btoa(text);
};
const hex2 = (n: number) => n.toString(16).toUpperCase().padStart(2, "0");

// ---- the sliders ---------------------------------------------------------------------------------------------
type Slider = {
  page: string;
  pageId: number;
  name: string;
  id: number;
  rect: Rect;
  /** The range and value the design gives; the firmware sets its own before it shows a slider. */
  min: number;
  max: number;
  val: number;
  /** Sends the slider message (25 ...); brightS is the display's own and sends nothing. */
  report: boolean;
  /** Its two pictures: FILE.png (the track) and FILE_lit.png (the part passed). */
  file: string;
};
// Every slider is 44 high and lies 2 px inside its tile's body (the body is 2 px inside the tile's box), on a piece of
// it that is one colour: the script checks that before it draws anything.
const H = 44;
const SLIDERS: Slider[] = [
  // message: numT's tile is 38,164 96 x 52, valT's 210,164 112 x 52.
  { page: "message", pageId: 4, name: "numS", id: 46, rect: { x: 42, y: 168, w: 88, h: H }, min: 0, max: 127, val: 25, report: true, file: "slider_message_num" },
  { page: "message", pageId: 4, name: "valS", id: 47, rect: { x: 214, y: 168, w: 104, h: H }, min: 0, max: 127, val: 100, report: true, file: "slider_message_val" },
  // tempo: the lower part of the BPM tile (0,52 300 x 120), under − the number +.
  { page: "tempo", pageId: 9, name: "bpmS", id: 15, rect: { x: 6, y: 124, w: 288, h: H }, min: 30, max: 300, val: 120, report: true, file: "slider_tempo_bpm" },
  // device: the BRIGHTNESS tile (0,52 240 x 72) under its caption, the number at its right.
  { page: "device", pageId: 10, name: "brightS", id: 21, rect: { x: 6, y: 73, w: 168, h: H }, min: 10, max: 100, val: 100, report: false, file: "slider_device_bright" },
];
// The art code's slider, "line and knob" (looks/slider.ts): a 6 px track in the theme's well colour with a rim, the
// part passed in the tone, a cream knob of radius 13 with a dot of the tone, for a body 44 high.
const SLIDER_LOOK = { variant: "line", tone: "accent" as const, readout: false };
const TRACK = { y: 19, h: 6 }; // round(body.y + (44 - 6) / 2), from the slider's top
const KNOB = { w: 26, r: 13 }; // the knob's picture: as wide as the knob, as high as the slider
// The knob's picture is drawn wherever the knob stands, so its centre runs from KNOB.w / 2 to w - KNOB.w / 2: at the
// left end of a 288 px slider it covers the track's first 26 px, at the right end its last 26.

// ---- tempo: the BPM tile -------------------------------------------------------------------------------------
const BPM_TILE = { x: 0, y: 52, w: 300, h: 120 };
// The stepper's box at the top of the tile: the caption BPM, then − the number +. It is drawn over the tile's body
// down to the row above its own bottom corners, so the two read as one body.
const BPM_TOP_H = 76;
const BPM_CUT = BPM_TILE.y + 2 + (BPM_TOP_H - 4) - 3; // 123
// ---- device: the BRIGHTNESS tile -----------------------------------------------------------------------------
const BRIGHT_TILE = { x: 0, y: 52, w: 240, h: 72 };
// The number at the right end, where the art code's slider puts its readout; din32 "100" is 39 px.
const BRIGHT_T = { x: 178, y: 71, w: 56, h: 48 };
// − and + are not needed for ten steps of brightness: kept as 2 x 2 hotspots under the slider (never drawn, never
// touched, never reporting), under their names, so that no id and no name of `nextion_ids.h` changes.
const BRIGHT_UNUSED: Record<string, Rect> = { brightM: { x: 60, y: 94, w: 2, h: 2 }, brightP: { x: 64, y: 94, w: 2, h: 2 } };
// message: the captions over the steppers hold a value too ("VELOCITY 127", "TIME 1270ms").
const CAPTION_MAX = 16;

// ---- ampParam (round 2) --------------------------------------------------------------------------------------
const PARAM = { pageId: 22, y: 52, rowH: 34, rows: 5 };
// A row: the name's tile (text 105 px: "Oversampling" is 102 px of din20, "Auto make-up" 104), the slider, the
// value's tile (text 110 px: "TubeScreamer" 109, the widest enumeration's short names 110, a number at most 78).
// ▲, the page count and ▼ take x 416 on.
// (The name's tile starts at x 1, so that its hotspot, a pixel larger all round, starts at 0: "Nothing leaves the screen".)
const NAME_BOX = { x: 1, w: 125 };
const ROW_SLIDER = { x: 128, w: 156 };
const VALUE_BOX = { x: 286, w: 130 };
// The row's slider on the ground: the art code's track, 6 px; a knob of radius 11 (it fits the row's 30 px body);
// the knob's picture is as wide as the knob and as high as the row.
const ROW_TRACK = { y: 14, h: 6 }; // round(body.y + (34 - 6) / 2), from the row's top
const ROW_KNOB = { w: 22, r: 11 };
const ROW_SLIDERS = Array.from({ length: PARAM.rows }, (_, i) => ({ name: `s${i}`, id: 44 + i, rect: { x: ROW_SLIDER.x, y: PARAM.y + i * PARAM.rowH, w: ROW_SLIDER.w, h: PARAM.rowH } }));
// ▲, the page count, ▼. The count also carries what is being picked on a tabbed block, whose header has no PAGE
// field: two lines of dinc24, "VALUE B" (56 px) over "10/10" (37 px).
const UP_B = { x: 416, y: 52, w: 64, h: 56 };
const PAGE_T = { x: 416, y: 108, w: 64, h: 58 };
const DOWN_B = { x: 416, y: 166, w: 64, h: 56 };
const PAGE_T_MAX = 16; // 14 characters and the line break (\r is two bytes on the display)
// The tabs: five chips across the header between ← and ⌂ (each 73 or 74 px). A label of dinc24 fits one if it is no
// wider than about 66 px ("COMMON" 61, "SUPER 40" 64; "MICROPITCH" is 83: din13, 60).
const TAB_STRIP = { x: 56, y: 0, w: 368, h: 48 };
const tabRect = (i: number) => {
  const x0 = TAB_STRIP.x + Math.round((i * TAB_STRIP.w) / 5);
  const x1 = TAB_STRIP.x + Math.round(((i + 1) * TAB_STRIP.w) / 5);
  return { x: x0, y: TAB_STRIP.y, w: x1 - x0, h: TAB_STRIP.h };
};
const TAB_TEXTS = ["COMMON", "NAM", "PLEXI 50", "SUPER 40", "AC30 TB"];
// valS (43), retired: under the first row's slider, which lies over it.
const VAL_S_UNUSED = { x: 200, y: 60, w: 2, h: 2 };
// Pictures that round 1 made and round 2 takes over at their ids (valS's), by file name.
const TAKEN_OVER: Record<string, string> = { "slider_row.png": "slider_ampparam_val.png", "slider_row_passed.png": "slider_ampparam_val_lit.png" };
const ORANGE = 64325;

const CREAM = 63322;
const MUTED = 42161;

window.run = async (session: string, args) => {
  let project: DisplayProject = await openProject("TotalControl.HMI", await getProjectFile(session));
  const got = await getCatalog(project.session, { canCompile: true, canUpload: false, structural: true } as never);
  if (!got) throw new Error("no catalog");
  const catalog = got.catalog;
  const log: string[] = [];

  const before = docOf(project);
  let doc: Doc = before;
  const ctx = () => blockContext(project, catalog, doc);
  const pageIndex = (name: string) => {
    const i = doc.pages.findIndex((p) => p.name === name);
    if (i < 0) throw new Error("no page " + name);
    return i;
  };

  // ---- helpers (as in pedal-1.4/nam.ts and pedal-1.5/looper.ts) ------------------------------------------------
  const editPage = (page: string, f: (p: DisplayPage) => DisplayPage) => {
    const P = pageIndex(page);
    doc = { ...doc, pages: doc.pages.map((p, i) => (i === P ? f(p) : p)) };
  };
  const edit = (page: string, name: string, f: (c: DisplayComponent) => DisplayComponent) => {
    let found = false;
    editPage(page, (p) => ({
      ...p,
      components: p.components.map((c, i) => {
        if (i === 0 || componentName(c) !== name) return c;
        found = true;
        return f(c);
      }),
    }));
    if (!found) throw new Error(`no component ${page}.${name}`);
  };
  const values = (page: string, name: string, v: Record<string, number | string>) => edit(page, name, (c) => withValues(c, v));
  const place = (r: Rect) => ({ ...r, endx: r.x + r.w - 1, endy: r.y + r.h - 1 });
  const code = (page: string, name: string, section: string, f: (code: string) => string) =>
    edit(page, name, (c) => {
      if (!c.events.some((e) => e.section === section)) throw new Error(`${page}.${name} has no event ${section}`);
      return { ...c, events: c.events.map((e) => (e.section === section ? { ...e, code: f(e.code) } : e)) };
    });
  const pageCode = (page: string, section: string, f: (code: string) => string) =>
    editPage(page, (p) => ({
      ...p,
      components: p.components.map((c, i) => {
        if (i !== 0) return c;
        if (!c.events.some((e) => e.section === section)) throw new Error(`page ${page} has no event ${section}`);
        return { ...c, events: c.events.map((e) => (e.section === section ? { ...e, code: f(e.code) } : e)) };
      }),
    }));
  /** The lines at the end of the code, each once, in this order. */
  const withLines = (...wanted: string[]) => (old: string) => {
    const kept = old.split("\n").filter((l) => !wanted.includes(l.trim()));
    return [...kept, ...wanted].join("\n").replace(/^\n+/, "");
  };
  /** The code without this line. */
  const withoutLine = (line: string) => (old: string) =>
    old
      .split("\n")
      .filter((l) => l.trim() !== line)
      .join("\n");
  const update = (page: string, name: string, change: (spec: BlockSpec) => BlockSpec) => {
    doc = updateBlock(doc, pageIndex(page), name, change, ctx());
  };
  const move = (page: string, name: string, rect: Rect) => {
    doc = moveBlock(doc, pageIndex(page), name, rect, ctx());
  };
  const component = (page: string, name: string) => {
    const found = doc.pages[pageIndex(page)].components.find((c, i) => i > 0 && componentName(c) === name);
    if (!found) throw new Error(`no component ${page}.${name}`);
    return found;
  };
  const exists = (page: string, name: string) => doc.pages[pageIndex(page)].components.some((c, i) => i > 0 && componentName(c) === name);
  const idOf = (page: string, name: string) => doc.pages[pageIndex(page)].components.findIndex((c, i) => i > 0 && componentName(c) === name);
  const expectIds = (page: string, names: Record<string, number>) => {
    for (const [name, id] of Object.entries(names)) {
      const at = idOf(page, name);
      if (at !== id) throw new Error(`${page}.${name} is id ${at}, the contract says ${id}: ${doc.pages[pageIndex(page)].components.map((c, i) => `${i} ${componentName(c)}`).join(", ")}`);
    }
  };
  const entry = (type: number) => {
    const e = catalog.components.find((c) => c.type === type);
    if (!e) throw new Error("no catalog entry " + type);
    return e;
  };
  /** A component of the page's own (not a block): appended once, then kept as described. */
  const plain = (page: string, name: string, type: number, rect: Rect, v: Record<string, number | string>) => {
    if (!exists(page, name)) editPage(page, (p) => withComponents(p, [...p.components, newComponent(entry(type), name, rect)]));
    if (component(page, name).type !== type) throw new Error(`${page}.${name} is not of type ${type}`);
    values(page, name, { ...place(rect), ...v });
  };
  /** The component at its id made a new one of another type, under its name (once; then kept as described). Appended if missing. */
  const retype = (page: string, name: string, type: number, rect: Rect, v: Record<string, number | string>) => {
    if (!exists(page, name)) editPage(page, (p) => withComponents(p, [...p.components, newComponent(entry(type), name, rect)]));
    if (component(page, name).type !== type) {
      const at = idOf(page, name);
      editPage(page, (p) => withComponents(p, p.components.map((c, i) => (i === at ? newComponent(entry(type), name, rect) : c))));
    }
    values(page, name, { ...place(rect), ...v });
  };
  /** A block taken out of the page's blocks: its components stay as they are, plain. */
  const dropBlock = (page: string, name: string) => {
    const P = pageIndex(page);
    doc = updatePageBlocks(doc, P, (now) => (now.blocks.some((b) => b.name === name) ? { record: now.record, blocks: now.blocks.filter((b) => b.name !== name) } : now));
  };
  /** The block's generated regions in an event made plain code: the marker lines go, the lines between stay. */
  const unwrapGen = (block: string) => (old: string) => {
    const regions = genRegions(old).filter((r) => r.name === block);
    if (!regions.length) return old;
    const drop = new Set(regions.flatMap((r) => [r.start, r.end]));
    return old
      .split("\n")
      .filter((_, i) => !drop.has(i))
      .join("\n");
  };

  // ======================= the slider components =================================================================
  const SLIDER_DEFAULTS = {
    mode: 0, // horizontal
    sta: 2, // background: a picture (its own, of its size)
    psta: 1, // the cursor: a picture
    wid: 255,
    hig: 255,
    dis: 0, // no rounding of the background's corners
    ch: 100, // the background over the whole height
    sendkey: 0, // no 65 message: the slider message comes from its event code
    drag: 0,
    vscope: 0,
    aph: 127,
    effect: 0,
  };
  /** The slider message: `25 <page> <id> <event> <lo> <hi> FF FF FF`. */
  const reportCode = (pageId: number, id: number, name: string, event: number) =>
    [`printh 25 ${hex2(pageId)} ${hex2(id)} ${hex2(event)}`, `prints ${name}.val,2`, "printh FF FF FF"].join("\n");
  const sliderCode = (s: Slider, event: number) =>
    s.report ? reportCode(s.pageId, s.id, s.name, event) : ["dim=brightS.val", "covx dim,brightT.txt,0,0", ...(event === 0 ? ["dims=dim"] : [])].join("\n");
  for (const s of SLIDERS) {
    if (pageIndex(s.page) !== s.pageId) throw new Error(`page ${s.page} is ${pageIndex(s.page)}, not ${s.pageId}`);
    plain(s.page, s.name, TYPE.SLIDER, s.rect, { ...SLIDER_DEFAULTS, minval: s.min, maxval: s.max, val: s.val });
    // Touch Press, Touch Move (codesslide), Touch Release.
    code(s.page, s.name, "codesdown", () => sliderCode(s, 1));
    code(s.page, s.name, "codesslide", () => sliderCode(s, 2));
    code(s.page, s.name, "codesup", () => sliderCode(s, 0));
  }

  // ======================= message: the captions, hiding =========================================================
  values("message", "numL", { txt_maxl: CAPTION_MAX });
  values("message", "valL", { txt_maxl: CAPTION_MAX });
  pageCode("message", "codesload", withLines("vis numS,0", "vis valS,0"));
  expectIds("message", { numM: 19, numP: 20, numT: 21, valM: 23, valP: 24, valT: 25, numL: 35, valL: 36, namP: 43, namA: 44, namB: 45, numS: 46, valS: 47 });

  // ======================= ampParam (round 2): sliders in the rows, tabs, the page count ===========================
  const AP = "ampParam";
  if (pageIndex(AP) !== PARAM.pageId) throw new Error(`page ${AP} is ${pageIndex(AP)}, not ${PARAM.pageId}`);
  // Round 1's slider over valT is retired: a hotspot under the first row's slider, never drawn, never reporting.
  retype(AP, "valS", TYPE.HOTSPOT, VAL_S_UNUSED, { sendkey: 0, vscope: 0 });
  pageCode(AP, "codesload", withoutLine("vis valS,0"));
  // The rows: the name's tile and the value's tile are tiles of their own (they were joined into one row), with the
  // slider between them, so that a row whose slider is hidden still reads as a row.
  const unjoined = (s: BlockSpec): BlockSpec => {
    const look = { ...(s.look ?? {}) } as Record<string, unknown>;
    delete look.join;
    return { ...s, look } as BlockSpec;
  };
  update(AP, "n%d", unjoined);
  move(AP, "n%d", { x: NAME_BOX.x, y: PARAM.y, w: NAME_BOX.w, h: PARAM.rowH });
  update(AP, "v%d", unjoined);
  move(AP, "v%d", { x: VALUE_BOX.x, y: PARAM.y, w: VALUE_BOX.w, h: PARAM.rowH });
  move(AP, "upB", UP_B);
  move(AP, "downB", DOWN_B);
  // The row sliders: 0-1000, the slider message, hidden as the page loads.
  for (const s of ROW_SLIDERS) {
    plain(AP, s.name, TYPE.SLIDER, s.rect, { ...SLIDER_DEFAULTS, minval: 0, maxval: 1000, val: 500 });
    code(AP, s.name, "codesdown", () => reportCode(PARAM.pageId, s.id, s.name, 1));
    code(AP, s.name, "codesslide", () => reportCode(PARAM.pageId, s.id, s.name, 2));
    code(AP, s.name, "codesup", () => reportCode(PARAM.pageId, s.id, s.name, 0));
  }
  // The tabs: texts over pictures of their own, reporting their release.
  const fontId = (name: string) => {
    const font = project.fonts.find((f) => f.name === name);
    if (!font) throw new Error("the project has no font " + name);
    return font.id;
  };
  const FONT = { din20: fontId("din20"), dinc24: fontId("dinc24") };
  TAB_TEXTS.forEach((txt, i) =>
    plain(AP, `t${i}`, TYPE.TEXT, tabRect(i), { sta: 0, style: 0, isbr: 0, sendkey: 1, vscope: 0, font: FONT.dinc24, pco: CREAM, xcen: 1, ycen: 1, txt, txt_maxl: 10 })
  );
  // The page count, and what is being picked on a tabbed block: two lines.
  plain(AP, "pageT", TYPE.TEXT, PAGE_T, { sta: 0, style: 0, isbr: 1, sendkey: 0, vscope: 0, font: FONT.dinc24, pco: CREAM, xcen: 1, ycen: 1, txt: "", txt_maxl: PAGE_T_MAX });
  pageCode(AP, "codesload", withLines(...ROW_SLIDERS.map((s) => `vis ${s.name},0`), ...TAB_TEXTS.map((_, i) => `vis t${i},0`)));
  expectIds(AP, { n0A: 6, v4H: 35, upB: 36, downB: 37, fineM: 39, valT: 40, fineP: 41, bigP: 42, valS: 43, s0: 44, s4: 48, t0: 49, t4: 53, pageT: 54 });

  // ======================= tempo: the BPM tile in two parts ======================================================
  // Where the stepper's pieces are, by the art code: its minus and plus, and the room for its number.
  const theme = ctx().theme;
  const BPM_LOOK = { ...art.defaultLook("stepper", theme), caption: "BPM" };
  const bpmRequest = { kind: "stepper" as const, look: BPM_LOOK, theme, state: "normal" as const, width: BPM_TILE.w, height: BPM_TOP_H };
  const atTile = (b: { x: number; y: number; w: number; h: number }) => ({ x: BPM_TILE.x + b.x, y: BPM_TILE.y + b.y, w: b.w, h: b.h });
  const pieces = art.partBoxes(bpmRequest);
  const minusBox = pieces.find((p) => p.part === "minus");
  const plusBox = pieces.find((p) => p.part === "plus");
  const numberBox = art.labelBox(bpmRequest);
  if (!minusBox || !plusBox || !numberBox) throw new Error("the stepper art gave no minus, plus or number");
  const cut = (r: Rect): Rect => ({ ...r, h: Math.min(r.h, BPM_CUT - r.y) });
  dropBlock("tempo", "bpm");
  values("tempo", "bpm", place(BPM_TILE));
  values("tempo", "bpmM", place(cut(atTile(minusBox))));
  values("tempo", "bpmP", place(cut(atTile(plusBox))));
  values("tempo", "bpmT", place(cut(atTile(numberBox))));
  for (const name of ["bpmM", "bpmP"]) {
    code("tempo", name, "codesdown", unwrapGen("bpm"));
    code("tempo", name, "codesup", unwrapGen("bpm"));
  }
  expectIds("tempo", { bpm: 4, bpmM: 5, bpmP: 6, bpmT: 7, tap: 8, beatH: 14, bpmS: 15 });

  // ======================= device: the BRIGHTNESS tile ===========================================================
  const BRIGHT_LOOK = { ...art.defaultLook("stepper", theme), caption: "Brightness %", fixed: true };
  dropBlock("device", "bright");
  values("device", "bright", place(BRIGHT_TILE));
  values("device", "brightT", place(BRIGHT_T));
  for (const [name, rect] of Object.entries(BRIGHT_UNUSED)) retype("device", name, TYPE.HOTSPOT, rect, { sendkey: 0, vscope: 0 });
  pageCode("device", "codesload", withLines("brightS.val=dim"));
  expectIds("device", { bright: 4, brightM: 5, brightP: 6, brightT: 7, dtapT: 20, brightS: 21 });

  assertIdsStable(before, doc, {});
  for (const page of ["message", "tempo", "device", "ampParam"]) {
    for (const comp of doc.pages[pageIndex(page)].components.slice(1)) {
      const r = rectOf(comp);
      if (r.x < 0 || r.y < 0 || r.x + r.w > 480 || r.y + r.h > 272) throw new Error(`${page}.${componentName(comp)} leaves the screen: ${JSON.stringify(r)}`);
    }
  }
  // Nothing else of these pages may overlap a slider but what it is shown in place of (the text it hides, a NAM tile,
  // which hides the steppers' row), the tile's art crop under it, and brightM / brightP, which never draw.
  // On ampParam the tabs lie over the header (its art and the BLOCK and PAGE fields, which hide while tabs show), and
  // the retired valS under the first row's slider.
  const UNDER: Record<string, string[]> = {
    "message.numS": ["numT", "namP"],
    "message.valS": ["valT", "namA"],
    "tempo.bpmS": ["bpm"],
    "device.brightS": ["bright", "brightM", "brightP"],
    "ampParam.s0": ["valS"],
    ...Object.fromEntries(TAB_TEXTS.map((_, i) => [`ampParam.t${i}`, ["top", "topF0", "topF1"]])),
  };
  const ownPlaces = [
    ...SLIDERS.map((s) => ({ page: s.page, name: s.name, rect: s.rect })),
    ...ROW_SLIDERS.map((s) => ({ page: AP, name: s.name, rect: s.rect })),
    ...TAB_TEXTS.map((_, i) => ({ page: AP, name: `t${i}`, rect: tabRect(i) })),
    { page: AP, name: "pageT", rect: PAGE_T },
  ];
  for (const s of ownPlaces) {
    const allowed = UNDER[`${s.page}.${s.name}`] ?? [];
    const own = idOf(s.page, s.name);
    // A hotspot under it (a lower id) draws nothing and gets no touch where it lies.
    for (const [index, comp] of doc.pages[pageIndex(s.page)].components.entries()) {
      if (index === 0) continue;
      const name = componentName(comp);
      if (name === s.name || allowed.includes(name) || comp.type === TYPE.TIMER || comp.type === TYPE.VARIABLE) continue;
      if (comp.type === TYPE.HOTSPOT && index < own) continue;
      const r = rectOf(comp);
      const a = s.rect;
      if (r.x < a.x + a.w && a.x < r.x + r.w && r.y < a.y + a.h && a.y < r.y + r.h) throw new Error(`${s.page}.${s.name} overlaps ${name} ${JSON.stringify(r)}`);
    }
  }

  // ---- the sheets ---------------------------------------------------------------------------------------------
  const made = await materialiseOnServer(doc, project, catalog);
  project = made.project;
  doc = made.doc;
  log.push(...made.put.map((p) => `picture ${p.id} ${p.fileName} ${p.replaced ? "replaced" : "added"}`), ...made.notes);
  const sheetsOf = (page: string) => {
    const record = readPageBlocks(doc.pages[pageIndex(page)]).record;
    if (record.sheets?.normal === undefined || record.sheets?.lit === undefined) throw new Error("no sheets on " + page);
    return { normal: record.sheets.normal, lit: record.sheets.lit };
  };

  // ---- pictures of its own -----------------------------------------------------------------------------------
  const loadImage = async (id: number) => createImageBitmap(await (await fetch(pictureUrl(project, id))).blob());
  const canvasOf = (w = 480, h = 272) => {
    const canvas = document.createElement("canvas");
    canvas.width = w;
    canvas.height = h;
    const c = canvas.getContext("2d", { willReadFrequently: true });
    if (!c) throw new Error("no canvas");
    return { canvas, c };
  };
  /** The pictures of this script's own that this run drew differently, by file name. */
  const ownChanged = new Set<string>();
  /** Puts a picture (as display colours) under its file name; nothing is sent when the project holds these pixels already. */
  const putImage = async (fileName: string, image: ImageData) => {
    const { width, height } = image;
    const existing =
      project.pictures.find((p) => p.fileName === fileName) ?? (TAKEN_OVER[fileName] ? project.pictures.find((p) => p.fileName === TAKEN_OVER[fileName]) : undefined);
    if (existing) {
      const bitmap = await loadImage(existing.id);
      if (bitmap.width === width && bitmap.height === height) {
        const { c: old } = canvasOf(width, height);
        old.drawImage(bitmap, 0, 0);
        const now = old.getImageData(0, 0, width, height).data;
        if (now.every((v, i) => v === image.data[i])) return existing.id;
      }
    }
    const png = await art.encodePng(image);
    const answer = await putPicture(project.session, { id: existing ? existing.id : null, fileName, file: base64(png), width, height, rgba: base64(image.data) });
    project = answer.project;
    if (answer.id === undefined) throw new Error("no picture id");
    log.push(`picture ${answer.id} ${fileName} ${width}x${height} ${existing ? "replaced" : "added"}`);
    ownChanged.add(fileName);
    return answer.id;
  };
  const putOwn = (fileName: string, c: CanvasRenderingContext2D) => putImage(fileName, art.quantise565(c.getImageData(0, 0, 480, 272), true));
  /**
   * The page's sheets are drawn over these pictures (its "backdrop"), and drawn here, for this page: a sheet's
   * name says what is drawn on it, but not the pixels of the picture under it, so after that one changed the
   * sheet has to be drawn again. (As pedal-1.2/views.ts does for flow and perfLoops.)
   */
  const sheetsOver = async (page: string, under: { normal: number; lit: number }, files: string[]) => {
    const P = pageIndex(page);
    doc = updatePageBlocks(doc, P, (now) => ({ record: { ...now.record, backdrop: under }, blocks: now.blocks }));
    const plan = planPictures(doc, ctx());
    const render = canvasRenderer(ART, theme, { picture: loadImage });
    const drawn: Record<string, number> = {};
    for (const job of plan.jobs) {
      if (job.pageIndex !== P) continue;
      if (job.upToDate && !files.some((f) => ownChanged.has(f))) continue;
      const rendered = await render(job);
      const answer = await putPicture(project.session, { id: job.replaceId, fileName: job.fileName, file: base64(rendered.png), width: rendered.width, height: rendered.height, rgba: base64(rendered.rgba) });
      project = answer.project;
      if (answer.id === undefined) throw new Error("no picture id");
      drawn[job.key] = answer.id;
      log.push(`picture ${answer.id} ${job.fileName} ${job.replaceId !== null ? "replaced" : "added"}`);
    }
    doc = applyPictureIds(doc, plan.jobs.filter((job) => job.pageIndex === P), drawn, ctx());
  };
  const PLATE = { ...art.defaultLook("tile", theme), label: "", labelLive: true, icon: undefined, variant: "plate" };

  // tempo: the BPM tile, one body: the stepper's top (caption, − the number +) over a plate as large as the tile,
  // the slider's room below. Lit: − and + pressed, as the lit sheet shows every piece pressed.
  const tempoUnder = async (fileName: string, lit: boolean) => {
    const { c } = canvasOf();
    art.drawBackdrop(c, theme, 480, 272);
    art.drawBlock(c, { kind: "tile", look: PLATE, theme, state: "normal", width: BPM_TILE.w, height: BPM_TILE.h }, BPM_TILE.x, BPM_TILE.y);
    c.save();
    c.beginPath();
    c.rect(BPM_TILE.x, BPM_TILE.y, BPM_TILE.w, BPM_CUT - BPM_TILE.y);
    c.clip();
    art.drawBlock(c, { ...bpmRequest, state: lit ? "pressed" : "normal" }, BPM_TILE.x, BPM_TILE.y);
    c.restore();
    return putOwn(fileName, c);
  };
  const TEMPO_UNDER = { normal: await tempoUnder("tempo_under.png", false), lit: await tempoUnder("tempo_under_lit.png", true) };
  await sheetsOver("tempo", TEMPO_UNDER, ["tempo_under.png", "tempo_under_lit.png"]);

  // device: the BRIGHTNESS tile, a stepper without − and + ("fixed"): its body and its caption.
  const deviceUnder = await (async () => {
    const { c } = canvasOf();
    art.drawBackdrop(c, theme, 480, 272);
    art.drawBlock(c, { kind: "stepper", look: BRIGHT_LOOK, theme, state: "normal", width: BRIGHT_TILE.w, height: BRIGHT_TILE.h }, BRIGHT_TILE.x, BRIGHT_TILE.y);
    return putOwn("device_under.png", c);
  })();
  await sheetsOver("device", { normal: deviceUnder, lit: deviceUnder }, ["device_under.png"]);

  // ---- the sliders' pictures ---------------------------------------------------------------------------------
  const sheetImage = async (page: string) => {
    const { c } = canvasOf();
    c.drawImage(await loadImage(sheetsOf(page).normal), 0, 0);
    return c;
  };
  const pixel = (d: Uint8ClampedArray, i: number) => (d[i] << 16) | (d[i + 1] << 8) | d[i + 2];
  /** The one colour of the sheet under a slider; throws if the piece of the tile under it is not one colour. */
  const groundOf = (s: Slider, sheet: CanvasRenderingContext2D) => {
    const d = sheet.getImageData(s.rect.x, s.rect.y, s.rect.w, s.rect.h).data;
    const first = pixel(d, 0);
    for (let i = 0; i < d.length; i += 4) {
      if (pixel(d, i) !== first) {
        const n = i / 4;
        throw new Error(`${s.page}.${s.name}: the tile under it is not one colour at ${s.rect.x + (n % s.rect.w)},${s.rect.y + Math.floor(n / s.rect.w)}`);
      }
    }
    return first;
  };
  /** A piece of a page, in the display's colours: quantised at its place on the page, as the sheets are. */
  const crop = (c: CanvasRenderingContext2D, r: Rect) => {
    const page = art.quantise565(c.getImageData(0, 0, 480, 272), true);
    const out = new ImageData(r.w, r.h);
    for (let y = 0; y < r.h; y++) out.data.set(page.data.subarray(((r.y + y) * 480 + r.x) * 4, ((r.y + y) * 480 + r.x + r.w) * 4), y * r.w * 4);
    return out;
  };
  const accent = art.parseColour(theme.accent ?? "#ff6a2b");
  const drawn: Record<string, { track: ImageData; lit: ImageData; ground: number }> = {};
  for (const s of SLIDERS) {
    const sheet = await sheetImage(s.page);
    const ground = groundOf(s, sheet);
    // The track: the art code's slider, its body exactly the slider's box.
    art.drawBlock(sheet, { kind: "slider", look: SLIDER_LOOK, theme, state: "normal", width: s.rect.w + 4, height: s.rect.h + 4, part: "track" }, s.rect.x - 2, s.rect.y - 2);
    const track = crop(sheet, s.rect);
    // The part passed: the track filled with the tone, as the art code fills it up to the knob.
    sheet.fillStyle = `rgb(${accent.join(",")})`;
    sheet.beginPath();
    sheet.roundRect(s.rect.x, s.rect.y + TRACK.y, s.rect.w, TRACK.h, TRACK.h / 2);
    sheet.fill();
    const lit = crop(sheet, s.rect);
    drawn[s.name + "@" + s.page] = { track, lit, ground };
  }
  // One knob for all five: every slider has the same height, track and ground (checked).
  const grounds = new Set(Object.values(drawn).map((d) => d.ground));
  if (grounds.size !== 1) throw new Error("the sliders lie on grounds of different colours: " + [...grounds].map((g) => g.toString(16)).join(", "));
  const knobImage = (() => {
    const first = drawn[SLIDERS[0].name + "@" + SLIDERS[0].page];
    const w = SLIDERS[0].rect.w;
    const mid = Math.floor(w / 2);
    const { canvas: litCanvas, c: lc } = canvasOf(w, H);
    lc.putImageData(first.lit, 0, 0);
    const { canvas: trackCanvas, c: tc } = canvasOf(w, H);
    tc.putImageData(first.track, 0, 0);
    const { c } = canvasOf(KNOB.w, H);
    // What lies round the knob wherever it stands: the body, the lit track at its left, the empty track at its right.
    c.drawImage(litCanvas, mid - KNOB.w / 2, 0, KNOB.w / 2, H, 0, 0, KNOB.w / 2, H);
    c.drawImage(trackCanvas, mid, 0, KNOB.w / 2, H, KNOB.w / 2, 0, KNOB.w / 2, H);
    // The art code's knob (part "thumb", radius 13 in a box of 34), centred on the track.
    const box = 2 * KNOB.r + 8;
    art.drawBlock(c, { kind: "slider", look: SLIDER_LOOK, theme, state: "normal", width: box, height: box, part: "thumb" }, KNOB.w / 2 - box / 2, TRACK.y + TRACK.h / 2 - box / 2);
    return art.quantise565(c.getImageData(0, 0, KNOB.w, H), true);
  })();
  const knob = await putImage("slider_knob.png", knobImage);
  const pictures: Record<string, { pic: number; pic1: number; pic2: number }> = {};
  for (const s of SLIDERS) {
    const d = drawn[s.name + "@" + s.page];
    const pic = await putImage(`${s.file}.png`, d.track);
    const pic1 = await putImage(`${s.file}_lit.png`, d.lit);
    values(s.page, s.name, { pic, pic1, pic2: knob, picc: 65535, picc1: 65535 });
    pictures[`${s.page}.${s.name}`] = { pic, pic1, pic2: knob };
  }

  // ---- ampParam (round 2): its background, the row sliders' pictures, the tabs' --------------------------------
  /** The page's ground in a box: what is there when nothing is drawn. */
  const ground = (c: CanvasRenderingContext2D, r: Rect) => {
    c.save();
    c.beginPath();
    c.rect(r.x, r.y, r.w, r.h);
    c.clip();
    art.drawBackdrop(c, theme, 480, 272);
    c.restore();
  };
  const AP_SHEETS = sheetsOf(AP);
  // The page's background (66, first drawn by pedal-1.3/amplifire.ts): its normal sheet without the rows, which hide.
  const ROW_PARTS = ["n%dA", "n%d", "n%dH", "v%dA", "v%d", "v%dH"].flatMap((p) => Array.from({ length: PARAM.rows }, (_, i) => p.replace("%d", String(i))));
  const apBg = await (async () => {
    const { c } = canvasOf();
    c.drawImage(await loadImage(AP_SHEETS.normal), 0, 0);
    for (const name of ROW_PARTS) ground(c, rectOf(component(AP, name)));
    return putOwn("ampparam_bg.png", c);
  })();
  if (doc.pages[pageIndex(AP)].components[0].attributes.find((a) => a.name === "pic")?.value !== apBg) throw new Error("ampParam's background is not picture " + apBg);
  // The row sliders: all five alike, on the ground between the two tiles of a row. Quantised without the dither
  // pattern, since one picture serves five places.
  const ROW_PIC = await (async () => {
    const sheet = await sheetImage(AP);
    const grounds = new Set(ROW_SLIDERS.map((s) => groundOf({ page: AP, name: s.name, rect: s.rect } as Slider, sheet)));
    if (grounds.size !== 1) throw new Error("the row sliders lie on grounds of different colours");
    const r = ROW_SLIDERS[0].rect;
    const { canvas: base, c: b } = canvasOf(r.w, r.h);
    b.drawImage(sheet.canvas, r.x, r.y, r.w, r.h, 0, 0, r.w, r.h);
    // The art code's track, its body exactly the slider's box.
    art.drawBlock(b, { kind: "slider", look: SLIDER_LOOK, theme, state: "normal", width: r.w + 4, height: r.h + 4, part: "track" }, -2, -2);
    const flat = (c: CanvasRenderingContext2D, w: number) => art.quantise565(c.getImageData(0, 0, w, r.h), false);
    /** The track filled: quiet on a row that is not selected, the tone on the selected one. */
    const passed = (colour: string) => {
      const { canvas, c } = canvasOf(r.w, r.h);
      c.drawImage(base, 0, 0);
      c.fillStyle = colour;
      c.beginPath();
      c.roundRect(0, ROW_TRACK.y, r.w, ROW_TRACK.h, ROW_TRACK.h / 2);
      c.fill();
      return { canvas, c };
    };
    const quiet = passed(theme.muted ?? "#a6978a");
    const lit = passed(theme.accent ?? "#ff6a2b");
    /** The knob over what lies round it wherever it stands: the track passed at its left, empty at its right. */
    const knob = (left: HTMLCanvasElement, tone: "neutral" | "accent") => {
      const { c } = canvasOf(ROW_KNOB.w, r.h);
      const mid = Math.floor(r.w / 2);
      c.drawImage(left, mid - ROW_KNOB.w / 2, 0, ROW_KNOB.w / 2, r.h, 0, 0, ROW_KNOB.w / 2, r.h);
      c.drawImage(base, mid, 0, ROW_KNOB.w / 2, r.h, ROW_KNOB.w / 2, 0, ROW_KNOB.w / 2, r.h);
      // The art code's knob (part "thumb": radius 11 in a box of 30): plain cream, or with a dot of the tone.
      const box = 2 * ROW_KNOB.r + 8;
      art.drawBlock(c, { kind: "slider", look: { ...SLIDER_LOOK, tone }, theme, state: "normal", width: box, height: box, part: "thumb" }, ROW_KNOB.w / 2 - box / 2, ROW_TRACK.y + ROW_TRACK.h / 2 - box / 2);
      return flat(c, ROW_KNOB.w);
    };
    return {
      track: await putImage("slider_row.png", flat(b, r.w)),
      passed: await putImage("slider_row_passed.png", flat(quiet.c, r.w)),
      passedLit: await putImage("slider_row_passed_lit.png", flat(lit.c, r.w)),
      knob: await putImage("slider_row_knob.png", knob(quiet.canvas, "neutral")),
      knobLit: await putImage("slider_row_knob_lit.png", knob(lit.canvas, "accent")),
    };
  })();
  for (const s of ROW_SLIDERS) values(AP, s.name, { pic: ROW_PIC.track, pic1: ROW_PIC.passed, pic2: ROW_PIC.knob, picc: 65535, picc1: 65535 });
  // The tabs: chips as the page's other firmware-lit toggles (MORE on message, the Looper view's tiles): dark in a
  // quiet frame; lit, an orange frame round a deep orange body, on which the cream text reads. "none": the header's
  // ground, for the slots a block with fewer modes leaves empty.
  const TAB_LOOK = { ...art.defaultLook("toggle", theme), label: "", labelLive: true, icon: undefined, variant: "outline", deep: true, tone: "accent" as const };
  const tabsPicture = async (fileName: string, state: "normal" | "on" | null) => {
    const { c } = canvasOf();
    c.drawImage(await loadImage(AP_SHEETS.normal), 0, 0);
    ground(c, TAB_STRIP);
    if (state)
      TAB_TEXTS.forEach((_, i) => {
        const r = tabRect(i);
        art.drawBlock(c, { kind: "toggle", look: TAB_LOOK, theme, state, width: r.w, height: r.h }, r.x, r.y);
      });
    return putOwn(fileName, c);
  };
  const TABS_PIC = { normal: await tabsPicture("ampparam_tabs.png", "normal"), lit: await tabsPicture("ampparam_tabs_lit.png", "on"), none: await tabsPicture("ampparam_tabs_none.png", null) };
  TAB_TEXTS.forEach((_, i) => values(AP, `t${i}`, { picc: TABS_PIC.normal }));
  values(AP, "pageT", { picc: AP_SHEETS.normal });

  // ---- what the engine thinks of the result ------------------------------------------------------------------
  const states: string[] = [];
  doc.pages.forEach((page, index) => {
    for (const s of checkPage(doc, index, ctx())) if (s.state !== "ok") states.push(`${page.name}.${s.name}: ${s.state} ${s.differences.map((d) => d.text).join("; ")}`);
  });

  // ---- screenshots -------------------------------------------------------------------------------------------
  const files: Record<string, string> = {};
  const images: PictureImages = new Map();
  for (const picture of project.pictures) {
    const bitmap = await loadImage(picture.id);
    const { canvas, c } = canvasOf(bitmap.width, bitmap.height);
    c.drawImage(bitmap, 0, 0);
    images.set(picture.id, canvas);
  }
  const store = fontStoreFor(project.session);
  for (const font of project.fonts) store.atlas(font);
  for (let i = 0; i < 200 && (store.busy || project.fonts.some((f) => !store.atlas(f))); i++) await new Promise((r) => setTimeout(r, 100));
  const fontProvider = (id: number) => {
    const font = project.fonts.find((f) => f.id === id);
    return font ? store.atlas(font) : undefined;
  };
  const shoot = (name: string, page: DisplayPage) => {
    const { canvas, c } = canvasOf();
    drawPage(c, page, 480, 272, images, project.fonts, { fontProvider, hints: false });
    files[name] = canvas.toDataURL("image/png").split(",")[1];
  };
  const PICS = /^(pic|picc)$/;
  const relit = (page: DisplayPage, from: number, to: number, only?: string[]): DisplayPage => ({
    ...page,
    components: page.components.map((comp, i) => {
      if (i === 0 || (only && !only.includes(componentName(comp)))) return comp;
      const v: Record<string, number> = {};
      for (const a of comp.attributes) if (PICS.test(a.name) && a.value === from) v[a.name] = to;
      return Object.keys(v).length ? withValues(comp, v) : comp;
    }),
  });
  const set = (page: DisplayPage, name: string, v: Record<string, number | string>): DisplayPage => ({
    ...page,
    components: page.components.map((comp, i) => (i > 0 && componentName(comp) === name ? withValues(comp, v) : comp)),
  });
  const texts = (page: DisplayPage, t: Record<string, string>): DisplayPage => Object.entries(t).reduce((p, [name, txt]) => set(p, name, { txt }), page);
  /** `vis NAME,0`. */
  const hidden = (page: DisplayPage, gone: string[]): DisplayPage => ({ ...page, components: page.components.filter((comp, i) => i === 0 || !gone.includes(componentName(comp))) });
  const pageOf = (name: string) => doc.pages[pageIndex(name)];

  // message: a CC message (its value on the slider) and a Delay (its time on the slider).
  {
    const M = sheetsOf("message");
    const NAM = ["namP", "namA", "namB"];
    let cc = texts(hidden(pageOf("message"), ["valT", "numS", "omni", "omniT", "loopsBtn", "loopsT", ...NAM]), {
      topF0: "B04 A M1",
      numL: "NUMBER",
      numT: "7",
      valL: "VALUE 100",
      chanL: "CHANNEL",
      chanT: "1",
    });
    cc = set(relit(cc, M.normal, M.lit, ["actS1", "mtypeS1"]), "valS", { minval: 0, maxval: 127, val: 100 });
    shoot("04-message-sliders.png", cc);
    let delay = texts(hidden(pageOf("message"), ["numT", "valS", "omni", "omniT", "loopsBtn", "loopsT", ...NAM]), {
      topF0: "B04 A M2",
      mtypeX: "DELAY",
      numL: "TIME 350ms",
      valL: "VALUE",
      valT: "-",
      chanL: "CHANNEL",
      chanT: "-",
    });
    delay = set(set(set(relit(delay, M.normal, M.lit, ["actS1", "mtypeX"]), "valT", { pco: MUTED }), "chanT", { pco: MUTED }), "numS", { minval: 1, maxval: 127, val: 35 });
    shoot("04-message-delay.png", delay);
  }
  // tempo and device: as designed, and lit.
  for (const [file, name] of [
    ["09-tempo", "tempo"],
    ["10-device", "device"],
  ] as [string, string][]) {
    const { normal, lit } = sheetsOf(name);
    shoot(`${file}.png`, pageOf(name));
    shoot(`${file}-lit.png`, relit(pageOf(name), normal, lit));
  }
  // ampParam: as designed, lit, as it loads; then blocks as the firmware fills them.
  {
    const P = sheetsOf(AP);
    const TABS = TAB_TEXTS.map((_, i) => `t${i}`);
    const SLIDERS_R = ROW_SLIDERS.map((s) => s.name);
    shoot("22-ampParam.png", pageOf(AP));
    shoot("22-ampParam-lit.png", relit(pageOf(AP), P.normal, P.lit));
    shoot("22-ampParam-loaded.png", texts(hidden(pageOf(AP), [...ROW_PARTS, ...SLIDERS_R, ...TABS]), { valT: "", pageT: "" }));
    type Row = { name: string; value: string; at?: number };
    type Shown = { block?: string; page?: string; tabs?: { texts: string[]; shown: number; inUse: number }; pageT?: string; rows: Row[]; selected: number; valT: string };
    /** The page as the firmware fills it: the header (tabs, or BLOCK and PAGE), the rows, the selected row, valT. */
    const filled = (s: Shown): DisplayPage => {
      const gone: string[] = [];
      let p = pageOf(AP);
      if (s.tabs) {
        const tabs = s.tabs;
        gone.push("topF0", "topF1");
        TABS.forEach((t, i) => {
          const txt = tabs.texts[i] ?? "";
          const wide = txt && txt.length > 8; // "MICROPITCH": din13 (see the tab table)
          p = set(p, t, {
            txt,
            picc: i >= tabs.texts.length ? TABS_PIC.none : i === tabs.shown ? TABS_PIC.lit : TABS_PIC.normal,
            pco: tabs.shown === 0 && i === tabs.inUse ? ORANGE : CREAM,
            font: wide ? fontId("din13") : FONT.dinc24,
          });
        });
      } else {
        gone.push(...TABS);
        p = texts(p, { topF0: s.block ?? "", topF1: s.page ?? "" });
      }
      p = set(p, "pageT", { txt: s.pageT ?? "" });
      ROW_SLIDERS.forEach((slider, i) => {
        const row = s.rows[i];
        if (!row) {
          gone.push(...[`n${i}A`, `n${i}`, `n${i}H`, `v${i}A`, `v${i}`, `v${i}H`, slider.name]);
          return;
        }
        p = texts(p, { [`n${i}`]: row.name, [`v${i}`]: row.value });
        if (row.at === undefined) gone.push(slider.name);
        else p = set(p, slider.name, i === s.selected ? { val: row.at, pic1: ROW_PIC.passedLit, pic2: ROW_PIC.knobLit } : { val: row.at });
      });
      p = relit(p, P.normal, P.lit, [`n${s.selected}A`, `n${s.selected}`, `v${s.selected}A`, `v${s.selected}`]);
      p = set(p, "valT", { txt: s.valT });
      return hidden(p, gone);
    };
    const AMP = ["COMMON", "NAM", "PLEXI 50", "SUPER 40", "AC30 TB"];
    // The Amp on its Plexi's tab (the mode in use), Bright (volume) selected. Names are the schema's short names.
    const plexiRows: Row[] = [
      { name: "Input", value: "Bright Hi" },
      { name: "Bright", value: "6.5", at: 650 },
      { name: "Normal", value: "4.0", at: 400 },
      { name: "Bass", value: "4.0", at: 400 },
      { name: "Middle", value: "6.5", at: 650 },
    ];
    shoot("22-ampParam-amp.png", filled({ tabs: { texts: AMP, shown: 2, inUse: 2 }, pageT: "1/2", rows: plexiRows, selected: 1, valT: "6.5" }));
    // COMMON: the mode in use (PLEXI 50) in orange.
    shoot(
      "22-ampParam-common.png",
      filled({
        tabs: { texts: AMP, shown: 0, inUse: 2 },
        pageT: "1/1",
        rows: [
          { name: "On", value: "ON" },
          { name: "Input trim", value: "-2.0 dB", at: 450 },
          { name: "Master", value: "5.0", at: 500 },
        ],
        selected: 1,
        valT: "-2.0 dB",
      })
    );
    // The wah: four tabs, its Touch mode's controls.
    shoot(
      "22-ampParam-wah.png",
      filled({
        tabs: { texts: ["COMMON", "PEDAL", "TOUCH", "LFO"], shown: 2, inUse: 2 },
        pageT: "1/1",
        rows: [
          { name: "Sensitivity", value: "24.0 dB", at: 500 },
          { name: "Range", value: "100 %", at: 1000 },
          { name: "Decay", value: "150 ms", at: 141 },
        ],
        selected: 0,
        valT: "24.0 dB",
      })
    );
    // The doubler: three tabs (the two slots left blank), MICROPITCH in din13.
    shoot(
      "22-ampParam-doubler.png",
      filled({
        tabs: { texts: ["COMMON", "DOUBLER", "MICROPITCH"], shown: 1, inUse: 1 },
        pageT: "1/2",
        rows: [
          { name: "Doubles", value: "Two" },
          { name: "Offset", value: "25 ms", at: 150 },
          { name: "2nd offset", value: "35 %", at: 292 },
          { name: "Looseness", value: "50 %", at: 500 },
          { name: "Mod rate", value: "0.50 Hz", at: 500 },
        ],
        selected: 1,
        valT: "25 ms",
      })
    );
    // A block without tabs: the compressor, BLOCK and PAGE in the header.
    shoot(
      "22-ampParam-comp.png",
      filled({
        block: "COMPRESSOR",
        page: "1/3",
        rows: [
          { name: "On", value: "ON" },
          { name: "Type", value: "VCA" },
          { name: "Sensitivity", value: "50 %", at: 500 },
          { name: "Threshold", value: "-24.5 dB", at: 592 },
          { name: "Ratio", value: "4.0:1", at: 158 },
        ],
        selected: 3,
        valT: "-24.5 dB",
      })
    );
    // An enumeration row selected (the drive's Model): its value is text, valT shows it (a touch opens ampList).
    shoot(
      "22-ampParam-demo.png",
      filled({
        block: "DRIVE",
        page: "1/2",
        rows: [
          { name: "On", value: "ON" },
          { name: "Model", value: "TubeScreamer" },
          { name: "Oversampling", value: "Auto" },
          { name: "Level", value: "-3.0 dB", at: 792 },
          { name: "  Drive", value: "6.5", at: 650 },
        ],
        selected: 1,
        valT: "TubeScreamer",
      })
    );
    // Picking value A for a NAM message on the Amp's Plexi tab: only the picked parameter's slider; the pick in pageT.
    shoot(
      "22-ampParam-pick.png",
      filled({
        tabs: { texts: AMP, shown: 2, inUse: 2 },
        pageT: "VALUE A\r\n1/2",
        rows: plexiRows.map((row, i) => (i === 1 ? row : { ...row, at: undefined })),
        selected: 1,
        valT: "6.5",
      })
    );
    // A row slider at its two ends and on the way, unselected and selected (for looking at).
    for (const f of [0, 0.02, 0.5, 0.98, 1]) {
      const rows = plexiRows.map((row) => ({ ...row, at: row.at === undefined ? undefined : Math.round(f * 1000) }));
      shoot(`check-ampParam-rows-${String(Math.round(f * 100)).padStart(3, "0")}.png`, filled({ tabs: { texts: AMP, shown: 2, inUse: 2 }, pageT: "1/2", rows, selected: 1, valT: "6.5" }));
    }
  }
  // Every slider at its two ends and on the way (for looking at; not for display/screens).
  for (const s of SLIDERS) {
    for (const f of [0, 0.02, 0.5, 0.98, 1]) {
      const v = Math.round(s.min + f * (s.max - s.min));
      shoot(`check-${s.page}-${s.name}-${String(Math.round(f * 100)).padStart(3, "0")}.png`, set(pageOf(s.page), s.name, { val: v }));
    }
  }

  // ---- save ---------------------------------------------------------------------------------------------------
  let saved: string | undefined;
  let idChanges: unknown = null;
  let warnings: unknown = null;
  if (args.save !== false) {
    const answer = await saveProject(project.session, pagesToSave(doc, catalog), doc.program, doc.macros);
    saved = answer.project.session;
    idChanges = answer.idChanges ?? [];
    warnings = answer.warnings ?? [];
    const after = docOf(answer.project);
    const ctx2 = blockContext(answer.project, catalog, after);
    after.pages.forEach((page, index) => {
      for (const s of checkPage(after, index, ctx2)) if (s.state !== "ok") states.push(`after save: ${page.name}.${s.name}: ${s.state} ${s.differences.map((d) => d.text).join("; ")}`);
    });
    log.push(...answer.changes.slice(0, 120));
  }
  return {
    session: saved,
    files,
    log,
    states,
    idChanges,
    warnings,
    knob,
    pictures,
    under: { tempo: TEMPO_UNDER, device: deviceUnder },
    sheets: { message: sheetsOf("message"), tempo: sheetsOf("tempo"), device: sheetsOf("device"), ampParam: sheetsOf("ampParam") },
    ampParam: { background: apBg, rowSliders: ROW_PIC, tabs: TABS_PIC },
    rects: Object.fromEntries(
      ["bpm", "bpmM", "bpmP", "bpmT", "bpmS"]
        .map((n) => [`tempo.${n}`, rectOf(component("tempo", n))])
        .concat(["bright", "brightM", "brightP", "brightT", "brightS"].map((n) => [`device.${n}`, rectOf(component("device", n))]))
        .concat(["n0A", "n0", "n0H", "s0", "v0A", "v0", "v0H", "n4H", "v4H", "upB", "pageT", "downB", "valS", "t0", "t1", "t2", "t3", "t4"].map((n) => [`ampParam.${n}`, rectOf(component(AP, n))]))
    ),
    pictureList: project.pictures.filter((p) => p.id >= 70).map((p) => `${p.id} ${p.fileName}`),
  };
};
