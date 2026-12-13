// Total Control 1.3: the AmpliFIRE pages. Editing the AmpliFIRE (amplifire-nam firmware, on Total Control's
// USB host port) from Total Control's own display. Made with the pane's block engine and the real art code in
// headless Chrome; run through driver.mjs, as the scripts of pedal-1.2:
//
//   HMI_SERVER=http://127.0.0.1:8591 HTTP_PORT=5291 node driver.mjs amplifire.ts IN.HMI OUT_DIR ['{"save":false}']
//
// It can be run again on its own result: every step says what a page should hold. No existing page, component,
// picture or font changes its id; the new pages, components and pictures are appended.
//
// What it makes:
// - page 21 `amp`: the AmpliFIRE as a whole. The header says whether one is connected and its firmware; the
//   preset row loads (- and +, or the number: the list), names (the keyboard, 12 characters) and stores the
//   pedal's presets; the signal chain is sixteen slots, each a toggle (the block on or off) and a chevron (its
//   parameters). Nothing of the preset row and the chain shows until the firmware shows it: as it loads the
//   page says "NO NAMPLIFIRE", which is also what a firmware without the link leaves on it.
// - page 22 `ampParam`: the parameters of one block, five rows at a time, and under them the selected one's
//   value with fine (- +) and large (<< >>) steps. A touch on the value opens the list for a choice.
// - page 23 `ampList`: a list to choose from, eight at a time with 16 characters each (the pick page holds 8):
//   the pedal's presets (to load, or to store into), an enumeration's values, the cabinets and the amp models
//   stored in the pedal.
// - menu: NAMplifire (`mAmp`, id 11; "AmpliFIRE" until 2026-12-13), as the eighth tile; MIDI, TEMPO and DEVICE are 120 wide, as the tiles above.
// - pictures of its own: each new page's background without the parts the firmware hides and shows
//   (`amp_bg.png`, `ampparam_bg.png`, `amplist_bg.png`).
import { DisplayComponent, DisplayPage, DisplayProject, getCatalog, getProjectFile, openProject, pictureUrl, putPicture, saveProject } from "@pane/api";
import { Doc, docOf, newComponent, newPage, pagesToSave, renamedPage, withComponents } from "@pane/document";
import { componentName, rectOf, TYPE, withValues } from "@pane/model";
import { addBlock, assertIdsStable, BlockSpec, checkPage, findBlock, moveBlock, readPageBlocks, updateBlock } from "@pane/blocks";
import { blockContext, materialiseOnServer } from "@pane/blocks/browser";
import * as art from "@pane/blocks/art";
import { fontStoreFor } from "@pane/fonts/fontStore";
import { drawPage, PictureImages } from "@pane/render";

declare global {
  interface Window {
    run: (session: string, args: { save?: boolean }) => Promise<unknown>;
  }
}

type Rect = { x: number; y: number; w: number; h: number };
type Spec = Omit<BlockSpec, "art" | "parts"> & Partial<Pick<BlockSpec, "art" | "parts">>;
type RGB = [number, number, number];

const base64 = (bytes: Uint8Array | Uint8ClampedArray) => {
  let text = "";
  for (let i = 0; i < bytes.length; i += 0x8000) text += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
  return btoa(text);
};

// ---- the layouts -------------------------------------------------------------------------------------------
const ROW = { y: 52, h: 48 }; // the row under the header, as on pick and preset
// amp: the chain, four rows of four slots under the preset row. A slot is the block's toggle and its chevron.
const CHAIN = { y: 104, rowH: 42, slotW: 120, chevronW: 32, slots: 16, cols: 4 };
// ampParam: five rows of name and value, the arrows that page them at the right, the steps at the bottom.
const PARAM = { y: 52, rowH: 34, rows: 5, nameW: 240, valueW: 184, arrowsW: 56, stepY: 222, stepH: 50, stepW: 64 };
// ampList: eight items, two columns of four.
const LIST = { y: 104, rowH: 42, colW: 240, count: 8 };
// menu: the bottom row as four tiles of 120, as the top row.
const MENU_ROW2 = { y: 162, h: 110, w: 120 };

const SAMPLE_CHAIN = ["GATE", "WAH", "COMP", "CHORUS", "FLANGER", "DRIVE", "PRE-EQ", "NAM", "CABINET", "POST-EQ", "TRI", "DELAY", "REVERB", "OUTPUT", "EXP", "MORE"];

window.run = async (session: string, args) => {
  let project: DisplayProject = await openProject("TotalControl.HMI", await getProjectFile(session));
  const got = await getCatalog(project.session, { canCompile: true, canUpload: false, structural: true } as never);
  if (!got) throw new Error("no catalog");
  const catalog = got.catalog;
  const log: string[] = [];

  const fontId = (name: string) => {
    const font = project.fonts.find((f) => f.name === name);
    if (!font) throw new Error("the project has no font " + name);
    return font.id;
  };
  const FONT = { din20: fontId("din20"), din24: fontId("din24"), din28: fontId("din28"), din32: fontId("din32") };

  const before = docOf(project);
  let doc: Doc = before;
  const ctx = () => blockContext(project, catalog, doc);
  const hasPage = (name: string) => doc.pages.some((p) => p.name === name);
  const pageIndex = (name: string) => {
    const i = doc.pages.findIndex((p) => p.name === name);
    if (i < 0) throw new Error("no page " + name);
    return i;
  };

  // ---- helpers (as in pedal-1.2/views.ts) ------------------------------------------------------------------
  /** The block as described, at this place: added if the page lacks it, else brought in line. */
  const ensure = (page: string, spec: Spec, rect: Rect) => {
    const P = pageIndex(page);
    if (!findBlock(doc.pages[P], spec.name)) {
      doc = addBlock(doc, P, { art: "sheet", parts: {}, ...spec } as BlockSpec, rect, ctx(), {});
      return;
    }
    doc = updateBlock(doc, P, spec.name, (old) => ({ ...old, ...spec, art: old.art, parts: old.parts }) as BlockSpec, ctx(), {});
    doc = moveBlock(doc, P, spec.name, rect, ctx());
  };
  const update = (page: string, name: string, change: (spec: BlockSpec) => BlockSpec) => {
    doc = updateBlock(doc, pageIndex(page), name, change, ctx());
  };
  const move = (page: string, name: string, rect: Rect) => {
    doc = moveBlock(doc, pageIndex(page), name, rect, ctx());
  };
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
  /** The line at the end of the code, once. */
  const withLine = (line: string) => (old: string) =>
    old.split("\n").some((l) => l.trim() === line) ? old : old.trim() === "" ? line : old.replace(/\n+$/, "") + "\n" + line;
  /** The lines at the end of the code, each once, in this order. */
  const withLines = (...wanted: string[]) => (old: string) => {
    const kept = old.split("\n").filter((l) => !wanted.includes(l.trim()));
    return [...kept, ...wanted].join("\n").replace(/^\n+/, "");
  };
  const addPage = (name: string) => {
    if (hasPage(name)) return;
    doc = { ...doc, pages: [...doc.pages, renamedPage(newPage(doc, catalog, "blank"), name)] };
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
  const range = (n: number) => Array.from({ length: n }, (_, i) => i);
  const names = (pattern: string, n: number) => range(n).map((i) => pattern.replace("%d", String(i)));
  /** A tile whose live label is not in its middle is three components: art (A), the text, the touch (H). */
  const triples = (pattern: string, n: number) => range(n).flatMap((i) => ["A", "", "H"].map((end) => pattern.replace("%d", String(i)) + end));
  /** A plain text of the page's own (not a block): appended once, then kept as described. */
  const plainText = (page: string, name: string, rect: Rect, v: Record<string, number | string>) => {
    if (!exists(page, name)) editPage(page, (p) => withComponents(p, [...p.components, newComponent(entry(TYPE.TEXT), name, rect)]));
    if (component(page, name).type !== TYPE.TEXT) throw new Error(`${page}.${name} is not a text`);
    values(page, name, { ...rect, sta: 0, style: 0, isbr: 0, sendkey: 0, ...v });
  };
  /**
   * The page's header, as on the other setup pages: back (1), the title card (2), home (3), then the card's
   * live fields (4, 5). The header is made first without its fields, so that they come after home.
   */
  const chrome = (page: string, title: string, fields: string[], fieldLength: number, back: "none" | "release", backTo?: string) => {
    ensure(page, { name: "back", kind: "button", look: { icon: "left", label: "", variant: "tonal" }, report: back }, { x: 0, y: 0, w: 56, h: 48 });
    if (!findBlock(doc.pages[pageIndex(page)], "top")) ensure(page, { name: "top", kind: "header", look: { label: title, options: [], textSize: 20, variant: "card" } }, { x: 56, y: 0, w: 368, h: 48 });
    ensure(page, { name: "home", kind: "button", look: { icon: "home", label: "", variant: "tonal" }, report: "none" }, { x: 424, y: 0, w: 56, h: 48 });
    update(page, "top", (s) => ({ ...s, font: FONT.din20, textLength: fieldLength, look: { ...s.look, label: title, labelLive: false, options: fields, textSize: 20, variant: "card" } }));
    if (backTo) code(page, "back", "codesup", withLine(`page ${backTo}`));
    code(page, "home", "codesup", withLine("page sys1"));
  };
  const minus = (name: string): Spec => ({ name, kind: "button", look: { icon: "minus", label: "", variant: "tonal" }, report: "both" });
  const plus = (name: string): Spec => ({ name, kind: "button", look: { icon: "plus", label: "", variant: "tonal" }, report: "both" });

  // ======================= page 21 amp: the AmpliFIRE ===========================================================
  addPage("amp");
  chrome("amp", "NAMplifire", ["State", "Firmware"], 14, "none", "menu");
  // The preset row: - , the number (a touch opens the list), + , the name (the keyboard), STORE.
  ensure("amp", { ...minus("presetM"), report: "release" }, { x: 0, y: ROW.y, w: 48, h: ROW.h });
  ensure("amp", { name: "presetT", kind: "tile", look: { label: "012", labelLive: true }, firmware: ["label"], report: "release", font: FONT.din28, textLength: 4 }, { x: 48, y: ROW.y, w: 72, h: ROW.h });
  ensure("amp", { ...plus("presetP"), report: "release" }, { x: 120, y: ROW.y, w: 48, h: ROW.h });
  ensure("amp", { name: "pname", kind: "field", look: { caption: "Preset name", label: "CLEAN TONE" }, textLength: 12, font: FONT.din24 }, { x: 168, y: ROW.y, w: 208, h: ROW.h });
  ensure("amp", { name: "store", kind: "button", look: { icon: "save", label: "Store", tone: "accent", variant: "filled" }, report: "release" }, { x: 376, y: ROW.y, w: 104, h: ROW.h });
  // The chain: the toggles first, then the chevrons (ids in reading order within each).
  ensure(
    "amp",
    {
      name: "bk%d",
      kind: "toggle",
      look: { label: "BLOCK", labelLive: true, variant: "outline", deep: true, join: "right" },
      stateBy: "firmware",
      firmware: ["state", "label"],
      report: "release",
      font: FONT.din20,
      textLength: 8,
      repeat: { count: CHAIN.slots, cols: CHAIN.cols, gapX: CHAIN.chevronW, gapY: 0, texts: SAMPLE_CHAIN },
    },
    { x: 0, y: CHAIN.y, w: CHAIN.slotW - CHAIN.chevronW, h: CHAIN.rowH }
  );
  ensure(
    "amp",
    {
      name: "bc%d",
      kind: "button",
      look: { icon: "chevronRight", label: "", variant: "tonal", join: "left" },
      report: "release",
      repeat: { count: CHAIN.slots, cols: CHAIN.cols, gapX: CHAIN.slotW - CHAIN.chevronW, gapY: 0 },
    },
    { x: CHAIN.slotW - CHAIN.chevronW, y: CHAIN.y, w: CHAIN.chevronW, h: CHAIN.rowH }
  );
  // A hotspot over the name field's whole tile opens the keyboard, as on the other pages (`pnameK`).
  const fieldHotspot = (page: string, name: string) => {
    const box = rectOf(component(page, name + "A"));
    const tile = { x: box.x + 1, y: box.y + 1, w: box.w - 2, h: box.h - 2 };
    const hot = name + "K";
    if (!exists(page, hot)) editPage(page, (p) => withComponents(p, [...p.components, newComponent(entry(TYPE.HOTSPOT), hot, tile)]));
    if (component(page, hot).type !== TYPE.HOTSPOT) throw new Error(`${page}.${hot} is not a hotspot`);
    values(page, hot, { ...tile, sendkey: 0 });
    code(page, hot, "codesdown", () => `click ${name},1`);
    code(page, hot, "codesup", () => `click ${name},0`);
  };
  fieldHotspot("amp", "pname");
  // What shows while there is nothing to edit: two lines in the middle of the chain's place.
  const CREAM = 63322;
  const MUTED = 42161;
  plainText("amp", "msgT", { x: 0, y: 140, w: 480, h: 44 }, { font: FONT.din32, pco: CREAM, xcen: 1, ycen: 1, txt: "NO NAMPLIFIRE", txt_maxl: 24 });
  plainText("amp", "msgD", { x: 0, y: 184, w: 480, h: 32 }, { font: FONT.din20, pco: MUTED, xcen: 1, ycen: 1, txt: "Plug its USB cable into Total Control", txt_maxl: 48 });
  const AMP_HIDDEN = ["presetM", "presetT", "presetP", "pnameA", "pname", "pnameK", "store", ...names("bk%d", 16), ...names("bc%d", 16)];
  pageCode("amp", "codesload", withLines(...AMP_HIDDEN.map((n) => `vis ${n},0`)));
  pageCode("amp", "codesloadend", () => "sendme");
  expectIds("amp", { back: 1, top: 2, home: 3, topF0: 4, topF1: 5, presetM: 6, presetT: 7, presetP: 8, pnameA: 9, pname: 10, store: 11, bk0: 12, bk15: 27, bc0: 28, bc15: 43, pnameK: 44, msgT: 45, msgD: 46 });

  // ======================= page 22 ampParam: one block's parameters ===============================================
  addPage("ampParam");
  chrome("ampParam", "Edit", ["Block", "Page"], 14, "none", "amp");
  ensure(
    "ampParam",
    {
      name: "n%d",
      kind: "tile",
      look: { label: "Threshold", labelLive: true, align: "left", join: "right" },
      firmware: ["state", "label"],
      report: "release",
      font: FONT.din20,
      textLength: 16,
      repeat: { count: PARAM.rows, cols: 1, gapX: 0, gapY: 0, texts: ["On", "Type", "Threshold", "Ratio", "Attack"] },
    },
    // One pixel in from the screen's edge: its touch area is a pixel larger all round.
    { x: 1, y: PARAM.y, w: PARAM.nameW - 1, h: PARAM.rowH }
  );
  ensure(
    "ampParam",
    {
      name: "v%d",
      kind: "tile",
      look: { label: "-24.5 dB", labelLive: true, align: "right", join: "left" },
      firmware: ["state", "label"],
      report: "release",
      font: FONT.din20,
      textLength: 14,
      repeat: { count: PARAM.rows, cols: 1, gapX: 0, gapY: 0, texts: ["ON", "VCA", "-24.5 dB", "4.0:1", "10.0 ms"] },
    },
    { x: PARAM.nameW, y: PARAM.y, w: PARAM.valueW, h: PARAM.rowH }
  );
  const arrowsH = (PARAM.rows * PARAM.rowH) / 2;
  ensure("ampParam", { name: "upB", kind: "button", look: { icon: "chevronUp", label: "", variant: "tonal" }, report: "release" }, { x: 480 - PARAM.arrowsW, y: PARAM.y, w: PARAM.arrowsW, h: arrowsH });
  ensure("ampParam", { name: "downB", kind: "button", look: { icon: "chevronDown", label: "", variant: "tonal" }, report: "release" }, { x: 480 - PARAM.arrowsW, y: PARAM.y + arrowsH, w: PARAM.arrowsW, h: arrowsH });
  const stepRect = (x: number, w = PARAM.stepW) => ({ x, y: PARAM.stepY, w, h: PARAM.stepH });
  ensure("ampParam", { name: "bigM", kind: "button", look: { label: "<<", variant: "tonal", textSize: 22 }, report: "both" }, stepRect(0));
  ensure("ampParam", minus("fineM"), stepRect(PARAM.stepW));
  ensure(
    "ampParam",
    { name: "valT", kind: "tile", look: { label: "-24.5 dB", labelLive: true, tone: "accent", ink: "tone" }, firmware: ["label"], report: "release", font: FONT.din32, textLength: 16 },
    stepRect(2 * PARAM.stepW, 480 - 4 * PARAM.stepW)
  );
  ensure("ampParam", plus("fineP"), stepRect(480 - 2 * PARAM.stepW));
  ensure("ampParam", { name: "bigP", kind: "button", look: { label: ">>", variant: "tonal", textSize: 22 }, report: "both" }, stepRect(480 - PARAM.stepW));
  const PARAM_HIDDEN = [...triples("n%d", PARAM.rows), ...triples("v%d", PARAM.rows)];
  pageCode("ampParam", "codesload", withLines(...PARAM_HIDDEN.map((n) => `vis ${n},0`), 'valT.txt=""'));
  pageCode("ampParam", "codesloadend", () => "sendme");
  expectIds("ampParam", { back: 1, top: 2, home: 3, topF0: 4, topF1: 5, n0A: 6, n0: 7, n0H: 8, n4H: 20, v0A: 21, v0: 22, v0H: 23, v4H: 35, upB: 36, downB: 37, bigM: 38, fineM: 39, valT: 40, fineP: 41, bigP: 42 });

  // ======================= page 23 ampList: choose one ============================================================
  addPage("ampList");
  // Back only reports: the firmware knows where the list was opened from.
  chrome("ampList", "Choose", ["For"], 14, "release");
  ensure("ampList", minus("pageM"), { x: 0, y: ROW.y, w: 56, h: ROW.h });
  ensure("ampList", plus("pageP"), { x: 424, y: ROW.y, w: 56, h: ROW.h });
  ensure("ampList", { name: "pageT", kind: "tile", look: { label: "001-008", labelLive: true }, firmware: ["label"], report: "none", font: FONT.din28, textLength: 16 }, { x: 56, y: ROW.y, w: 368, h: ROW.h });
  ensure(
    "ampList",
    {
      name: "i%d",
      kind: "tile",
      look: { label: "000 PRESET", labelLive: true, align: "left" },
      firmware: ["state", "label"],
      report: "release",
      font: FONT.din24,
      textLength: 16,
      repeat: { count: LIST.count, cols: 2, gapX: 0, gapY: 1, texts: ["000 CLEAN TONE", "001 CRUNCH", "002 LEAD BOOST", "003 AMBIENT", "004 FUNK", "005 BLUES", "006 METAL", "007 -"] },
    },
    // One pixel in from the screen's left and bottom edges: the touch areas are a pixel larger all round.
    { x: 1, y: LIST.y, w: LIST.colW - 1, h: LIST.rowH - 1 }
  );
  const LIST_HIDDEN = triples("i%d", LIST.count);
  pageCode("ampList", "codesload", withLines(...LIST_HIDDEN.map((n) => `vis ${n},0`), 'pageT.txt=""'));
  pageCode("ampList", "codesloadend", () => "sendme");
  expectIds("ampList", { back: 1, top: 2, home: 3, topF0: 4, pageM: 5, pageP: 6, pageT: 7, i0A: 8, i0: 9, i0H: 10, i7H: 31 });

  // ======================= menu: AMPLIFIRE, the eighth tile =========================================================
  const menuRow2 = (name: string, i: number) => move("menu", name, { x: i * MENU_ROW2.w, y: MENU_ROW2.y, w: MENU_ROW2.w, h: MENU_ROW2.h });
  menuRow2("mMidi", 0);
  menuRow2("mTempo", 1);
  menuRow2("mDevice", 2);
  ensure("menu", { name: "mAmp", kind: "button", look: { icon: "mixer", label: "NAMplifire" }, report: "none" }, { x: 3 * MENU_ROW2.w, y: MENU_ROW2.y, w: MENU_ROW2.w, h: MENU_ROW2.h });
  code("menu", "mAmp", "codesup", withLine("page amp"));
  expectIds("menu", { back: 1, top: 2, home: 3, mPresets: 4, mRack: 5, mLoops: 6, mMidi: 7, mTempo: 8, mDevice: 9, mFlow: 10, mAmp: 11 });

  assertIdsStable(before, doc, {});
  const order = doc.pages.map((p) => p.name).join(" ");
  if (!order.endsWith("perfUser assign flow amp ampParam ampList")) throw new Error("page order: " + order);
  if (pageIndex("flow") !== 20 || pageIndex("amp") !== 21 || pageIndex("ampParam") !== 22 || pageIndex("ampList") !== 23) throw new Error("page ids: " + order);
  // Nothing leaves the screen.
  for (const page of ["amp", "ampParam", "ampList", "menu"]) {
    for (const comp of doc.pages[pageIndex(page)].components.slice(1)) {
      const r = rectOf(comp);
      if (r.x < 0 || r.y < 0 || r.x + r.w > 480 || r.y + r.h > 272) throw new Error(`${page}.${componentName(comp)} leaves the screen: ${JSON.stringify(r)}`);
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

  // ---- the backgrounds without the hideable parts ----------------------------------------------------------------
  const loadImage = async (id: number) => createImageBitmap(await (await fetch(pictureUrl(project, id))).blob());
  const canvasOf = (w = 480, h = 272) => {
    const canvas = document.createElement("canvas");
    canvas.width = w;
    canvas.height = h;
    const c = canvas.getContext("2d", { willReadFrequently: true });
    if (!c) throw new Error("no canvas");
    return { canvas, c };
  };
  /** Puts a picture under its file name; nothing is sent when the project holds these pixels already. */
  const putOwn = async (fileName: string, c: CanvasRenderingContext2D) => {
    const image = art.quantise565(c.getImageData(0, 0, 480, 272), true);
    const existing = project.pictures.find((p) => p.fileName === fileName);
    if (existing) {
      const { c: old } = canvasOf();
      old.drawImage(await loadImage(existing.id), 0, 0);
      const now = old.getImageData(0, 0, 480, 272).data;
      if (now.length === image.data.length && now.every((v, i) => v === image.data[i])) return existing.id;
    }
    const png = await art.encodePng(image);
    const answer = await putPicture(project.session, { id: existing ? existing.id : null, fileName, file: base64(png), width: 480, height: 272, rgba: base64(image.data) });
    project = answer.project;
    if (answer.id === undefined) throw new Error("no picture id");
    log.push(`picture ${answer.id} ${fileName} ${existing ? "replaced" : "added"}`);
    return answer.id;
  };
  const theme = ctx().theme;
  /** The page's ground in a box: what is there when nothing is drawn. */
  const ground = (c: CanvasRenderingContext2D, r: Rect) => {
    c.save();
    c.beginPath();
    c.rect(r.x, r.y, r.w, r.h);
    c.clip();
    art.drawBackdrop(c, theme, 480, 272);
    c.restore();
  };
  const backgroundWithout = async (page: string, fileName: string, hidden: string[]) => {
    const { c } = canvasOf();
    c.drawImage(await loadImage(sheetsOf(page).normal), 0, 0);
    for (const name of hidden) ground(c, rectOf(component(page, name)));
    const id = await putOwn(fileName, c);
    editPage(page, (p) => ({ ...p, components: p.components.map((comp, i) => (i === 0 ? withValues(comp, { sta: 2, pic: id }) : comp)) }));
    return id;
  };
  const PIC = {
    ampBg: await backgroundWithout("amp", "amp_bg.png", AMP_HIDDEN),
    ampParamBg: await backgroundWithout("ampParam", "ampparam_bg.png", PARAM_HIDDEN),
    ampListBg: await backgroundWithout("ampList", "amplist_bg.png", LIST_HIDDEN),
  };
  // The two lines of amp show the background: under them is the ground of the chain's place.
  for (const name of ["msgT", "msgD"]) values("amp", name, { picc: PIC.ampBg });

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
  for (let i = 0; i < 100 && (store.busy || project.fonts.some((f) => !store.atlas(f))); i++) await new Promise((r) => setTimeout(r, 100));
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
  const texts = (page: DisplayPage, t: Record<string, string>): DisplayPage => ({
    ...page,
    components: page.components.map((comp, i) => (i > 0 && componentName(comp) in t ? withValues(comp, { txt: t[componentName(comp)] }) : comp)),
  });
  /** `vis NAME,0`. */
  const hidden = (page: DisplayPage, gone: string[]): DisplayPage => ({ ...page, components: page.components.filter((comp, i) => i === 0 || !gone.includes(componentName(comp))) });
  const pageOf = (name: string) => doc.pages[pageIndex(name)];

  for (const [file, name] of [
    ["01-menu", "menu"],
    ["21-amp", "amp"],
    ["22-ampParam", "ampParam"],
    ["23-ampList", "ampList"],
  ] as [string, string][]) {
    const { normal, lit } = sheetsOf(name);
    shoot(`${file}.png`, pageOf(name));
    shoot(`${file}-lit.png`, relit(pageOf(name), normal, lit));
  }
  // amp as it loads (and as a firmware without the link leaves it), and with a pedal: blocks on and off.
  {
    const A = sheetsOf("amp");
    shoot("21-amp-loaded.png", hidden(pageOf("amp"), AMP_HIDDEN));
    const chain = ["GATE", "WAH", "COMP", "CHORUS", "FLANGER", "DRIVE", "PRE-EQ", "NAM", "CABINET", "POST-EQ", "TRI", "DELAY", "REVERB", "OUTPUT", "EXP", "INPUT"];
    let a = texts(hidden(pageOf("amp"), ["msgT", "msgD"]), {
      topF0: "READY",
      topF1: "0.1.0",
      presetT: "012",
      pname: "LEAD BOOST",
      ...Object.fromEntries(chain.map((t, i) => [`bk${i}`, t])),
    });
    a = relit(a, A.normal, A.lit, ["bk0", "bk2", "bk5", "bk7", "bk8", "bk11", "bk12"]);
    shoot("21-amp-demo.png", a);
    shoot("21-amp-stock.png", texts(hidden(pageOf("amp"), AMP_HIDDEN), { topF0: "ATOMIC FW", topF1: "6.2.0", msgT: "ATOMIC FIRMWARE", msgD: "Only the NAM firmware can be edited here" }));
  }
  {
    const P = sheetsOf("ampParam");
    let p = texts(pageOf("ampParam"), {
      topF0: "DRIVE",
      topF1: "1/2",
      n0: "On",
      n1: "Model",
      n2: "Oversampling",
      n3: "Level",
      n4: "  Drive",
      v0: "ON",
      v1: "TubeScreamer",
      v2: "Auto",
      v3: "-3.0 dB",
      v4: "6.5",
      valT: "TubeScreamer",
    });
    p = relit(p, P.normal, P.lit, ["n1A", "n1", "v1A", "v1"]);
    shoot("22-ampParam-demo.png", p);
    shoot("22-ampParam-loaded.png", texts(hidden(pageOf("ampParam"), PARAM_HIDDEN), { valT: "" }));
  }
  {
    const L = sheetsOf("ampList");
    let l = texts(pageOf("ampList"), {
      topF0: "CABINET",
      pageT: "01-08 OF 64",
      i0: "01 PLEXI 4X12",
      i1: "02 GREENBACK",
      i2: "03 VINTAGE 30",
      i3: "04 OPEN 1X12",
      i4: "05 BASSMAN",
      i5: "06 -",
      i6: "07 -",
      i7: "08 -",
    });
    l = relit(l, L.normal, L.lit, ["i2A", "i2"]);
    shoot("23-ampList-demo.png", l);
    const e = texts(hidden(pageOf("ampList"), triples("i%d", 8).slice(4 * 3)), { topF0: "REVERB ENGINE", pageT: "1-4 OF 4", i0: "PLATE", i1: "HALL", i2: "ROOM", i3: "SPRING" });
    shoot("23-ampList-enum.png", relit(e, L.normal, L.lit, ["i1A", "i1"]));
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
    log.push(...answer.changes.slice(0, 80));
  }
  return {
    session: saved,
    files,
    log,
    states,
    idChanges,
    warnings,
    own: PIC,
    sheets: { menu: sheetsOf("menu"), amp: sheetsOf("amp"), ampParam: sheetsOf("ampParam"), ampList: sheetsOf("ampList") },
    pictures: project.pictures.map((p) => `${p.id} ${p.fileName}`),
  };
};
