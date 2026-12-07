// Total Control 1.2: links, user views, the view flow, and the view pages as they are read from the floor.
// Made with the pane's block engine and the real art code in headless Chrome; run through driver.mjs:
//
//   HMI_SERVER=http://127.0.0.1:8573 HTTP_PORT=5273 node driver.mjs views.ts IN.HMI OUT_DIR ['{"save":false}']
//
// It works on the project as it is now and can be run again on its own result (after a change of the
// theme, or of the layouts below): every step says what a page should hold. No component, page, picture
// or font changes its id; new ones are appended. The components that revision 7 took off the view pages
// left free ids, so on a project from before that revision the ids would come out differently, and the
// script stops there (`expectIds`).
//
// What it makes:
// - main, perfLoops, perfRack, perfUser: the eight switch tiles as large as the screen allows, one strip
//   of 38 pixels between the rows for everything else, and `viewT`, the name of the view;
// - eight fonts, DIN Condensed Bold from 24 to 108 pixels (`dinc24` … `dinc108`), and the two files that
//   tell the firmware about them, nextion_fonts.h and nextion_fonts.cpp, written to OUT_DIR: the firmware
//   gives each tile the largest of them in which its text fits;
// - preset: the link button in the bottom row (`link`, the text half, and `linkI`, its arrow half);
// - page 18 perfUser, page 19 assign, page 20 flow (the editor of the view flow); VIEW FLOW on menu;
// - device: FOOT PAIRS (`pairs`) and the double-tap stepper `dtap`; the page in three rows of two;
// - types: the tile of the Mode message says VIEW;
// - pick: back runs `page sys2` (the startup script starts sys2 at 4, page `message`);
// - every Home that changes the page by itself runs `page sys1` (the view page shown last), not `page main`;
// - a name field opens the keyboard from anywhere on its tile (a hotspot over the tile, `<field>K`);
// - assign, message and flow load with their hideable parts hidden and their sample values blank;
// - no component leaves the screen (six tiles whose hotspots did are one pixel smaller);
// - pictures of its own: drawn over the sheets after those are made, the kind looks of the tiles of
//   main and perfUser (a loop, a rack preset; dark and lit) and the backgrounds of assign and flow;
//   drawn before, the pictures the sheets of flow and of perfLoops are drawn over (the blocks and arrows
//   of the flow; the HOLD mark between the two halves of switch 8).
//
// The keyboard page is keyboard.ts's; run that one after this one when both changed.
import { addFont, DisplayComponent, DisplayPage, DisplayProject, getCatalog, getProjectFile, openProject, pictureUrl, putPicture, saveProject } from "@pane/api";
import { Doc, docOf, newComponent, newPage, pagesToSave, renamedPage, withComponents } from "@pane/document";
import { componentName, rectOf, TYPE, withValues } from "@pane/model";
import { addBlock, applyPictureIds, assertIdsStable, BlockSpec, canvasRenderer, checkPage, deleteBlock, findBlock, moveBlock, planPictures, readPageBlocks, updateBlock, updatePageBlocks } from "@pane/blocks";
import { ART, blockContext, materialiseOnServer } from "@pane/blocks/browser";
import * as art from "@pane/blocks/art";
import type { Theme } from "@pane/blocks/art";
import { fontStoreFor } from "@pane/fonts/fontStore";
import { generateFont } from "@pane/fonts/generate/generate";
import { hasFamily, loadTypeface, measureTypeface } from "@pane/fonts/generate/typeface";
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

// ---- the kinds a tile can stand for --------------------------------------------------------------
// Theme colours only, and nothing that takes room from the name: the icon tabs of the earlier rounds
// are gone, so that a short name can fill the tile.
// - a plain preset is the page's own tile: a raised plate, an orange frame when lit;
// - a loop is drawn as the loop toggles of `main` are: a flat tile in a green frame; on, a bright green
//   frame around a deep green body;
// - a rack preset is a preset too, so it keeps the plate, in a cream frame; on, a heavy cream frame
//   (four pixels, twice the others') around a lighter body.
const KINDS = {
  loop: { colour: "positive" as const, style: "outline" as const },
  rack: { colour: "text" as const, style: "plate" as const },
};
type KindName = keyof typeof KINDS;
/** How much of the kind's colour the frame of a dark tile has. */
const QUIET = 0.5;

// ---- the view pages --------------------------------------------------------------------------------
// Four tiles above, four below, one strip between them for everything that is not a tile.
const TILE = { w: 120, h: 117 };
const STRIP = { y: 117, h: 38 };
const LOWER = STRIP.y + STRIP.h;
// main has the bank row and two rows of loops in the middle, so its tiles are lower.
const MAIN = { tileH: 89, rowY: 89, rowH: 38, loopY: 127, loopH: 28 };
// perfLoops, switch 8: S1 above (a tap), S2 below (a hold), and the HOLD mark between them.
const HALF = { h: 52, markY: LOWER + 52, markH: 13 };

// ---- the fitted fonts --------------------------------------------------------------------------------
// One condensed bold face at eight heights. A tile's text is drawn in the largest of them in which it fits
// the tile: the firmware chooses, by the widths this script writes into nextion_fonts.h / .cpp.
// - 108 is the tallest tile's (117 less its frame), 80 main's, 54 half of that tallest (two lines), 44 the
//   half tiles of switch 8 on perfLoops;
// - 31 is the largest in which eight wide capitals (HUMBUCKR, DOWNTOWN) fit a tile, and the bank row's;
// - 37 and 66 lie between, for names of seven letters and of four (LEAD, COMP: too wide for 80 by a few pixels);
// - 24 is for the widest there is: eight M or eight W, which then fit too.
const FIT_FAMILY = "DIN Condensed";
const FIT_HEIGHTS = [24, 31, 37, 44, 54, 66, 80, 108];
const fitName = (height: number) => `dinc${height}`;
/**
 * The em as a share of the font's height. The capitals stand in the middle of the line (names are capitals
 * almost always, and a text is centred by its line), and at this size the descenders of g, j, p, q and y
 * still fit under them. Only "|" is cut, by a row or two; the pedal's keyboard has no such key.
 */
const FIT_EM = 1 / 1.14;
// The box a text may fill, per kind of tile. Width: the tile less, at each side, its margin (2), the widest
// frame there is (4, a rack preset that is on) and a pixel of air. Height: the tile less margin and frame (2 + 2);
// what is left over and under the capitals inside a font's line is air enough.
const BOX_W = TILE.w - 2 * 7;
const BOXES = {
  MAIN_PRESET: { w: BOX_W, h: MAIN.tileH - 8, where: "main loop0..loop7" },
  MAIN_BANK: { w: 190 - 8, h: MAIN.rowH - 6, where: "main pInf1" },
  LOOPS_TILE: { w: BOX_W, h: TILE.h - 8, where: "perfLoops fs0..fs6" },
  LOOPS_HALF: { w: BOX_W, h: HALF.h - 8, where: "perfLoops fs7, fs7s2" },
  RACK_TILE: { w: BOX_W, h: TILE.h - 8, where: "perfRack fs0..fs7" },
  VIEW_TILE: { w: BOX_W, h: TILE.h - 8, where: "perfUser fs0..fs7, one line" },
};
/** perfUser, each of two lines. */
const VIEW_LINE_H = Math.floor((TILE.h - 8) / 2);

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
  const FONT = { din20: fontId("din20"), din24: fontId("din24"), din28: fontId("din28"), din32: fontId("din32"), din40: fontId("din40") };

  // ---- the fitted fonts: made once, with the pane's font generator, and added to the project -----------
  {
    const missing = FIT_HEIGHTS.filter((h) => !project.fonts.some((f) => f.name === fitName(h)));
    if (missing.length > 0) {
      if (!hasFamily(FIT_FAMILY)) throw new Error(`this computer has no typeface "${FIT_FAMILY}" to make the fitted fonts from`);
      const typeface = await loadTypeface({ family: `"${FIT_FAMILY}"`, weight: 700 });
      const metrics = measureTypeface(typeface);
      for (const height of missing) {
        const emSize = height * FIT_EM;
        const made = generateFont({ typeface, height, characters: "ascii", name: fitName(height), emSize, baseline: Math.round((height + metrics.capHeight * emSize) / 2), keepInside: false });
        const answer = await addFont(project.session, made.fileName, base64(made.bytes));
        project = answer.project;
        const cut = made.clipped.map((c) => String.fromCodePoint(c)).join("");
        log.push(`font ${fitName(height)} -> id ${answer.id ?? fontId(fitName(height))} (em ${made.emSize.toFixed(1)}, capitals ${made.capHeight.toFixed(1)} px${cut ? `, cut: ${cut}` : ""})`);
        if (/[^|]/.test(cut)) throw new Error(`${fitName(height)} cuts ${cut}`);
      }
    }
  }
  const FIT = FIT_HEIGHTS.map((height) => ({ id: fontId(fitName(height)), height, name: fitName(height) }));
  if (FIT.some((f, i) => i > 0 && f.id <= FIT[i - 1].id)) throw new Error("the fitted fonts are not in the order of their heights: " + FIT.map((f) => `${f.name}=${f.id}`).join(" "));
  // How wide the display draws a text: the sum of its characters' advances, from the fonts as the project holds them.
  const store = fontStoreFor(project.session);
  for (const font of project.fonts) store.atlas(font);
  for (let i = 0; i < 200 && (store.busy || project.fonts.some((f) => !store.atlas(f))); i++) await new Promise((r) => setTimeout(r, 100));
  const advances = (id: number): number[] => {
    const font = project.fonts.find((f) => f.id === id);
    const atlas = font && store.atlas(font);
    if (!atlas) throw new Error("no glyphs of font " + id);
    return Array.from({ length: 95 }, (_, i) => {
      const glyph = atlas.glyphs[0x20 + i];
      if (!glyph) throw new Error(`font ${id} has no character ${0x20 + i}`);
      return glyph.advance;
    });
  };
  const FIT_WIDTHS = FIT.map((f) => advances(f.id));
  const widthIn = (index: number, text: string) => [...text].reduce((sum, ch) => sum + (FIT_WIDTHS[index][ch.charCodeAt(0) - 0x20] ?? FIT_WIDTHS[index][0]), 0);
  /** What the firmware does: the largest fitted font in which the text fits the box; the smallest if none. */
  const fit = (text: string, box: { w: number; h: number }) => {
    for (let i = FIT.length - 1; i >= 0; i--) if (FIT[i].height <= box.h && widthIn(i, text) <= box.w) return FIT[i];
    return FIT[0];
  };
  /** The same for a text of two lines: one font, in which each line fits. */
  const fitLines = (text: string) => {
    const lines = text.split("\r\n");
    if (lines.length === 1) return fit(text, BOXES.VIEW_TILE);
    return lines.map((l) => fit(l, { w: BOXES.VIEW_TILE.w, h: VIEW_LINE_H })).reduce((a, b) => (a.height <= b.height ? a : b));
  };

  const before = docOf(project);
  let doc: Doc = before;
  const ctx = () => blockContext(project, catalog, doc);
  const hasPage = (name: string) => doc.pages.some((p) => p.name === name);
  const pageIndex = (name: string) => {
    const i = doc.pages.findIndex((p) => p.name === name);
    if (i < 0) throw new Error("no page " + name);
    return i;
  };

  // ---- helpers ---------------------------------------------------------------------------
  /** The block as described, at this place: added if the page lacks it, else brought in line. */
  const ensure = (page: string, spec: Spec, rect: Rect, useFree?: number[], force = false) => {
    const P = pageIndex(page);
    if (!findBlock(doc.pages[P], spec.name)) {
      doc = addBlock(doc, P, { art: "sheet", parts: {}, ...spec } as BlockSpec, rect, ctx(), useFree ? { useFree } : {});
      return;
    }
    doc = updateBlock(doc, P, spec.name, (old) => ({ ...old, ...spec, art: old.art, parts: old.parts }) as BlockSpec, ctx(), force ? { force: true } : {});
    doc = moveBlock(doc, P, spec.name, rect, ctx());
  };
  /** The block is not on the page (any more): its components go, and each leaves its id free. */
  const dropped: string[] = [];
  const drop = (page: string, name: string) => {
    const P = pageIndex(page);
    const spec = findBlock(doc.pages[P], name);
    if (!spec) return;
    const count = spec.repeat?.count ?? 1;
    const start = spec.repeat?.start ?? 0;
    const parts = Object.values(spec.parts);
    for (let i = 0; i < count; i++) for (const part of parts) dropped.push(`${page}.${part.replace("%d", String(start + i))}`);
    doc = deleteBlock(doc, P, name, ctx());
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
  const lines = (...l: string[]) => l.join("\n");
  /** The line at the end of the code, once. */
  const withLine = (line: string) => (old: string) =>
    old.split("\n").some((l) => l.trim() === line) ? old : old.trim() === "" ? line : old.replace(/\n+$/, "") + "\n" + line;
  const addPage = (name: string) => {
    if (hasPage(name)) return;
    doc = { ...doc, pages: [...doc.pages, renamedPage(newPage(doc, catalog, "blank"), name)] };
  };
  const component = (page: string, name: string) => {
    const found = doc.pages[pageIndex(page)].components.find((c, i) => i > 0 && componentName(c) === name);
    if (!found) throw new Error(`no component ${page}.${name}`);
    return found;
  };
  const idOf = (page: string, name: string) => doc.pages[pageIndex(page)].components.findIndex((c, i) => i > 0 && componentName(c) === name);
  const expectIds = (page: string, names: Record<string, number>) => {
    for (const [name, id] of Object.entries(names)) {
      const at = idOf(page, name);
      if (at !== id) throw new Error(`${page}.${name} is id ${at}, the contract says ${id}`);
    }
  };
  const hex2 = (n: number) => n.toString(16).toUpperCase().padStart(2, "0");
  const entry = (type: number) => {
    const e = catalog.components.find((c) => c.type === type);
    if (!e) throw new Error("no catalog entry " + type);
    return e;
  };
  const exists = (page: string, name: string) => doc.pages[pageIndex(page)].components.some((c, i) => i > 0 && componentName(c) === name);
  /** The lines at the end of the code, each once, in this order. */
  const withLines = (...wanted: string[]) => (old: string) => {
    const kept = old.split("\n").filter((l) => !wanted.includes(l.trim()));
    return [...kept, ...wanted].join("\n").replace(/^\n+/, "");
  };

  // ======================= page 0 main: the presets as large as the middle allows ===================
  // Top to bottom: four presets (89), the bank row (38), the nine loops and Save in two rows (28 each), four
  // presets (89). The preset tiles were 52 high; the bank row was 48 and the loops 60 a row.
  // LOOPS and RACK are gone from the bank row (their ids 4 and 5 are free): the views are reached through the
  // flow, and `perfU` is the one button for it: NEXT, the next view of the flow. The bank name has their width.
  drop("main", "perfL");
  drop("main", "perfR");
  update("main", "loop%d", (s) => ({ ...s, font: fit("Preset", BOXES.MAIN_PRESET).id, repeat: { ...s.repeat!, gapY: MAIN.loopY + 2 * MAIN.loopH - MAIN.tileH } }));
  move("main", "loop%d", { x: 0, y: 0, w: TILE.w, h: MAIN.tileH });
  const bankRow = (name: string, x: number, w: number) => move("main", name, { x, y: MAIN.rowY, w, h: MAIN.rowH });
  bankRow("bankDown", 0, 40);
  bankRow("pInf0", 40, 40);
  update("main", "pInf1", (s) => ({ ...s, font: fit("BANK", BOXES.MAIN_BANK).id }));
  bankRow("pInf1", 80, 190);
  bankRow("bankUp", 270, 40);
  bankRow("pInf2", 310, 50);
  ensure("main", { name: "perfU", kind: "button", look: { icon: "next", label: "", variant: "tonal" }, report: "release" }, { x: 360, y: MAIN.rowY, w: 40, h: MAIN.rowH }, [8]);
  bankRow("edit", 400, 40);
  bankRow("menu", 440, 40);
  // The loops: five to a row of 96, so that a name of 8 capitals fits in din20 (HUMBUCKR is 89 pixels).
  for (let i = 0; i < 9; i++) {
    update("main", `r${i}`, (s) => ({ ...s, font: FONT.din20 }));
    move("main", `r${i}`, { x: (i % 5) * 96, y: MAIN.loopY + Math.floor(i / 5) * MAIN.loopH, w: 96, h: MAIN.loopH });
  }
  update("main", "save", (s) => ({ ...s, look: { ...s.look, layout: "inline" } }));
  move("main", "save", { x: 384, y: MAIN.loopY + MAIN.loopH, w: 96, h: MAIN.loopH });
  expectIds("main", { pInf0: 1, pInf1: 2, edit: 3, bankUp: 6, bankDown: 7, perfU: 8, menu: 10, r0: 11, r4: 15, save: 16, r5: 17, r8: 20, loop0: 21, loop7: 28, pInf2: 36 });

  // ======================= page 3 preset: the link, with Revert and Save ==========================
  // One button of two components, as LOOPS / PICK on `message`: the live text (`link`, which reports
  // the touch) and the arrow beside it (`linkI`, which sends the same bytes). They don't overlap.
  ensure(
    "preset",
    { name: "link", kind: "tile", look: { label: "NO LINK", labelLive: true, variant: "plate", tone: "accent", join: "right" }, firmware: ["label"], report: "release", font: FONT.din24, textLength: 14 },
    { x: 0, y: 216, w: 176, h: 56 }
  );
  ensure("preset", { name: "linkI", kind: "tile", look: { icon: "chevronRight", label: "", labelLive: false, variant: "plate", tone: "accent", join: "left" }, report: "none" }, { x: 176, y: 216, w: 36, h: 56 });
  // (14 capitals in din24 are up to 162 pixels: "LOOP 3 HUMBUCK")
  move("preset", "revert", { x: 212, y: 216, w: 124, h: 56 });
  move("preset", "save", { x: 336, y: 216, w: 144, h: 56 });
  expectIds("preset", { revert: 18, save: 19, pmode: 20, link: 21, linkI: 22 });
  // The name fields are 120 pixels wide (112 on loopNames): din24, as the tiles that show the names.
  update("preset", "pname", (s) => ({ ...s, font: FONT.din24 }));
  update("preset", "tname", (s) => ({ ...s, font: FONT.din24 }));
  for (let i = 0; i < 9; i++) update("loopNames", `ln${i}`, (s) => ({ ...s, font: FONT.din24 }));

  // ======================= the three view pages ====================================================
  // What a view page holds beside its tiles is in the strip, small: it is for the hand. `viewT` is the name of
  // the view; a touch on it goes to the next view of the flow. The mode buttons, the view buttons, the text that
  // said where 7 + 8 goes and the loop icons are gone, and their ids are free. `viewT` is added before they go:
  // a component that goes from the end of a page leaves no free id behind, and the next one would take its id.
  const viewName = (page: string, label: string, rect: Rect) => {
    ensure(page, { name: "viewT", kind: "tile", look: { label, labelLive: true, ink: "tone" }, firmware: ["label"], report: "release", font: FONT.din28, textLength: 8 }, rect);
    values(page, "viewT", { vscope: 1 });
  };
  const strip = (page: string, name: string, x: number, w: number) => move(page, name, { x, y: STRIP.y, w, h: STRIP.h });

  // ---- page 13 perfLoops ----
  viewName("perfLoops", "LOOPS", { x: 0, y: STRIP.y, w: 190, h: STRIP.h });
  expectIds("perfLoops", { viewT: 18 });
  for (const name of ["modeS0", "modeS1", "modeS2", "modeS3", "swapT", "hold"]) drop("perfLoops", name);
  update("perfLoops", "save", (s) => ({ ...s, look: { ...s.look, layout: "inline" } }));
  strip("perfLoops", "save", 190, 226);
  strip("perfLoops", "menu", 416, 64);
  // The tiles are placed one by one (no grid): seven are whole, the eighth and S2 share the place of switch 8.
  update("perfLoops", "fs%d", (s) => {
    const { cols: _cols, gapX: _gapX, gapY: _gapY, ...repeat } = s.repeat!;
    // (one font for all eight as they are designed: the one that fits the half tile. The firmware gives each its own.)
    return { ...s, font: fit("S1", BOXES.LOOPS_HALF).id, repeat };
  });
  for (let i = 0; i < 7; i++) values("perfLoops", `fs${i}`, { x: (i % 4) * TILE.w, y: i < 4 ? 0 : LOWER, w: TILE.w, h: TILE.h });
  values("perfLoops", "fs7", { x: 360, y: LOWER, w: TILE.w, h: HALF.h });
  update("perfLoops", "fs7s2", (s) => ({ ...s, font: fit("S2", BOXES.LOOPS_HALF).id }));
  move("perfLoops", "fs7s2", { x: 360, y: HALF.markY + HALF.markH, w: TILE.w, h: HALF.h });
  expectIds("perfLoops", { fs0: 4, fs7: 11, fs7s2: 12, save: 13, menu: 14, viewT: 18 });

  // ---- page 14 perfRack ----
  viewName("perfRack", "RACK", { x: 0, y: STRIP.y, w: 100, h: STRIP.h });
  expectIds("perfRack", { viewT: 20 });
  for (const name of ["modeS0", "modeS1", "modeS2", "modeS3", "swapT", "loopsI"]) drop("perfRack", name);
  // Design texts as the firmware numbers rack presets: from 000.
  update("perfRack", "fs%d", (s) => ({ ...s, font: fit("000", BOXES.RACK_TILE).id, repeat: { ...s.repeat!, gapY: STRIP.h, textPattern: "00%d", textStart: 0 } }));
  move("perfRack", "fs%d", { x: 0, y: 0, w: TILE.w, h: TILE.h });
  strip("perfRack", "pageM", 100, 44);
  update("perfRack", "pageT", (s) => ({ ...s, look: { ...s.look, label: "000-007" } }));
  strip("perfRack", "pageT", 144, 100);
  strip("perfRack", "pageP", 244, 44);
  update("perfRack", "loopsT", (s) => ({ ...s, font: FONT.din20, look: { ...s.look, join: "none" } }));
  strip("perfRack", "loopsT", 288, 144);
  strip("perfRack", "menu", 432, 48);
  update("pick", "bankT", (s) => ({ ...s, look: { ...s.look, label: "000-007" } }));
  update("pick", "p%d", (s) => ({ ...s, font: FONT.din24 }));
  expectIds("perfRack", { fs0: 4, fs7: 11, pageM: 12, pageP: 13, pageT: 14, loopsT: 15, menu: 16, viewT: 20 });

  // ---- page 18 perfUser ----
  addPage("perfUser");
  // (forced: the engine holds these tiles to be changed by hand, see TWO_LINES, and would not move them)
  ensure(
    "perfUser",
    { name: "fs%d", kind: "tile", look: { label: "SW", labelLive: true }, firmware: ["label"], report: "release", font: fit("SW 1", BOXES.VIEW_TILE).id, textLength: 16, repeat: { count: 8, cols: 4, gapX: 0, gapY: STRIP.h, textPattern: "SW %d" } },
    { x: 0, y: 0, w: TILE.w, h: TILE.h },
    undefined,
    true
  );
  ensure("perfUser", { name: "edit", kind: "toggle", look: { icon: "edit", label: "", tone: "accent", variant: "outline" }, stateBy: "firmware", firmware: ["state"], report: "release" }, { x: 380, y: STRIP.y, w: 52, h: STRIP.h });
  ensure("perfUser", { name: "menu", kind: "button", look: { icon: "menu", label: "", variant: "tonal" }, report: "none" }, { x: 432, y: STRIP.y, w: 48, h: STRIP.h });
  // The bank (two digits and a name: "04 HUMBUCKR" is 129 pixels in din24) and the loops that are on (124 in din20).
  ensure("perfUser", { name: "bankT", kind: "tile", look: { label: "04 SONG", labelLive: true, ink: "tone" }, firmware: ["label"], report: "none", font: FONT.din24, textLength: 12 }, { x: 100, y: STRIP.y, w: 140, h: STRIP.h });
  ensure("perfUser", { name: "loopsT", kind: "tile", look: { label: "1 2 4 S1", labelLive: true }, firmware: ["label"], report: "none", font: FONT.din20, textLength: 20 }, { x: 240, y: STRIP.y, w: 140, h: STRIP.h });
  viewName("perfUser", "VIEW 1", { x: 0, y: STRIP.y, w: 100, h: STRIP.h });
  expectIds("perfUser", { viewT: 21 });
  for (const name of ["modeS0", "modeS1", "modeS2", "viewS%d", "swapT", "loopsI"]) drop("perfUser", name);
  code("perfUser", "menu", "codesup", withLine("page menu"));
  pageCode("perfUser", "codesloadend", () => lines("sys1=18", "sendme"));
  // Two lines ("SAVE" over "B04 A"): 16 characters, and line breaks on. The block engine knows one-line labels
  // only (it says isbr 0), so from here on it reports fs%d as changed by hand: see TWO_LINES below.
  for (let i = 0; i < 8; i++) values("perfUser", `fs${i}`, { vscope: 1, isbr: 1, txt_maxl: 16 });
  values("perfUser", "bankT", { vscope: 1 });
  values("perfUser", "loopsT", { vscope: 1 });
  expectIds("perfUser", { fs0: 4, fs7: 11, edit: 15, menu: 16, bankT: 17, loopsT: 18, viewT: 21 });

  // ======================= page 19 assign: a link, or a slot of a view ============================
  addPage("assign");
  // Back and home only report: the firmware knows where the page was opened from.
  ensure("assign", { name: "back", kind: "button", look: { icon: "left", label: "", variant: "tonal" }, report: "release" }, { x: 0, y: 0, w: 56, h: 48 });
  // The header first without its field, so that the field's text comes after home (id 4).
  if (!findBlock(doc.pages[pageIndex("assign")], "top")) ensure("assign", { name: "top", kind: "header", look: { label: "Assign", options: [], textSize: 20, variant: "card" } }, { x: 56, y: 0, w: 368, h: 48 });
  ensure("assign", { name: "home", kind: "button", look: { icon: "home", label: "", variant: "tonal" }, report: "release" }, { x: 424, y: 0, w: 56, h: 48 });
  update("assign", "top", (s) => ({ ...s, font: FONT.din20, textLength: 12, look: { ...s.look, label: "Assign", labelLive: false, options: ["For"], textSize: 20, variant: "card" } }));
  const TYPES: { label: string; icon: string }[] = [
    { label: "None", icon: "close" },
    { label: "Loop", icon: "loop" },
    { label: "Rack", icon: "amp" },
    { label: "Preset", icon: "preset" },
    { label: "Bank", icon: "bank" },
    { label: "Func", icon: "bolt" },
  ];
  // Six buttons, not one segmented control: three of them are hidden for a link, and each must go without a trace.
  TYPES.forEach(({ label, icon }, i) =>
    ensure("assign", { name: `kS${i}`, kind: "toggle", look: { icon, label, variant: "fill", tone: "accent", layout: "stack" }, stateBy: "firmware", firmware: ["state"], report: "release" }, { x: i * 80, y: 52, w: 80, h: 68 })
  );
  ensure("assign", { name: "tgtM", kind: "button", look: { icon: "minus", label: "", variant: "tonal" }, report: "both" }, { x: 0, y: 120, w: 72, h: 84 });
  ensure("assign", { name: "tgtP", kind: "button", look: { icon: "plus", label: "", variant: "tonal" }, report: "both" }, { x: 408, y: 120, w: 72, h: 84 });
  ensure("assign", { name: "tgtT", kind: "tile", look: { label: "B04 A VERSE", labelLive: true }, firmware: ["label"], report: "none", font: FONT.din40, textLength: 14 }, { x: 72, y: 120, w: 336, h: 84 });
  // The bottom row: MOMENTARY at the left (a loop or a rack preset), PICK at the right (a rack preset or a
  // preset). Either can be hidden without the other moving.
  ensure("assign", { name: "pickBtn", kind: "button", look: { icon: "list", label: "Pick" }, report: "release" }, { x: 240, y: 204, w: 240, h: 68 });
  ensure(
    "assign",
    { name: "mom", kind: "toggle", look: { caption: "Momentary", label: "", options: ["Off", "On"], textSize: 18, tone: "accent", variant: "choice" }, stateBy: "firmware", firmware: ["state"], report: "release" },
    { x: 0, y: 204, w: 240, h: 68 }
  );
  pageCode("assign", "codesloadend", () => "sendme");
  expectIds("assign", { back: 1, top: 2, home: 3, topF0: 4, kS0: 5, kS1: 6, kS2: 7, kS3: 8, kS4: 9, kS5: 10, tgtM: 11, tgtP: 12, tgtT: 13, pickBtn: 14, mom: 15 });

  // ======================= page 10 device: foot pairs, double-tap time ==============================
  // Three rows of two: brightness and long press (as they were), double tap and foot pairs, firmware and
  // factory reset. The firmware tile and the reset button had a row each.
  // FOOT PAIRS is OFF and ON side by side with the chosen one lit, as PRESS AGAIN on `preset`: dark (the normal
  // sheet) is off, lit is on. It starts lit: pairs are on unless the player turns them off.
  ensure(
    "device",
    { name: "pairs", kind: "toggle", look: { caption: "Foot pairs", label: "", options: ["Off", "On"], textSize: 18, tone: "accent", variant: "choice" }, stateBy: "firmware", firmware: ["state"], report: "release", value: 1 },
    { x: 240, y: 124, w: 240, h: 72 }
  );
  // The double-tap time: a stepper as the long-press one beside it in the row above.
  ensure("device", { name: "dtap", kind: "stepper", look: { caption: "Double tap ms", label: "300" }, report: "both", font: FONT.din32 }, { x: 0, y: 124, w: 240, h: 72 });
  move("device", "reset", { x: 240, y: 200, w: 240, h: 72 });
  expectIds("device", { brightM: 5, brightP: 6, brightT: 7, lpress: 8, lpressM: 9, lpressP: 10, lpressT: 11, about: 13, reset: 15, pairs: 16, dtap: 17, dtapM: 18, dtapP: 19, dtapT: 20 });

  // ======================= page 15 types: the Mode message is "View" to the player ====================
  update("types", "t%d", (sp) => ({ ...sp, repeat: { ...sp.repeat!, texts: (sp.repeat?.texts ?? []).map((t) => (t === "Mode" ? "View" : t)) } }));
  if (!findBlock(doc.pages[pageIndex("types")], "t%d")?.repeat?.texts?.includes("View")) throw new Error("types has no tile that says Mode or View");
  expectIds("types", { t0: 5, t7: 12, t13: 18 });

  // ======================= page 16 pick: back goes where the firmware says =========================
  code("pick", "back", "codesup", (old) => {
    if (old.split("\n").some((l) => l.trim() === "page sys2")) return old;
    if (!/^\s*page message\s*$/m.test(old)) throw new Error("pick.back has code this script does not know:\n" + old);
    return old.replace(/^(\s*)page message\s*$/m, "$1page sys2");
  });
  // sys2 starts at 4 (page message), so that a firmware that never sets it still comes back from pick as before.
  {
    const declared = /(\bsys2\s*=\s*)(\d+)/.exec(doc.program);
    if (!declared) throw new Error("the startup script does not declare sys2");
    if (declared[2] !== "4") doc = { ...doc, program: doc.program.replace(/(\bsys2\s*=\s*)\d+/, "$14") };
  }

  // ======================= a name field opens the keyboard from anywhere on its tile ====================
  // The keyboard opens on a touch of the field's text, which is one line of the tile: the caption above it and
  // the pencil beside it did nothing. A hotspot over the whole tile, appended to the page (so it lies on top),
  // passes its touch on to the field: `click NAME,1` and `click NAME,0` run the field's own press and release,
  // and with them what the editor compiles in for a field with a keyboard. The field's id is what the keyboard
  // reports, as before; the hotspot itself reports nothing.
  const FIELDS: [string, string[]][] = [
    ["presets", ["bankName"]],
    ["preset", ["pname", "tname"]],
    ["rack", ["rpName", "rpBank"]],
    ["loopNames", [0, 1, 2, 3, 4, 5, 6, 7, 8].map((i) => `ln${i}`)],
  ];
  for (const [page, names] of FIELDS) {
    for (const name of names) {
      // One pixel inside the tile's box all round (the tile's body begins two pixels in): a hotspot with the very
      // box of the tile's picture makes the compiler warn ("Component overlap").
      const box = rectOf(component(page, name + "A"));
      const tile = { x: box.x + 1, y: box.y + 1, w: box.w - 2, h: box.h - 2 };
      const hot = name + "K";
      if (!exists(page, hot)) editPage(page, (p) => withComponents(p, [...p.components, newComponent(entry(TYPE.HOTSPOT), hot, tile)]));
      if (component(page, hot).type !== TYPE.HOTSPOT) throw new Error(`${page}.${hot} is not a hotspot`);
      values(page, hot, { ...tile, sendkey: 0 });
      code(page, hot, "codesdown", () => `click ${name},1`);
      code(page, hot, "codesup", () => `click ${name},0`);
    }
  }
  expectIds("presets", { edit: 20, bankNameK: 21 });
  expectIds("preset", { linkI: 22, pnameK: 23, tnameK: 24 });
  expectIds("rack", { rpSave: 17, rpNameK: 18, rpBankK: 19 });
  expectIds("loopNames", { ln8: 21, ln0K: 22, ln8K: 30 });

  // ======================= nothing shows that doesn't apply ==============================================
  // assign and message showed everything they have, with sample values, until the firmware had hidden and filled
  // them. They load with the parts that can be hidden hidden and the values blank; the firmware shows what applies
  // (`vis NAME,1`). The design keeps its samples: they are what the editor shows.
  pageCode("assign", "codesload", withLines("vis kS3,0", "vis kS4,0", "vis kS5,0", "vis pickBtn,0", "vis mom,0", 'tgtT.txt=""'));
  pageCode("message", "codesload", withLines("vis omni,0", "vis omniT,0", "vis loopsBtn,0", "vis loopsT,0", 'numT.txt=""', 'valT.txt=""', 'chanT.txt=""', 'numL.txt=""', 'valL.txt=""'));

  // ======================= nothing leaves the screen ====================================================
  // A tile with a caption or an icon has a hotspot one pixel larger than itself all round, so at an edge of the
  // screen the hotspot began at -1 or ended at 481 or 273. Those six tiles are one pixel smaller on those sides;
  // their hotspots then end at the edge.
  move("rack", "rpLoops", { x: 1, y: 156, w: 478, h: 60 });
  move("midi", "thru", { x: 1, y: 52, w: 239, h: 72 });
  move("midi", "sendTo", { x: 240, y: 52, w: 239, h: 72 });
  move("tempo", "clock", { x: 1, y: 172, w: 239, h: 99 });
  move("tempo", "beat", { x: 240, y: 172, w: 239, h: 99 });
  move("device", "about", { x: 1, y: 200, w: 239, h: 71 });

  // ======================= Home goes to the view the footswitches are in ==============================
  // sys1 is the view page shown last (main 0, perfLoops 13, perfRack 14, perfUser 18), as back on `menu` uses it.
  // Home on `assign` only reports, and stays as it is.
  const homes: string[] = [];
  for (const page of doc.pages) {
    const home = page.components.find((c, i) => i > 0 && componentName(c) === "home");
    const up = home?.events.find((e) => e.section === "codesup")?.code ?? "";
    if (/^\s*page main\s*$/m.test(up)) {
      code(page.name, "home", "codesup", (old) => old.replace(/^(\s*)page main\s*$/m, "$1page sys1"));
      homes.push(page.name);
    }
  }
  if (homes.length) log.push("home runs page sys1 on: " + homes.join(", "));
  for (const page of doc.pages) {
    for (const comp of page.components) {
      for (const e of comp.events) if (/^\s*page (main|0)\s*$/m.test(e.code)) throw new Error(`${page.name}.${componentName(comp)} still runs page main`);
    }
  }

  // ---- what this script draws pictures with -----------------------------------------------------------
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
    ownChanged.add(fileName);
    return answer.id;
  };
  const theme = ctx().theme;
  const surface = art.parseColour(theme.surface ?? "#16120f") as RGB;
  const mix = (a: RGB, b: RGB, t: number): RGB => [0, 1, 2].map((i) => Math.round(a[i] + (b[i] - a[i]) * t)) as RGB;
  const hex = (c: RGB) => "#" + c.map((v) => v.toString(16).padStart(2, "0")).join("");
  /** The page's ground in a box: what a tile is drawn on. */
  const ground = (c: CanvasRenderingContext2D, r: Rect) => {
    c.save();
    c.beginPath();
    c.rect(r.x, r.y, r.w, r.h);
    c.clip();
    art.drawBackdrop(c, theme, 480, 272);
    c.restore();
  };


  // ======================= page 20 flow: the editor of the view flow ====================================
  // The eight footswitches are the eight tiles, laid out as the switches are; the flow is drawn between
  // them as blocks, each with the arrow that leads into it, in two rows of four.
  addPage("flow");
  const FLOW = { tileH: 80, hintH: 24, rowY: 104, rowH: 33, markY: 170, markH: 22, zone: 11 };
  const FLOW_TILES: { label: string; icon: string; tone?: "danger" | "accent"; variant?: string }[] = [
    { label: "Presets", icon: "preset" },
    { label: "Loops", icon: "loop" },
    { label: "Rack", icon: "amp" },
    { label: "View 1", icon: "grid" },
    { label: "View 2", icon: "grid" },
    { label: "View 3", icon: "grid" },
    { label: "Clear", icon: "trash", tone: "danger" },
    { label: "Done", icon: "check", tone: "accent", variant: "filled" },
  ];
  FLOW_TILES.forEach((t, i) => {
    const look = { icon: t.icon, label: t.label, variant: t.variant ?? "tonal", layout: "stack" as const, iconSize: 32, textSize: 17, ...(t.tone ? { tone: t.tone } : {}) };
    ensure("flow", { name: `fs${i}`, kind: "button", look, report: "release" }, { x: (i % 4) * 120, y: i < 4 ? 0 : 272 - FLOW.tileH, w: 120, h: FLOW.tileH });
  });
  // The blocks. Each is one Text that shows a piece of the page's sheets: its slot of 120 pixels, with the body
  // in the middle and 11 pixels at each side. The arrow that leads into a block is in the block's own left 11
  // pixels, so it comes and goes with the block (`vis bN,0`), and the name is in the middle of the body.
  // They are not blocks of the pane: a block's own art would end at its body, and the arrow would stay.
  const slot = (i: number): Rect => ({ x: (i % 4) * 120, y: FLOW.rowY + Math.floor(i / 4) * FLOW.rowH, w: 120, h: FLOW.rowH });
  /** The body of block i, with the margin the art code keeps round it. */
  const blockBox = (i: number): Rect => ({ x: slot(i).x + FLOW.zone - 2, y: slot(i).y, w: 120 - 2 * FLOW.zone + 4, h: FLOW.rowH });
  const CREAM = 63322;
  const ORANGE = 64325;
  const MUTED = 42161;
  const plainText = (page: string, name: string, rect: Rect, v: Record<string, number | string>) => {
    if (!exists(page, name)) editPage(page, (p) => withComponents(p, [...p.components, newComponent(entry(TYPE.TEXT), name, rect)]));
    if (component(page, name).type !== TYPE.TEXT) throw new Error(`${page}.${name} is not a text`);
    values(page, name, { ...rect, sta: 0, style: 0, xcen: 1, ycen: 1, isbr: 0, sendkey: 0, ...v });
  };
  const FLOW_SAMPLE = ["PRESETS", "VIEW 3", "LOOPS", "RACK", "VIEW 1", "VIEW 2", "PRESETS", "LOOPS"];
  for (let i = 0; i < 8; i++) plainText("flow", `b${i}`, slot(i), { font: FONT.din24, pco: CREAM, txt: FLOW_SAMPLE[i], txt_maxl: 8, sendkey: 1 });
  plainText("flow", "hint", { x: 0, y: FLOW.tileH, w: 480, h: FLOW.hintH }, { font: FONT.din24, pco: ORANGE, txt: "PICK WHAT COMES NEXT", txt_maxl: 24 });
  // What two switches together do here, each over its two tiles: quiet live texts, so the firmware can blank
  // them while the pairs are turned off. They are not blanked when the page loads.
  plainText("flow", "undoT", { x: 0, y: FLOW.markY, w: 240, h: FLOW.markH }, { font: FONT.din20, pco: MUTED, txt: "5+6 UNDO", txt_maxl: 12 });
  plainText("flow", "doneT", { x: 240, y: FLOW.markY, w: 240, h: FLOW.markH }, { font: FONT.din20, pco: MUTED, txt: "7+8 DONE", txt_maxl: 12 });
  // As it loads: no block, no instruction. The firmware shows the blocks of the flow and fills them.
  pageCode("flow", "codesload", withLines(...[0, 1, 2, 3, 4, 5, 6, 7].flatMap((i) => [`vis b${i},0`, `b${i}.txt=""`]), 'hint.txt=""'));
  pageCode("flow", "codesloadend", () => "sendme");
  expectIds("flow", { fs0: 1, fs7: 8, b0: 9, b7: 16, hint: 17, undoT: 18, doneT: 19 });

  // The art of the blocks: two pictures the page's sheets are drawn over (its "backdrop"), one with every block
  // as it is (a raised plate, as a tile), one with every block selected (an orange frame around a deep orange
  // body: the place where the next pick lands).
  const flowUnder = async (fileName: string, selected: boolean) => {
    const { c } = canvasOf();
    art.drawBackdrop(c, theme, 480, 272);
    const ink = hex(mix(surface, art.parseColour(theme.text ?? "#f6ead6") as RGB, 0.85));
    for (let i = 0; i < 8; i++) {
      const r = blockBox(i);
      if (selected) {
        const look = { ...art.defaultLook("toggle", theme), label: "", labelLive: true, icon: undefined, variant: "outline", deep: true, tone: "accent" as const };
        art.drawBlock(c, { kind: "toggle", look, theme, state: "on", width: r.w, height: r.h }, r.x, r.y);
      } else {
        const look = { ...art.defaultLook("tile", theme), label: "", labelLive: true, icon: undefined, variant: "plate" };
        art.drawBlock(c, { kind: "tile", look, theme, state: "normal", width: r.w, height: r.h }, r.x, r.y);
      }
      if (i === 0) continue;
      // the arrow into the block: a head at the block's left; for the first block of the second row, with a
      // hook that comes down from the row above
      const s = slot(i);
      const mid = s.y + Math.floor(s.h / 2);
      c.fillStyle = ink;
      c.beginPath();
      c.moveTo(s.x + 1, mid - 7);
      c.lineTo(s.x + 9, mid);
      c.lineTo(s.x + 1, mid + 7);
      c.closePath();
      c.fill();
      if (i % 4 === 0) c.fillRect(s.x + 1, s.y + 1, 3, mid - 7 - (s.y + 1));
    }
    return putOwn(fileName, c);
  };
  /**
   * The page's sheets are drawn over these pictures (its "backdrop"), and drawn here, for this page: a sheet's
   * name says what is drawn on it, but not the pixels of the picture under it, so after that one changed the
   * sheet has to be drawn again.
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
  const FLOW_UNDER = { normal: await flowUnder("flow_under.png", false), lit: await flowUnder("flow_under_lit.png", true) };
  await sheetsOver("flow", FLOW_UNDER, ["flow_under.png", "flow_under_lit.png"]);

  // perfLoops: the mark between the two halves of switch 8. S1 above is a tap, S2 below a hold.
  let loopsUnder: number;
  {
    const { c } = canvasOf();
    art.drawBackdrop(c, theme, 480, 272);
    const ink = hex(mix(surface, art.parseColour(theme.text ?? "#f6ead6") as RGB, 0.75));
    const mid = HALF.markY + Math.floor(HALF.markH / 2);
    c.fillStyle = ink;
    c.font = `700 11px "DIN Alternate", "Arial Narrow", Arial, sans-serif`;
    c.textBaseline = "middle";
    c.textAlign = "center";
    c.fillText("HOLD", 360 + 54, mid + 1);
    // a small arrow down, to the tile the hold is for
    c.beginPath();
    c.moveTo(360 + 74, mid - 3);
    c.lineTo(360 + 84, mid - 3);
    c.lineTo(360 + 79, mid + 4);
    c.closePath();
    c.fill();
    loopsUnder = await putOwn("loops_under.png", c);
  }
  await sheetsOver("perfLoops", { normal: loopsUnder, lit: loopsUnder }, ["loops_under.png"]);

  // ======================= the ways into the flow editor ==================================================
  // VIEW FLOW on menu, for which its six tiles make room: four above, three below.
  move("menu", "mPresets", { x: 0, y: 52, w: 120, h: 110 });
  move("menu", "mRack", { x: 120, y: 52, w: 120, h: 110 });
  move("menu", "mLoops", { x: 240, y: 52, w: 120, h: 110 });
  ensure("menu", { name: "mFlow", kind: "button", look: { icon: "swap", label: "View flow" }, report: "none" }, { x: 360, y: 52, w: 120, h: 110 });
  move("menu", "mMidi", { x: 0, y: 162, w: 160, h: 110 });
  move("menu", "mTempo", { x: 160, y: 162, w: 160, h: 110 });
  move("menu", "mDevice", { x: 320, y: 162, w: 160, h: 110 });
  code("menu", "mFlow", "codesup", withLine("page flow"));
  expectIds("menu", { back: 1, top: 2, home: 3, mPresets: 4, mRack: 5, mLoops: 6, mMidi: 7, mTempo: 8, mDevice: 9, mFlow: 10 });

  assertIdsStable(before, doc, { deleted: dropped });
  if (dropped.length) log.push("left free ids: " + dropped.join(", "));
  const order = doc.pages.map((p) => p.name).join(" ");
  if (!order.endsWith("keybdA perfLoops perfRack types pick tae perfUser assign flow")) throw new Error("page order: " + order);
  if (pageIndex("perfUser") !== 18 || pageIndex("assign") !== 19 || pageIndex("flow") !== 20) throw new Error("page ids: " + order);

  // ---- the sheets ---------------------------------------------------------------------------------
  const made = await materialiseOnServer(doc, project, catalog);
  project = made.project;
  doc = made.doc;
  log.push(...made.put.map((p) => `picture ${p.id} ${p.fileName} ${p.replaced ? "replaced" : "added"}`), ...made.notes);

  const sheetsOf = (page: string) => {
    const record = readPageBlocks(doc.pages[pageIndex(page)]).record;
    if (record.sheets?.normal === undefined || record.sheets?.lit === undefined) throw new Error("no sheets on " + page);
    return { normal: record.sheets.normal, lit: record.sheets.lit };
  };

  // The link button lights while it is touched, both halves; the arrow half reports as the text half does.
  {
    const s = sheetsOf("preset");
    const lit = lines(`link.picc=${s.lit}`, `linkI.picc=${s.lit}`);
    const dark = lines(`link.picc=${s.normal}`, `linkI.picc=${s.normal}`);
    code("preset", "link", "codesdown", () => lit);
    code("preset", "link", "codesup", () => dark);
    code("preset", "linkI", "codesdown", () => lit);
    code("preset", "linkI", "codesup", () => lines(dark, `printh 65 ${hex2(pageIndex("preset"))} ${hex2(idOf("preset", "link"))} 00 FF FF FF`));
  }

  // ---- pictures of this script's own, drawn over the sheets ----------------------------------------
  /** One tile in the look of a kind: the art code's own body, in the kind's colour. */
  const kindTile = (c: CanvasRenderingContext2D, r: Rect, kind: KindName, lit: boolean) => {
    const { colour, style } = KINDS[kind];
    const tone = art.parseColour(theme[colour] ?? (colour === "text" ? "#f6ead6" : "#b4dc3c")) as RGB;
    const quiet = mix(surface, tone, QUIET);
    const m = theme.spacing ?? 2;
    const radius = theme.radius ?? 3;
    const body = { x: r.x + m, y: r.y + m, w: r.w - 2 * m, h: r.h - 2 * m };
    ground(c, r);
    if (style === "outline") {
      // The frame of an outline toggle that is off is 62% of the theme's quiet colour: here a quiet shade of the kind's.
      const t: Theme = { ...theme, positive: hex(tone), muted: hex(mix(surface, tone, QUIET / 0.62)) };
      const look = { ...art.defaultLook("toggle", t), label: "", labelLive: true, icon: undefined, variant: "outline", deep: true, tone: "positive" as const };
      art.drawBlock(c, { kind: "toggle", look, theme: t, state: lit ? "on" : "normal", width: r.w, height: r.h }, r.x, r.y);
      return;
    }
    // The plate of a preset tile; lit, the art code frames it in the tile's tone, which here is the kind's colour.
    const t: Theme = { ...theme, accent: hex(tone) };
    const look = { ...art.defaultLook("tile", t), label: "", labelLive: true, icon: undefined, variant: "plate", tone: "accent" as const };
    art.drawBlock(c, { kind: "tile", look, theme: t, state: lit ? "on" : "normal", width: r.w, height: r.h }, r.x, r.y);
    c.save();
    if (lit) {
      // on: a lighter body inside a frame twice as heavy (the art's two pixels, and two more inside them)
      const raised = art.parseColour(theme.raised ?? "#2b241e") as RGB;
      c.fillStyle = hex(mix(raised, tone, 0.16));
      c.fillRect(body.x + 4, body.y + 4, body.w - 8, body.h - 8);
      c.strokeStyle = hex(tone);
      c.lineWidth = 2;
      c.strokeRect(body.x + 3, body.y + 3, body.w - 6, body.h - 6);
    } else {
      // dark: the same frame, quiet (two pixels, on whole pixels)
      c.strokeStyle = hex(quiet);
      c.lineWidth = 2;
      c.beginPath();
      c.roundRect(body.x + 1, body.y + 1, body.w - 2, body.h - 2, Math.max(0, radius - 1));
      c.stroke();
    }
    c.restore();
  };
  /** The page's normal sheet with its eight tiles drawn as a kind. */
  const kindPicture = async (fileName: string, page: string, tiles: string[], kind: KindName, lit: boolean) => {
    const { c } = canvasOf();
    c.drawImage(await loadImage(sheetsOf(page).normal), 0, 0);
    for (const name of tiles) kindTile(c, rectOf(component(page, name)), kind, lit);
    return putOwn(fileName, c);
  };
  const eight = (pattern: string) => [0, 1, 2, 3, 4, 5, 6, 7].map((i) => pattern.replace("%d", String(i)));
  const PIC = {
    mainLoop: await kindPicture("main_loop.png", "main", eight("loop%d"), "loop", false),
    mainLoopLit: await kindPicture("main_loop_lit.png", "main", eight("loop%d"), "loop", true),
    mainRack: await kindPicture("main_rack.png", "main", eight("loop%d"), "rack", false),
    mainRackLit: await kindPicture("main_rack_lit.png", "main", eight("loop%d"), "rack", true),
    viewLoop: await kindPicture("view_loop.png", "perfUser", eight("fs%d"), "loop", false),
    viewLoopLit: await kindPicture("view_loop_lit.png", "perfUser", eight("fs%d"), "loop", true),
    viewRack: await kindPicture("view_rack.png", "perfUser", eight("fs%d"), "rack", false),
    viewRackLit: await kindPicture("view_rack_lit.png", "perfUser", eight("fs%d"), "rack", true),
    assignBg: 0,
  };
  // The background of assign: its normal sheet without PRESET, BANK, FUNC, PICK and MOMENTARY, so that `vis NAME,0`
  // leaves nothing of them on the screen (as message_bg.png does for page message).
  const HIDDEN = ["kS3", "kS4", "kS5", "pickBtn", "mom"];
  {
    const { c } = canvasOf();
    c.drawImage(await loadImage(sheetsOf("assign").normal), 0, 0);
    for (const name of HIDDEN) ground(c, rectOf(component("assign", name)));
    PIC.assignBg = await putOwn("assign_bg.png", c);
  }
  editPage("assign", (p) => ({ ...p, components: p.components.map((comp, i) => (i === 0 ? withValues(comp, { sta: 2, pic: PIC.assignBg }) : comp)) }));
  // flow: its texts show the normal sheet; its background is that sheet without the blocks and their arrows,
  // so that `vis bN,0` leaves nothing of them.
  const F = sheetsOf("flow");
  for (const name of [...[0, 1, 2, 3, 4, 5, 6, 7].map((i) => `b${i}`), "hint", "undoT", "doneT"]) values("flow", name, { picc: F.normal });
  let flowBg: number;
  {
    const { c } = canvasOf();
    c.drawImage(await loadImage(F.normal), 0, 0);
    for (let i = 0; i < 8; i++) ground(c, slot(i));
    flowBg = await putOwn("flow_bg.png", c);
  }
  editPage("flow", (p) => ({ ...p, components: p.components.map((comp, i) => (i === 0 ? withValues(comp, { sta: 2, pic: flowBg }) : comp)) }));

  // ---- what the engine thinks of the result -----------------------------------------------------
  // TWO_LINES: what the block engine holds against the tiles of perfUser, and nothing else: their isbr.
  const twoLines = (page: string, s: { name: string; state: string; differences: { where?: string; what: string }[] }) =>
    page === "perfUser" && s.name === "fs%d" && s.state === "detached" && s.differences.every((d) => d.what === "attribute" && d.where === "isbr");
  const states: string[] = [];
  const known: string[] = [];
  doc.pages.forEach((page, index) => {
    for (const s of checkPage(doc, index, ctx())) {
      if (s.state === "ok") continue;
      if (twoLines(page.name, s)) known.push(`${page.name}.${s.name}: ${s.state}, by its ${s.differences.length} isbr values only (two-line tiles)`);
      else states.push(`${page.name}.${s.name}: ${s.state} ${s.differences.map((d) => d.text).join("; ")}`);
    }
  });
  for (const page of doc.pages) {
    for (const comp of page.components.slice(1)) {
      const attr = (name: string) => comp.attributes.find((a) => a.name === name)?.value;
      const [x, y, w, h] = [attr("x"), attr("y"), attr("w"), attr("h")];
      if (typeof x !== "number" || typeof y !== "number" || typeof w !== "number" || typeof h !== "number") continue;
      if (x < 0 || y < 0 || x + w > 480 || y + h > 272) states.push(`${page.name}.${componentName(comp)} is off the screen`);
    }
  }

  // ---- the fitted fonts, for the firmware: nextion_fonts.h and nextion_fonts.cpp ---------------------
  const files: Record<string, string> = {};
  {
    const head = "// The fitted fonts of TotalControl.HMI. Generated by tools/nextion-hmi/dev/pedal-1.2/views.ts; do not edit by hand.";
    const pair = (name: string, box: { w: number; h: number; where: string }) => `  FIT_${name}_W = ${box.w}, FIT_${name}_H = ${box.h},`.padEnd(54) + `// ${box.where}`;
    const h = [
      head,
      `// ${FIT_FAMILY} Bold at ${FIT.length} heights (${FIT.map((f) => f.name).join(", ")}). A tile's text is drawn in the largest of them`,
      "// in which it fits the tile's box: narrower than the box's width by the widths below, not taller than its height.",
      "#pragma once",
      "#include <stdint.h>",
      "",
      "// One entry per fitted font, smallest first.",
      "struct NextionFitFont {",
      "  uint8_t id;          // the font's number in the display project",
      "  uint8_t height;      // pixels",
      "  uint8_t widths[95];  // advance of each character 0x20..0x7E, as the display draws it",
      "};",
      "extern const NextionFitFont FIT_FONTS[];",
      `const uint8_t FIT_FONT_COUNT = ${FIT.length};`,
      "",
      "// The box a text may fill, per kind of tile: inner width and height in pixels.",
      "// One pair per place the firmware fits a text.",
      "enum : uint16_t {",
      pair("MAIN_PRESET", BOXES.MAIN_PRESET),
      pair("MAIN_BANK", BOXES.MAIN_BANK),
      pair("LOOPS_TILE", BOXES.LOOPS_TILE),
      pair("LOOPS_HALF", BOXES.LOOPS_HALF),
      pair("RACK_TILE", BOXES.RACK_TILE),
      pair("VIEW_TILE", BOXES.VIEW_TILE),
      `  FIT_VIEW_LINE_H = ${VIEW_LINE_H},`.padEnd(54) + "// perfUser fs0..fs7, each of two lines",
      "};",
      "",
    ];
    const row = (widths: number[]) => {
      const out: string[] = [];
      for (let i = 0; i < widths.length; i += 16) out.push("     " + widths.slice(i, i + 16).map((w) => String(w).padStart(2)).join(", "));
      return out.join(",\n");
    };
    const cpp = [
      head,
      "// Each row of widths is 16 characters, from 0x20 (space) on.",
      '#include "nextion_fonts.h"',
      "",
      "const NextionFitFont FIT_FONTS[] = {",
      ...FIT.map((f, i) => `  // ${f.name}\n  { ${f.id}, ${f.height}, {\n${row(FIT_WIDTHS[i])} } },`),
      "};",
      "",
    ];
    files["nextion_fonts.h"] = btoa(h.join("\n"));
    files["nextion_fonts.cpp"] = btoa(cpp.join("\n"));
  }

  // ---- screenshots -----------------------------------------------------------------------------------
  const images: PictureImages = new Map();
  for (const picture of project.pictures) {
    const bitmap = await loadImage(picture.id);
    const { canvas, c } = canvasOf(bitmap.width, bitmap.height);
    c.drawImage(bitmap, 0, 0);
    images.set(picture.id, canvas);
  }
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
  /** The named components (all, without `only`) showing the lit sheet in place of the normal one. */
  const relit = (page: DisplayPage, from: number, to: number, only?: string[]): DisplayPage => ({
    ...page,
    components: page.components.map((comp, i) => {
      if (i === 0 || (only && !only.includes(componentName(comp)))) return comp;
      const v: Record<string, number> = {};
      for (const a of comp.attributes) if (PICS.test(a.name) && a.value === from) v[a.name] = to;
      return Object.keys(v).length ? withValues(comp, v) : comp;
    }),
  });
  /** What the firmware sends: `NAME.picc=N`. */
  const piccs = (page: DisplayPage, p: Record<string, number>): DisplayPage => ({
    ...page,
    components: page.components.map((comp, i) => (i > 0 && componentName(comp) in p ? withValues(comp, { picc: p[componentName(comp)] }) : comp)),
  });
  const texts = (page: DisplayPage, t: Record<string, string>): DisplayPage => ({
    ...page,
    components: page.components.map((comp, i) => (i > 0 && componentName(comp) in t ? withValues(comp, { txt: t[componentName(comp)] }) : comp)),
  });
  /** What the firmware sends for a tile: the text, in the largest fitted font it fits its box in. */
  const fitted = (page: DisplayPage, t: Record<string, string>, box: (name: string) => { w: number; h: number } | "lines"): DisplayPage => ({
    ...page,
    components: page.components.map((comp, i) => {
      const name = componentName(comp);
      if (i === 0 || !(name in t)) return comp;
      const b = box(name);
      return withValues(comp, { txt: t[name], font: (b === "lines" ? fitLines(t[name]) : fit(t[name], b)).id });
    }),
  });
  /** `vis NAME,0`. */
  const hidden = (page: DisplayPage, names: string[]): DisplayPage => ({ ...page, components: page.components.filter((comp, i) => i === 0 || !names.includes(componentName(comp))) });
  const pageOf = (name: string) => doc.pages[pageIndex(name)];

  const SHOTS: [string, string][] = [
    ["00-main", "main"],
    ["01-menu", "menu"],
    ["02-presets", "presets"],
    ["03-preset", "preset"],
    ["04-message", "message"],
    ["06-rack", "rack"],
    ["07-loopNames", "loopNames"],
    ["08-midi", "midi"],
    ["09-tempo", "tempo"],
    ["10-device", "device"],
    ["13-perfLoops", "perfLoops"],
    ["15-types", "types"],
    ["14-perfRack", "perfRack"],
    ["16-pick", "pick"],
    ["18-perfUser", "perfUser"],
    ["19-assign", "assign"],
    ["20-flow", "flow"],
  ];
  for (const [file, name] of SHOTS) {
    const { normal, lit } = sheetsOf(name);
    shoot(`${file}.png`, pageOf(name));
    shoot(`${file}-lit.png`, relit(pageOf(name), normal, lit));
  }
  const M = sheetsOf("main");
  const U = sheetsOf("perfUser");
  const A = sheetsOf("assign");
  const L = sheetsOf("perfLoops");
  const R = sheetsOf("perfRack");
  const mainBox = (name: string) => (name === "pInf1" ? BOXES.MAIN_BANK : BOXES.MAIN_PRESET);
  const loopsBox = (name: string) => (name === "fs7" || name === "fs7s2" ? BOXES.LOOPS_HALF : BOXES.LOOPS_TILE);
  const LOOP_NAMES = { r0: "COMP", r1: "DRIVE", r2: "FUZZ", r3: "CHORUS", r4: "DELAY", r5: "REVERB", r6: "TREM", r7: "CLEAN", r8: "LEAD" };
  // main in a song: CHORUS is the active preset, DRIVE is linked to a loop that is on, CRUNCH to a rack preset that is off.
  {
    let m = fitted(pageOf("main"), { pInf1: "NEW SONG", loop0: "INTRO", loop1: "VERSE", loop2: "CHORUS", loop3: "DRIVE", loop4: "BRIDGE", loop5: "SOLO", loop6: "CRUNCH", loop7: "OUTRO" }, mainBox);
    m = texts(m, { pInf0: "04", pInf2: "120", ...LOOP_NAMES });
    m = relit(m, M.normal, M.lit, ["loop2", "r0", "r1", "r4", "r7"]);
    m = piccs(m, { loop3: PIC.mainLoopLit, loop6: PIC.mainRack });
    shoot("00-main-demo.png", m);
    // every look side by side
    let all = fitted(pageOf("main"), { pInf1: "HUMBUCKR", loop0: "PRESET", loop1: "LOOP", loop2: "RACK", loop3: "A", loop4: "PRESET", loop5: "LOOP", loop6: "RACK", loop7: "L1" }, mainBox);
    all = texts(all, { pInf0: "15", pInf2: "240" });
    all = piccs(all, { loop1: PIC.mainLoop, loop2: PIC.mainRack, loop4: M.lit, loop5: PIC.mainLoopLit, loop6: PIC.mainRackLit });
    shoot("00-main-kinds.png", all);
  }
  // perfLoops in a song, and perfRack.
  {
    let l = fitted(pageOf("perfLoops"), { fs0: "COMP", fs1: "DRIVE", fs2: "FUZZ", fs3: "CHORUS", fs4: "DELAY", fs5: "REVERB", fs6: "TREM", fs7: "CLEAN", fs7s2: "LEAD" }, loopsBox);
    l = relit(l, L.normal, L.lit, ["fs0", "fs1", "fs4", "fs7", "save"]);
    shoot("13-perfLoops-demo.png", l);
    let r = fitted(pageOf("perfRack"), { fs0: "CLEAN", fs1: "CRUNCH", fs2: "LEAD", fs3: "SOLO", fs4: "AMBIENT", fs5: "FUNK", fs6: "CRUNCH 2", fs7: "015" }, () => BOXES.RACK_TILE);
    r = texts(r, { pageT: "008-015", loopsT: "1 2 4 S1" });
    r = relit(r, R.normal, R.lit, ["fs2"]);
    shoot("14-perfRack-demo.png", r);
  }
  // A view in a song: four parts of the song above; two loops, a rack preset and Save below.
  {
    let u = fitted(pageOf("perfUser"), { fs0: "INTRO", fs1: "VERSE", fs2: "CHORUS", fs3: "SOLO", fs4: "DRIVE", fs5: "DELAY", fs6: "CRUNCH", fs7: "SAVE\r\nB04 A" }, () => "lines");
    u = texts(u, { bankT: "04 NEW SONG", loopsT: "1 2 S1", viewT: "VIEW 1" });
    u = relit(u, U.normal, U.lit, ["fs1"]);
    u = piccs(u, { fs4: PIC.viewLoopLit, fs5: PIC.viewLoop, fs6: PIC.viewRackLit });
    shoot("18-perfUser-demo.png", u);
    let kinds = fitted(pageOf("perfUser"), { fs0: "PRESET", fs1: "LOOP", fs2: "RACK", fs3: "A", fs4: "PRESET", fs5: "LOOP", fs6: "RACK", fs7: "L1" }, () => "lines");
    kinds = texts(kinds, { viewT: "VIEW 3" });
    kinds = relit(kinds, U.normal, U.lit, ["fs4", "edit"]);
    kinds = piccs(kinds, { fs1: PIC.viewLoop, fs2: PIC.viewRack, fs5: PIC.viewLoopLit, fs6: PIC.viewRackLit });
    shoot("18-perfUser-kinds.png", kinds);
    // function tiles on two lines, plain look; lit while held
    let two = fitted(pageOf("perfUser"), { fs0: "BANK\r\n-", fs1: "BANK\r\n+", fs2: "TAP\r\n120", fs3: "SAVE\r\nB04 A", fs4: "SAVED", fs5: "SAVE", fs6: "HUMBUCKR\r\nDOWNTOWN", fs7: "PRESETS" }, () => "lines");
    two = relit(two, U.normal, U.lit, ["fs3"]);
    shoot("18-perfUser-two-lines.png", two);
  }
  // assign for a link to a loop: PRESET, BANK, FUNC and PICK hidden, MOMENTARY alone in the bottom row.
  {
    let a = texts(pageOf("assign"), { topF0: "B04 A", tgtT: "3 DRIVE" });
    a = relit(a, A.normal, A.lit, ["kS1", "mom"]);
    shoot("19-assign-link.png", hidden(a, ["kS3", "kS4", "kS5", "pickBtn"]));
    // a preset in a slot of a view: PICK alone
    let v = texts(pageOf("assign"), { topF0: "VIEW 2 SW 5", tgtT: "B04 A OVERDRIV" });
    v = relit(v, A.normal, A.lit, ["kS3"]);
    shoot("19-assign-view.png", hidden(v, ["mom"]));
    // a rack preset: both
    let r = texts(pageOf("assign"), { topF0: "VIEW 2 SW 7", tgtT: "012 CRUNCH" });
    r = relit(r, A.normal, A.lit, ["kS2"]);
    shoot("x-assign-rack.png", r);
    // a function: neither
    let f = texts(pageOf("assign"), { topF0: "VIEW 1 SW 8", tgtT: "TAP TEMPO" });
    f = relit(f, A.normal, A.lit, ["kS5"]);
    shoot("x-assign-func.png", hidden(f, ["pickBtn", "mom"]));
    shoot("x-assign-hidden.png", hidden(pageOf("assign"), HIDDEN));
  }
  // device with the settings a pedal has
  {
    const D = sheetsOf("device");
    shoot("x-device-long.png", relit(texts(pageOf("device"), { brightT: "100", lpressT: "1500", dtapT: "600", about: "Firmware 1.2" }), D.lit, D.normal, ["pairs"]));
  }
  // The flow editor: as it loads; with a flow of four and the empty block selected; full, with a touched block selected.
  {
    const blocks = (count: number) => [0, 1, 2, 3, 4, 5, 6, 7].filter((i) => i >= count).map((i) => `b${i}`);
    shoot("20-flow-loaded.png", texts(hidden(pageOf("flow"), blocks(0)), { hint: "" }));
    let d = texts(pageOf("flow"), { b0: "PRESETS", b1: "VIEW 3", b2: "LOOPS", b3: "RACK", b4: "", hint: "PICK WHAT COMES NEXT" });
    d = relit(d, F.normal, F.lit, ["b4"]);
    shoot("20-flow-demo.png", hidden(d, blocks(5)));
    let first = texts(pageOf("flow"), { b0: "PRESETS", b1: "", hint: "PICK WHAT COMES NEXT" });
    first = relit(first, F.normal, F.lit, ["b1"]);
    shoot("x-flow-first.png", hidden(first, blocks(2)));
    let full = texts(pageOf("flow"), { b0: "PRESETS", b1: "LOOPS", b2: "PRESETS", b3: "RACK", b4: "VIEW 1", b5: "VIEW 2", b6: "VIEW 3", b7: "LOOPS", hint: "PICK A VIEW FOR THIS BLOCK", undoT: "", doneT: "" });
    full = relit(full, F.normal, F.lit, ["b5", "fs2"]);
    shoot("x-flow-full.png", full);
  }
  // The names the fit is proved with, from the shortest to the widest, on each kind of tile.
  {
    const PROOF = ["L1", "LEAD", "DRIVE", "CRUNCH 2", "HUMBUCKR", "DOWNTOWN", "WWWWWWWW", "Wgjpqy"];
    const named = (pattern: string, count: number) => Object.fromEntries(PROOF.slice(0, count).map((n, i) => [pattern.replace("%d", String(i)), n]));
    let m = fitted(pageOf("main"), { ...named("loop%d", 8), pInf1: "HUMBUCKR" }, mainBox);
    m = texts(m, { pInf0: "15", pInf2: "240", r0: "HUMBUCKR", r1: "DOWNTOWN", r2: "NEW SONG", r3: "WHAMMY 2", r4: "COMPRESS", r5: "OVERDRIV", r6: "AMBIENCE", r7: "MMMMMMMM", r8: "CHORUS 2" });
    m = relit(m, M.normal, M.lit, ["loop0", "r0", "r1", "r5", "save"]);
    m = piccs(m, { loop1: PIC.mainLoopLit, loop2: PIC.mainRackLit, loop5: PIC.mainLoop, loop4: PIC.mainRack });
    shoot("x-main-long.png", m);
    let l = fitted(pageOf("perfLoops"), { ...named("fs%d", 7), fs7: "HUMBUCKR", fs7s2: "DOWNTOWN" }, loopsBox);
    l = relit(l, L.normal, L.lit, ["fs0", "fs4", "fs7s2", "save"]);
    shoot("x-perfLoops-long.png", l);
    let r = fitted(pageOf("perfRack"), named("fs%d", 8), () => BOXES.RACK_TILE);
    r = texts(r, { loopsT: "1 2 3 4 5 6 7 S1 S2", pageT: "120-127" });
    r = relit(r, R.normal, R.lit, ["fs4"]);
    shoot("x-perfRack-long.png", r);
    let u = fitted(pageOf("perfUser"), { ...named("fs%d", 8), fs7: "SAVE\r\nB15 H" }, () => "lines");
    u = texts(u, { bankT: "15 HUMBUCKR", loopsT: "1 2 3 4 5 6 7 S1 S2", viewT: "VIEW 3" });
    u = relit(u, U.normal, U.lit, ["fs2", "edit"]);
    u = piccs(u, { fs0: PIC.viewLoopLit, fs1: PIC.viewRackLit, fs4: PIC.viewLoop, fs5: PIC.viewRack });
    shoot("x-perfUser-long.png", u);
    const WIDE = ["HUMBUCKR", "WHAMMY 2", "NEW SONG", "DOWNTOWN", "COMPRESS", "OVERDRIV", "AMBIENCE", "MMMMMMMM", "CHORUS 2"];
    const wide = (pattern: string, count: number) => Object.fromEntries(WIDE.slice(0, count).map((n, i) => [pattern.replace("%d", String(i)), n]));
    const K = sheetsOf("pick");
    shoot("x-pick-long.png", relit(texts(pageOf("pick"), { ...wide("p%d", 8), topF0: "RACK PRESET", bankT: "120-127", bankName: "" }), K.normal, K.lit, ["p1"]));
    const P = sheetsOf("preset");
    let p = texts(pageOf("preset"), { link: "LOOP 3 HUMBUCK", topF0: "B15 H", pname: "HUMBUCKR", tname: "DOWNTOWN", msg0: "DELAY 1270ms" });
    shoot("x-preset-long.png", p);
    p = texts(pageOf("preset"), { link: "RACK 012", topF0: "B04 A", topF1: "EDITED" });
    shoot("x-preset-link-lit.png", relit(p, P.normal, P.lit, ["link", "linkI"]));
    shoot("x-loopNames-long.png", texts(pageOf("loopNames"), wide("ln%d", 9)));
    // assign and message as they load: the hideable parts hidden, the values blank
    shoot("19-assign-loaded.png", texts(hidden(pageOf("assign"), HIDDEN), { tgtT: "" }));
    shoot("04-message-loaded.png", texts(hidden(pageOf("message"), ["omni", "omniT", "loopsBtn", "loopsT"]), { numT: "", valT: "", chanT: "", numL: "", valL: "" }));
  }

  // ---- save -----------------------------------------------------------------------------------------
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
      for (const s of checkPage(after, index, ctx2)) {
        if (s.state !== "ok" && !twoLines(page.name, s)) states.push(`after save: ${page.name}.${s.name}: ${s.state} ${s.differences.map((d) => d.text).join("; ")}`);
      }
    });
    log.push(...answer.changes.slice(0, 80));
  }
  return {
    session: saved,
    files,
    log,
    states,
    known,
    idChanges,
    warnings,
    own: { ...PIC, flowUnder: FLOW_UNDER.normal, flowUnderLit: FLOW_UNDER.lit, flowBg, loopsUnder },
    fit: FIT.map((f, i) => ({ ...f, HUMBUCKR: widthIn(i, "HUMBUCKR"), DOWNTOWN: widthIn(i, "DOWNTOWN"), WWWWWWWW: widthIn(i, "WWWWWWWW"), L1: widthIn(i, "L1"), LEAD: widthIn(i, "LEAD"), DRIVE: widthIn(i, "DRIVE"), "CRUNCH 2": widthIn(i, "CRUNCH 2") })),
    boxes: { ...BOXES, VIEW_LINE_H },
    sheets: { main: M, flow: F, preset: sheetsOf("preset"), device: sheetsOf("device"), perfLoops: sheetsOf("perfLoops"), perfRack: sheetsOf("perfRack"), perfUser: U, assign: A },
    pictures: project.pictures.map((p) => `${p.id} ${p.fileName}`),
  };
};
