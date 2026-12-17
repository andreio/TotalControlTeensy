// Total Control 1.5: the Looper view. The NAMplifire's looper (its firmware 1.5) from Total Control's
// footswitches, on a performance page of its own. Made with the pane's block engine and the real art code in
// headless Chrome; run through driver.mjs, as the scripts of pedal-1.2 to pedal-1.4:
//
//   WEB_EDITOR=~/projects/totalcontrol HMI_SERVER=http://127.0.0.1:8597 HTTP_PORT=5297 \
//     node driver.mjs looper.ts IN.HMI OUT_DIR ['{"save":false}']
//
// It can be run again on its own result: every step says what the page should hold. No existing page, component,
// picture or font changes its id; the page, its components and its pictures are appended.
//
// What it makes:
// - page 24 `perfLooper`, laid out as the other view pages: the eight switch tiles (`fs0`-`fs7`, 120 x 117, two
//   lines as on perfUser) and one strip of 38 px between the rows: the looper's state in the largest font that
//   fits (`stateT`; a touch goes on in the flow, as `viewT` on the other view pages), the playback's place in
//   the loop (`posBar`, a progress bar), its place and the loop's length as m:ss.t (`timeT`), EDIT (`edit`, id
//   13, appended later: switches 2-4 are slots, set as a user view's are) and menu. The tiles are outline
//   toggles, as on perfLoops: dark, or lit (an orange frame around a deep orange body).
// - assign's background (`assign_bg.png`, 52) again, without LOOP and RACK too: a slot of the Looper view offers
//   NONE, NAM BLOCK and NAM PRESET only, so the firmware hides the others. Run after pedal-1.4/nam.ts, which
//   draws it with them.
// - pictures of its own, the page's normal sheet with every tile in another look, as the pedal's LOOP and UNDO
//   lights are: red (`looper_red.png`: recording; UNDO undone), yellow (`looper_yellow.png`: playing; an undo
//   offered), red and yellow (`looper_dub.png`: overdubbing, or a provisional press; the tile cut corner to
//   corner) and a yellow frame around the dark tile (`looper_stop.png`: stopped).
import { DisplayComponent, DisplayPage, DisplayProject, getCatalog, getProjectFile, openProject, pictureUrl, putPicture, saveProject } from "@pane/api";
import { Doc, docOf, newPage, pagesToSave, renamedPage } from "@pane/document";
import { componentName, rectOf, withValues } from "@pane/model";
import { addBlock, artRequest, assertIdsStable, BlockSpec, checkPage, findBlock, moveBlock, readPageBlocks, updateBlock } from "@pane/blocks";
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

const base64 = (bytes: Uint8Array | Uint8ClampedArray) => {
  let text = "";
  for (let i = 0; i < bytes.length; i += 0x8000) text += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
  return btoa(text);
};

// ---- the layout --------------------------------------------------------------------------------------------
const PAGE = "perfLooper";
const PAGE_ID = 24;
const TILE = { w: 120, h: 117 };
const STRIP = { y: 117, h: 38 };
// Since EDIT came (switches 2-4 are slots): the state 146 (NO NAMPLIFIRE still in dinc31), the bar 106, the time
// 136 as before (9:59.9 / 9:59.9 is 131 px of dinc31), EDIT 44, menu 48.
const STATE_T = { x: 0, y: STRIP.y, w: 146, h: STRIP.h };
const POS_BAR = { x: 146, y: STRIP.y, w: 106, h: STRIP.h };
const TIME_T = { x: 252, y: STRIP.y, w: 136, h: STRIP.h };
const EDIT = { x: 388, y: STRIP.y, w: 44, h: STRIP.h };
const MENU = { x: 432, y: STRIP.y, w: 48, h: STRIP.h };
// assign: the types a slot of the Looper view doesn't offer, and the parts the firmware hides for a link, are hidden
// there; the background has none of them drawn.
const ASSIGN_HIDDEN = ["kS1", "kS2", "kS3", "kS4", "kS5", "kS6", "kS7", "kS8", "pickBtn", "mom"];
// The tiles' design texts: what the switches are in the view (2-4 have nothing).
const TILE_TEXTS = ["CLEAR", "", "", "", "LOOP", "STOP", "RESTART", "UNDO"];
// The firmware's fitted fonts (nextion_fonts.h): the tiles as on perfUser (FIT_VIEW_TILE, FIT_VIEW_LINE_H), the
// state as large as the strip allows.
const FIT_HEIGHTS = [24, 31, 37, 44, 54, 66, 80, 108];
const BOX = { w: TILE.w - 14, h: TILE.h - 8, lineH: Math.floor((TILE.h - 8) / 2) };
const STATE_BOX = { w: STATE_T.w - 4, h: STATE_T.h - 1 };
// Text colours (RGB565) the firmware sends.
const CREAM = 63322;
const MUTED = 42161;
const ORANGE = 64325;
const RED = 63943; // the theme's danger, #ff3b3b
const YELLOW = 65030; // its warning, #ffc233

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
  const FONT = { dinc31: fontId("dinc31"), dinc37: fontId("dinc37"), dinc44: fontId("dinc44") };

  const before = docOf(project);
  let doc: Doc = before;
  const ctx = () => blockContext(project, catalog, doc);
  const hasPage = (name: string) => doc.pages.some((p) => p.name === name);
  const pageIndex = (name: string) => {
    const i = doc.pages.findIndex((p) => p.name === name);
    if (i < 0) throw new Error("no page " + name);
    return i;
  };

  // ---- helpers (as in pedal-1.3/amplifire.ts and pedal-1.4/nam.ts) ----------------------------------------------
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
      if (at !== id) throw new Error(`${page}.${name} is id ${at}, the contract says ${id}: ${doc.pages[pageIndex(page)].components.map((c, i) => `${i} ${componentName(c)}`).join(", ")}`);
    }
  };
  const tiles = Array.from({ length: 8 }, (_, i) => `fs${i}`);

  // ======================= page 24 perfLooper: the Looper view ====================================================
  addPage(PAGE);
  if (pageIndex(PAGE) !== PAGE_ID) throw new Error(`${PAGE} is page ${pageIndex(PAGE)}, the contract says ${PAGE_ID}`);
  // The tiles first, so that they are ids 1-8 as on the other view pages' order (switch 1 first).
  ensure(
    PAGE,
    {
      name: "fs%d",
      kind: "toggle",
      look: { label: "", labelLive: true, variant: "outline", deep: true, tone: "accent" },
      stateBy: "firmware",
      firmware: ["state", "label"],
      report: "release",
      // The design font, until the firmware sends the fitted one: every design text fits it on one line.
      font: FONT.dinc44,
      textLength: 16,
      repeat: { count: 8, cols: 4, gapX: 0, gapY: STRIP.h, texts: TILE_TEXTS },
    },
    { x: 0, y: 0, w: TILE.w, h: TILE.h }
  );
  ensure(PAGE, { name: "stateT", kind: "tile", look: { label: "LOOPER", labelLive: true, ink: "tone" }, firmware: ["label"], report: "release", font: FONT.dinc37, textLength: 16 }, STATE_T);
  ensure(PAGE, { name: "posBar", kind: "meter", art: "own", look: { label: "", variant: "bar", tone: "warning" }, firmware: ["value"] }, POS_BAR);
  ensure(PAGE, { name: "timeT", kind: "tile", look: { label: "", labelLive: true }, firmware: ["label"], report: "none", font: FONT.dinc31, textLength: 16 }, TIME_T);
  ensure(PAGE, { name: "menu", kind: "button", look: { icon: "menu", label: "", variant: "tonal" }, report: "none" }, MENU);
  code(PAGE, "menu", "codesup", withLine("page menu"));
  // EDIT, as on perfUser: on, a touch on the tile of switch 2, 3 or 4 assigns that slot.
  ensure(PAGE, { name: "edit", kind: "toggle", look: { icon: "edit", label: "", tone: "accent", variant: "outline" }, stateBy: "firmware", firmware: ["state"], report: "release" }, EDIT);
  values(PAGE, "posBar", { val: 0 });
  // Menu's Back and the setup pages' Home come back here (`page sys1`).
  pageCode(PAGE, "codesloadend", () => `sys1=${PAGE_ID}\nsendme`);
  expectIds(PAGE, { fs0: 1, fs7: 8, stateT: 9, posBar: 10, timeT: 11, menu: 12, edit: 13 });

  assertIdsStable(before, doc, {});
  for (const comp of doc.pages[pageIndex(PAGE)].components.slice(1)) {
    const r = rectOf(comp);
    if (r.x < 0 || r.y < 0 || r.x + r.w > 480 || r.y + r.h > 272) throw new Error(`${PAGE}.${componentName(comp)} leaves the screen: ${JSON.stringify(r)}`);
  }

  // ---- the sheets and the bar's pictures ----------------------------------------------------------------------
  const made = await materialiseOnServer(doc, project, catalog);
  project = made.project;
  doc = made.doc;
  log.push(...made.put.map((p) => `picture ${p.id} ${p.fileName} ${p.replaced ? "replaced" : "added"}`), ...made.notes);
  const sheetsOf = (page: string) => {
    const record = readPageBlocks(doc.pages[pageIndex(page)]).record;
    if (record.sheets?.normal === undefined || record.sheets?.lit === undefined) throw new Error("no sheets on " + page);
    return { normal: record.sheets.normal, lit: record.sheets.lit };
  };
  // Two lines, as on perfUser ("RESTART" over "+DUB"): the block engine knows one line only, so it shows these
  // eight as changed by hand. Set once the sheets have their numbers: a part changed by hand before is left
  // without its picture.
  for (const name of tiles) values(PAGE, name, { isbr: 1, txt_maxl: 16, picc: sheetsOf(PAGE).normal });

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
  /** A block's art at a place, as the sheets have it. */
  const drawArt = (c: CanvasRenderingContext2D, spec: Spec, state: "normal" | "on", r: Rect) => {
    art.drawBlock(c, artRequest({ art: "sheet", parts: {}, ...spec } as BlockSpec, state, { w: r.w, h: r.h }, ctx()), r.x, r.y);
  };
  type Tone = "danger" | "warning";
  const toggle = (tone: Tone): Spec => ({ name: "fs0", kind: "toggle", look: { label: "", labelLive: true, variant: "outline", deep: true, tone } });
  // Where the frame ends inside the tile: the block's margin (the theme's spacing, 2) and the outline's 2 px.
  const FRAME = 4;
  // The body of a lit tile in the light's colour, part of the way from the page's ground: the pedal's red and
  // yellow read from standing height, and the cream names stay readable on them (contrast about 6 on red and 4
  // on yellow; on the outline toggle's own deep shade the colours were too dark to tell apart from a distance).
  const hex = (text: string | undefined, fallback: string) => {
    const v = /^#([0-9a-f]{6})$/i.exec(text ?? "")?.[1] ?? fallback.slice(1);
    return [0, 2, 4].map((i) => parseInt(v.slice(i, i + 2), 16));
  };
  const mixed = (a: number[], b: number[], t: number) => `rgb(${a.map((v, i) => Math.round(v + (b[i] - v) * t)).join(",")})`;
  const surface = hex(theme.surface, "#16120f");
  const BODY: Record<Tone, string> = { danger: mixed(surface, hex(theme.danger, "#ff3b3b"), 0.6), warning: mixed(surface, hex(theme.warning, "#ffc233"), 0.5) };
  /** The lit tile of a colour: the outline toggle's frame and glow, the body in the colour. */
  const litTile = (c: CanvasRenderingContext2D, tone: Tone, r: Rect) => {
    drawArt(c, toggle(tone), "on", r);
    c.fillStyle = BODY[tone];
    c.beginPath();
    c.roundRect(r.x + FRAME, r.y + FRAME, r.w - 2 * FRAME, r.h - 2 * FRAME, 1);
    c.fill();
  };
  type Look = "red" | "yellow" | "dub" | "stop";
  /** A tile in one of the looks of the pedal's LOOP and UNDO lights. */
  const drawLook = (c: CanvasRenderingContext2D, look: Look, r: Rect) => {
    ground(c, r);
    if (look === "red" || look === "dub") litTile(c, "danger", r);
    if (look === "yellow") litTile(c, "warning", r);
    if (look === "dub") {
      // Red above the line from the bottom left corner to the top right one, yellow below it.
      c.save();
      c.beginPath();
      c.moveTo(r.x, r.y + r.h);
      c.lineTo(r.x + r.w, r.y);
      c.lineTo(r.x + r.w, r.y + r.h);
      c.closePath();
      c.clip();
      ground(c, r);
      litTile(c, "warning", r);
      c.restore();
    }
    if (look === "stop") {
      // The dark tile, with the yellow tile's frame round it.
      drawArt(c, toggle("warning"), "normal", r);
      const inset = FRAME;
      c.save();
      c.beginPath();
      c.rect(r.x, r.y, r.w, r.h);
      c.rect(r.x + inset, r.y + inset, r.w - 2 * inset, r.h - 2 * inset);
      c.clip("evenodd");
      ground(c, r);
      drawArt(c, toggle("warning"), "on", r);
      c.restore();
    }
  };
  const lookPicture = async (look: Look) => {
    const { c } = canvasOf();
    c.drawImage(await loadImage(sheetsOf(PAGE).normal), 0, 0);
    for (const name of tiles) drawLook(c, look, rectOf(component(PAGE, name)));
    return putOwn(`looper_${look}.png`, c);
  };
  const own = { red: await lookPicture("red"), yellow: await lookPicture("yellow"), dub: await lookPicture("dub"), stop: await lookPicture("stop") };
  // assign's background (52, made by pedal-1.4/nam.ts without kS3-kS8, PICK and MOMENTARY): since the Looper view's
  // slots offer NONE, NAM BLOCK and NAM PRESET only, LOOP and RACK hide too, so they go from it as well.
  const assignBg = await (async () => {
    const { c } = canvasOf();
    c.drawImage(await loadImage(sheetsOf("assign").normal), 0, 0);
    for (const name of ASSIGN_HIDDEN) ground(c, rectOf(component("assign", name)));
    return putOwn("assign_bg.png", c);
  })();
  const assignPage = doc.pages[pageIndex("assign")].components[0];
  if (assignPage.attributes.find((a) => a.name === "pic")?.value !== assignBg) throw new Error("assign's background is not picture " + assignBg);

  // ---- what the engine thinks of the result ------------------------------------------------------------------
  const states: string[] = [];
  doc.pages.forEach((page, index) => {
    for (const s of checkPage(doc, index, ctx())) if (s.state !== "ok") states.push(`${page.name}.${s.name}: ${s.state} ${s.differences.map((d) => d.text).join("; ")}`);
  });

  // ---- the fitted fonts, as the firmware chooses them --------------------------------------------------------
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
  const FIT = FIT_HEIGHTS.map((height) => ({ id: fontId(`dinc${height}`), height }));
  const advances = (id: number): number[] => {
    const font = project.fonts.find((f) => f.id === id);
    const atlas = font && store.atlas(font);
    if (!atlas) throw new Error("no glyphs of font " + id);
    return Array.from({ length: 95 }, (_, i) => atlas.glyphs[0x20 + i]?.advance ?? 0);
  };
  const WIDTHS = FIT.map((f) => advances(f.id));
  const widthIn = (index: number, text: string) => [...text].reduce((sum, ch) => sum + (WIDTHS[index][ch.charCodeAt(0) - 0x20] ?? WIDTHS[index][0]), 0);
  /** The largest fitted font in which every line fits the box; the smallest if none. */
  const fit = (text: string, box: { w: number; h: number; lineH?: number }) => {
    const lines = text.split("\r\n");
    for (let i = FIT.length - 1; i >= 0; i--) {
      if (FIT[i].height <= (lines.length > 1 ? box.lineH ?? 0 : box.h) && lines.every((l) => widthIn(i, l) <= box.w)) return FIT[i].id;
    }
    return FIT[0].id;
  };

  // ---- screenshots -------------------------------------------------------------------------------------------
  const files: Record<string, string> = {};
  const fontProvider = (id: number) => {
    const font = project.fonts.find((f) => f.id === id);
    return font ? store.atlas(font) : undefined;
  };
  const shoot = (name: string, page: DisplayPage) => {
    const { canvas, c } = canvasOf();
    drawPage(c, page, 480, 272, images, project.fonts, { fontProvider, hints: false });
    files[name] = canvas.toDataURL("image/png").split(",")[1];
  };
  const set = (page: DisplayPage, name: string, v: Record<string, number | string>): DisplayPage => ({
    ...page,
    components: page.components.map((comp, i) => (i > 0 && componentName(comp) === name ? withValues(comp, v) : comp)),
  });
  const pageOf = (name: string) => doc.pages[pageIndex(name)];
  const S = sheetsOf(PAGE);
  const PICTURE: Record<string, number> = { dark: S.normal, lit: S.lit, ...own };
  type Tile = { text: string; look?: string; dim?: boolean };
  type Shown = { tiles: Tile[]; state: string; stateColour: number; time: string; bar: number };
  /** Two lines as the firmware sends them (tile_text.cpp): the shorter one moved to the middle with spaces. */
  const centred = (text: string, font: number) => {
    const lines = text.split("\r\n");
    if (lines.length < 2) return text;
    const index = FIT.findIndex((f) => f.id === font);
    const [a, b] = lines.map((l) => widthIn(index, l));
    const spaces = Math.floor(Math.abs(a - b) / 2 / WIDTHS[index][0]);
    if (!spaces || text.length + spaces > 16) return text;
    const pad = " ".repeat(spaces);
    return a < b ? pad + lines[0] + "\r\n" + lines[1] : lines[0] + "\r\n" + pad + lines[1];
  };
  /** The page as the firmware fills it: each tile's font, text, look and colour; the strip. */
  const filled = (s: Shown): DisplayPage => {
    let page = pageOf(PAGE);
    s.tiles.forEach((tile, i) => {
      const font = fit(tile.text, BOX);
      page = set(page, `fs${i}`, { font, txt: centred(tile.text, font), picc: PICTURE[tile.look ?? "dark"], pco: tile.dim ? MUTED : CREAM });
    });
    page = set(page, "stateT", { font: fit(s.state, STATE_BOX), txt: s.state, pco: s.stateColour });
    page = set(page, "timeT", { txt: s.time });
    return set(page, "posBar", { val: s.bar });
  };
  const RESTART = "RESTART\r\n+DUB";
  // Switches 2-4 assigned: a NAMplifire preset (the pedal's: lit), a block that is on (lit), one that is off. Without a
  // link the same, dark, the preset without its name.
  const view = (loop: string | undefined, undo: { text: string; look?: string }, dim: { stop?: boolean; restart?: boolean; all?: boolean }, clearLit = false): Tile[] => [
    { text: "CLEAR", look: clearLit ? "lit" : undefined, dim: dim.all },
    { text: dim.all ? "012" : "012 LEAD", look: dim.all ? undefined : "lit" },
    { text: "DELAY", look: dim.all ? undefined : "lit" },
    { text: "REVERB" },
    { text: "LOOP", look: loop, dim: dim.all },
    { text: "STOP", dim: dim.all || dim.stop },
    { text: RESTART, dim: dim.all || dim.restart },
    { text: undo.text, look: undo.look, dim: dim.all },
  ];
  shoot("24-perfLooper-loaded.png", pageOf(PAGE));
  shoot("24-perfLooper-none.png", filled({ tiles: view(undefined, { text: "UNDO" }, { all: true }), state: "NO NAMPLIFIRE", stateColour: CREAM, time: "", bar: 0 }));
  shoot("24-perfLooper-empty.png", filled({ tiles: view(undefined, { text: "UNDO" }, { stop: true, restart: true }), state: "EMPTY", stateColour: MUTED, time: "", bar: 0 }));
  shoot("24-perfLooper-rec.png", filled({ tiles: view("red", { text: "UNDO" }, { restart: true }), state: "REC", stateColour: RED, time: "0:05.2", bar: 0 }));
  shoot("24-perfLooper-play.png", filled({ tiles: view("yellow", { text: "UNDO", look: "yellow" }, {}), state: "PLAY", stateColour: YELLOW, time: "0:03.1 / 0:08.0", bar: 38 }));
  shoot("24-perfLooper-dub.png", filled({ tiles: view("dub", { text: "UNDO", look: "yellow" }, {}), state: "DUB", stateColour: ORANGE, time: "0:05.6 / 0:08.0", bar: 70 }));
  shoot("24-perfLooper-stop.png", filled({ tiles: view("stop", { text: "REDO", look: "red" }, { stop: true }), state: "STOP", stateColour: CREAM, time: "0:00.0 / 0:08.0", bar: 0 }));
  shoot("24-perfLooper-clear.png", filled({ tiles: view("yellow", { text: "UNDO" }, {}, true), state: "PLAY FULL", stateColour: YELLOW, time: "1:12.4 / 1:19.9", bar: 91 }));
  // EDIT on: a touch on a slot's tile opens assign.
  shoot("24-perfLooper-edit.png", set(filled({ tiles: view("yellow", { text: "UNDO", look: "yellow" }, {}), state: "PLAY", stateColour: YELLOW, time: "0:03.1 / 0:08.0", bar: 38 }), "edit", { picc: S.lit }));
  // assign for switch 3 of the Looper view, a NAMplifire block (with the link: PICK; a block: MOMENTARY).
  {
    const A = sheetsOf("assign");
    const pictured = (page: DisplayPage, only: string[]) => ({
      ...page,
      components: page.components.map((comp, i) => (i > 0 && only.includes(componentName(comp)) ? withValues(comp, { picc: A.lit }) : comp)),
    });
    const shown = ["kS0", "kS6", "kS7", "pickBtn", "mom"];
    let a = pageOf("assign");
    a = { ...a, components: a.components.filter((comp, i) => i === 0 || !ASSIGN_HIDDEN.includes(componentName(comp)) || shown.includes(componentName(comp))) };
    a = set(set(a, "topF0", { txt: "LOOPER SW 3" }), "tgtT", { txt: "DELAY" });
    shoot("19-assign-looper.png", pictured(a, ["kS6"]));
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
    own,
    assignBg,
    sheets: S,
    bar: { bpic: component(PAGE, "posBar").attributes.find((a) => a.name === "bpic")?.value, ppic: component(PAGE, "posBar").attributes.find((a) => a.name === "ppic")?.value },
    pictures: project.pictures.map((p) => `${p.id} ${p.fileName}`),
  };
};
