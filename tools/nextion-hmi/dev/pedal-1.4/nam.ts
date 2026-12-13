// Total Control 1.4: the NAMplifire switches. Footswitches that act on the NAMplifire (the pedal on Total Control's
// USB host port), set up from Total Control's own display. Made with the pane's block engine and the real art code
// in headless Chrome; run through driver.mjs, as the scripts of pedal-1.2 and pedal-1.3:
//
//   HMI_SERVER=http://127.0.0.1:8593 HTTP_PORT=5293 node driver.mjs nam.ts IN.HMI OUT_DIR ['{"save":false}']
//
// It can be run again on its own result: every step says what a page should hold. No existing page, component,
// picture or font changes its id; the new components and pictures are appended.
//
// What it makes:
// - assign: three more kinds of a view's slot, NAM BLOCK (`kS6`), NAM PRESET (`kS7`) and NAM FUNC (`kS8`), as a
//   second row under the six there were. The target and the bottom row are a little lower to make room. The
//   background (`assign_bg.png`) is drawn again without the parts that hide.
// - types: NAMPLIFIRE (`t14`), the fifteenth tile.
// - perfUser: LEARN (`learnB`) and its status line (`learnT`), which show only on the NAMplifire view, in the
//   place of the bank and the live loops (`bankT`, `loopsT`, hidden there). They are not blocks: they lie over
//   other blocks, so they show pictures of their own (`perfuser_nam.png`, and `perfuser_nam_lit.png` with LEARN
//   lit), not the page's sheets. `viewT` holds 12 characters: NAMPLIFIRE.
// - message: the three tiles of a NAM message's parameter operations, the parameter (`namP`), value A (`namA`)
//   and value B or the step (`namB`), in the place of the number, value and channel steppers. They are not
//   blocks either, for the same reason: they show `message_nam.png`.
// - amp, ampParam: Back reports its release and does nothing else: the firmware knows whether the page was
//   opened to pick something for another page (and goes back there) or not (menu, and amp).
import { DisplayComponent, DisplayPage, DisplayProject, getCatalog, getProjectFile, openProject, pictureUrl, putPicture, saveProject } from "@pane/api";
import { Doc, docOf, newComponent, pagesToSave, withComponents } from "@pane/document";
import { componentName, rectOf, TYPE, withValues } from "@pane/model";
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

// ---- the layouts -------------------------------------------------------------------------------------------
// assign: the six kinds of a link in the first row, the three of the NAMplifire in the second, then the target
// and the bottom row (MOMENTARY, PICK).
const KINDS = { y: 52, h: 56, w: 80, namY: 108, namW: 160 };
const TARGET = { y: 164, h: 52, stepW: 72 };
const BOTTOM = { y: 216, h: 56 };
const KIND_LOOKS: [string, string][] = [
  ["close", "None"],
  ["loop", "Loop"],
  ["amp", "Rack"],
  ["preset", "Preset"],
  ["bank", "Bank"],
  ["bolt", "Func"],
  ["power", "NAM block"],
  ["mixer", "NAM preset"],
  ["swap", "NAM func"],
];
// perfUser: the strip between the two rows of tiles; LEARN and its line take the place of bankT and loopsT.
const STRIP = { y: 117, h: 38 };
const LEARN_T = { x: 100, y: STRIP.y, w: 200, h: STRIP.h };
const LEARN_B = { x: 300, y: STRIP.y, w: 80, h: STRIP.h };
// message: the row of the three steppers, under their captions.
const NAM_ROW = { y: 164, h: 52 };
const NAM_TILES: [string, number, number][] = [
  ["namP", 0, 172],
  ["namA", 172, 188],
  ["namB", 360, 120],
];
const CREAM = 63322;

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
  const FONT = { din20: fontId("din20"), din24: fontId("din24"), dinc24: fontId("dinc24") };

  const before = docOf(project);
  let doc: Doc = before;
  const ctx = () => blockContext(project, catalog, doc);
  const pageIndex = (name: string) => {
    const i = doc.pages.findIndex((p) => p.name === name);
    if (i < 0) throw new Error("no page " + name);
    return i;
  };

  // ---- helpers (as in pedal-1.3/amplifire.ts) ------------------------------------------------------------------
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
    values(page, name, { ...rect, ...v });
  };

  // ======================= assign: NAM BLOCK, NAM PRESET, NAM FUNC ===============================================
  // The new kinds first, so that they are the next ids of the page.
  KIND_LOOKS.forEach(([icon, label], i) =>
    ensure(
      "assign",
      { name: `kS${i}`, kind: "toggle", look: { icon, label, variant: "fill", tone: "accent", layout: "stack" }, stateBy: "firmware", firmware: ["state"], report: "release" },
      i < 6 ? { x: i * KINDS.w, y: KINDS.y, w: KINDS.w, h: KINDS.h } : { x: (i - 6) * KINDS.namW, y: KINDS.namY, w: KINDS.namW, h: KINDS.h }
    )
  );
  move("assign", "tgtM", { x: 0, y: TARGET.y, w: TARGET.stepW, h: TARGET.h });
  move("assign", "tgtP", { x: 480 - TARGET.stepW, y: TARGET.y, w: TARGET.stepW, h: TARGET.h });
  move("assign", "tgtT", { x: TARGET.stepW, y: TARGET.y, w: 480 - 2 * TARGET.stepW, h: TARGET.h });
  move("assign", "mom", { x: 0, y: BOTTOM.y, w: 240, h: BOTTOM.h });
  move("assign", "pickBtn", { x: 240, y: BOTTOM.y, w: 240, h: BOTTOM.h });
  const ASSIGN_HIDDEN = ["kS3", "kS4", "kS5", "kS6", "kS7", "kS8", "pickBtn", "mom"];
  pageCode("assign", "codesload", withLines(...ASSIGN_HIDDEN.map((n) => `vis ${n},0`), 'tgtT.txt=""'));
  expectIds("assign", { back: 1, top: 2, home: 3, topF0: 4, kS0: 5, kS5: 10, tgtM: 11, tgtP: 12, tgtT: 13, pickBtn: 14, mom: 15, kS6: 16, kS7: 17, kS8: 18 });

  // ======================= types: NAMPLIFIRE ======================================================================
  update("types", "t%d", (s) => {
    if (!s.repeat) throw new Error("types.t%d is no repeater");
    const texts = [...(s.repeat.texts ?? []).slice(0, 14)];
    texts[14] = "NAMplifire";
    return { ...s, repeat: { ...s.repeat, count: 15, texts } };
  });
  expectIds("types", { t0: 5, t13: 18, t14: 19 });

  // ======================= perfUser: LEARN and its line ===========================================================
  update("perfUser", "viewT", (s) => ({ ...s, textLength: 12 }));
  plain("perfUser", "learnB", TYPE.CROP, LEARN_B, { sendkey: 1 });
  plain("perfUser", "learnT", TYPE.TEXT, LEARN_T, { sta: 0, style: 0, isbr: 0, sendkey: 0, font: FONT.dinc24, pco: CREAM, xcen: 1, ycen: 1, txt: "", txt_maxl: 32 });
  pageCode("perfUser", "codesload", withLines("vis learnB,0", "vis learnT,0"));
  expectIds("perfUser", { fs0: 4, edit: 15, menu: 16, bankT: 17, loopsT: 18, viewT: 21, learnB: 22, learnT: 23 });

  // ======================= message: a NAM message's parameter, value A, value B ===================================
  for (const [name, x, w] of NAM_TILES) {
    plain("message", name, TYPE.TEXT, { x, y: NAM_ROW.y, w, h: NAM_ROW.h }, { sta: 0, style: 0, isbr: 0, sendkey: 1, font: FONT.din24, pco: CREAM, xcen: 1, ycen: 1, txt: "", txt_maxl: 24 });
  }
  pageCode("message", "codesload", withLines(...NAM_TILES.map(([name]) => `vis ${name},0`)));
  expectIds("message", { numM: 19, chanT: 29, optSync: 42, namP: 43, namA: 44, namB: 45 });

  // ======================= amp, ampParam: Back reports ============================================================
  update("amp", "back", (s) => ({ ...s, report: "release" }));
  code("amp", "back", "codesup", withoutLine("page menu"));
  update("ampParam", "back", (s) => ({ ...s, report: "release" }));
  code("ampParam", "back", "codesup", withoutLine("page amp"));
  expectIds("amp", { back: 1 });
  expectIds("ampParam", { back: 1 });

  assertIdsStable(before, doc, {});
  for (const page of ["assign", "types", "perfUser", "message"]) {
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
  /** A block's art at a place, as the sheets have it, for a component that is not a block. */
  const drawArt = (c: CanvasRenderingContext2D, spec: Spec, state: "normal" | "on", r: Rect) => {
    art.drawBlock(c, artRequest({ art: "sheet", parts: {}, ...spec } as BlockSpec, state, { w: r.w, h: r.h }, ctx()), r.x, r.y);
  };
  const setPagePicture = (page: string, id: number) =>
    editPage(page, (p) => ({ ...p, components: p.components.map((comp, i) => (i === 0 ? withValues(comp, { sta: 2, pic: id }) : comp)) }));

  // assign: its normal sheet without the kinds that only a view's slot has, PICK and MOMENTARY.
  const assignBg = await (async () => {
    const { c } = canvasOf();
    c.drawImage(await loadImage(sheetsOf("assign").normal), 0, 0);
    for (const name of ASSIGN_HIDDEN) ground(c, rectOf(component("assign", name)));
    return putOwn("assign_bg.png", c);
  })();
  setPagePicture("assign", assignBg);

  // perfUser: LEARN and its line over the ground where bankT and loopsT are; LEARN dark and lit.
  const LEARN_LOOK: Spec = { name: "learnB", kind: "toggle", look: { label: "Learn", tone: "accent", variant: "outline", textSize: 18 } };
  const LINE_LOOK: Spec = { name: "learnT", kind: "tile", look: { label: "", labelLive: true, ink: "tone" } };
  const perfUserNam = async (fileName: string, learnState: "normal" | "on") => {
    const { c } = canvasOf();
    c.drawImage(await loadImage(sheetsOf("perfUser").normal), 0, 0);
    ground(c, { x: LEARN_T.x, y: STRIP.y, w: LEARN_B.x + LEARN_B.w - LEARN_T.x, h: STRIP.h });
    drawArt(c, LINE_LOOK, "normal", LEARN_T);
    drawArt(c, LEARN_LOOK, learnState, LEARN_B);
    return putOwn(fileName, c);
  };
  const perfUserNamId = await perfUserNam("perfuser_nam.png", "normal");
  const perfUserNamLitId = await perfUserNam("perfuser_nam_lit.png", "on");
  values("perfUser", "learnB", { picc: perfUserNamId });
  values("perfUser", "learnT", { picc: perfUserNamId });

  // message: the three tiles over the ground of the steppers' row.
  const messageNamId = await (async () => {
    const { c } = canvasOf();
    const page = doc.pages[pageIndex("message")].components[0];
    const bg = page.attributes.find((a) => a.name === "pic");
    c.drawImage(await loadImage(bg ? (bg.value as number) : sheetsOf("message").normal), 0, 0);
    ground(c, { x: 0, y: NAM_ROW.y, w: 480, h: NAM_ROW.h });
    for (const [name, x, w] of NAM_TILES) drawArt(c, { name, kind: "tile", look: { label: "", labelLive: true } }, "normal", { x, y: NAM_ROW.y, w, h: NAM_ROW.h });
    return putOwn("message_nam.png", c);
  })();
  for (const [name] of NAM_TILES) values("message", name, { picc: messageNamId });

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
  const set = (page: DisplayPage, name: string, v: Record<string, number>): DisplayPage => ({
    ...page,
    components: page.components.map((comp, i) => (i > 0 && componentName(comp) === name ? withValues(comp, v) : comp)),
  });
  /** `vis NAME,0`. */
  const hidden = (page: DisplayPage, gone: string[]): DisplayPage => ({ ...page, components: page.components.filter((comp, i) => i === 0 || !gone.includes(componentName(comp))) });
  const pageOf = (name: string) => doc.pages[pageIndex(name)];

  // assign: as it loads; a slot of the NAMplifire view set to a block, momentary; a slot of view 1 set to a preset
  // of the pedal's.
  {
    const A = sheetsOf("assign");
    shoot("19-assign.png", pageOf("assign"));
    shoot("19-assign-lit.png", relit(pageOf("assign"), A.normal, A.lit));
    shoot("19-assign-loaded.png", texts(hidden(pageOf("assign"), ASSIGN_HIDDEN), { tgtT: "" }));
    let v = texts(pageOf("assign"), { topF0: "VIEW 2 SW 5", tgtT: "B04 A OVERDRIV" });
    v = relit(v, A.normal, A.lit, ["kS3"]);
    shoot("19-assign-view.png", hidden(v, ["mom"]));
    let b = texts(pageOf("assign"), { topF0: "NAM SW 6", tgtT: "DELAY" });
    b = relit(b, A.normal, A.lit, ["kS6", "mom"]);
    shoot("19-assign-nam-block.png", b);
    let p = texts(pageOf("assign"), { topF0: "VIEW 1 SW 3", tgtT: "012 LEAD BOOST" });
    p = relit(p, A.normal, A.lit, ["kS7"]);
    shoot("19-assign-nam-preset.png", hidden(p, ["mom"]));
    let f = texts(pageOf("assign"), { topF0: "NAM SW 2", tgtT: "PRESET +" });
    f = relit(f, A.normal, A.lit, ["kS8"]);
    shoot("19-assign-nam-func.png", hidden(f, ["mom"]));
    let l = texts(pageOf("assign"), { topF0: "B04 A", tgtT: "3 DRIVE" });
    l = relit(l, A.normal, A.lit, ["kS1", "mom"]);
    shoot("19-assign-link.png", hidden(l, ["kS3", "kS4", "kS5", "kS6", "kS7", "kS8", "pickBtn"]));
  }
  // types: the message's type lit.
  {
    const T = sheetsOf("types");
    shoot("15-types.png", texts(pageOf("types"), { topF0: "B04 A M3" }));
    shoot("15-types-lit.png", relit(pageOf("types"), T.normal, T.lit));
    shoot("15-types-nam.png", relit(texts(pageOf("types"), { topF0: "B04 A M3" }), T.normal, T.lit, ["t14"]));
  }
  // perfUser: a user view (LEARN hidden), the NAMplifire view, and the NAMplifire view while learning. The tiles
  // in a font the firmware's fit would give them (dinc44 for most of these names).
  {
    const U = sheetsOf("perfUser");
    const fitted = (page: DisplayPage) => Array.from({ length: 8 }, (_, i) => `fs${i}`).reduce((p, name) => set(p, name, { font: fontId("dinc44") }), page);
    const tiles = { fs0: "PRESET -", fs1: "PRESET +", fs2: "COMP", fs3: "DRIVE", fs4: "MOD", fs5: "DELAY", fs6: "REVERB", fs7: "TUNER" };
    shoot("18-perfUser-view.png", fitted(texts(hidden(pageOf("perfUser"), ["learnB", "learnT"]), { viewT: "VIEW 1", bankT: "04 NEW SONG", loopsT: "1 2 S1", fs0: "INTRO", fs1: "VERSE", fs2: "CHORUS", fs3: "SOLO", fs4: "DRIVE", fs5: "DELAY", fs6: "CRUNCH", fs7: "TAP 120" })));
    let n = texts(hidden(pageOf("perfUser"), ["bankT", "loopsT"]), { ...tiles, viewT: "NAMPLIFIRE", learnT: "012 LEAD BOOST" });
    n = set(n, "viewT", { font: FONT.dinc24 });
    n = fitted(relit(n, U.normal, U.lit, ["fs3", "fs5"]));
    shoot("18-perfUser-nam.png", n);
    let w = set(texts(n, { learnT: "DELAY ON: PRESS A SWITCH" }), "learnB", { picc: perfUserNamLitId });
    w = set(w, "learnT", { pco: 64325 });
    shoot("18-perfUser-nam-learn.png", w);
  }
  // message: a NAM message that toggles a parameter, and one that loads a preset; as the page loads.
  {
    const M = sheetsOf("message");
    const steppers = ["numM", "numT", "numP", "valM", "valT", "valP", "chanM", "chanT", "chanP"];
    let t = texts(hidden(pageOf("message"), [...steppers, "loopsBtn", "loopsT"]), {
      topF0: "B04 A M1",
      mtypeX: "NAMPLIFIRE",
      omniT: "TOGGLE",
      numL: "PARAMETER",
      valL: "VALUE A",
      chanL: "VALUE B",
      namP: "DELAY WET LEVEL",
      namA: "30 %",
      namB: "80 %",
    });
    t = relit(t, M.normal, M.lit, ["actS1", "mtypeX", "omni"]);
    shoot("04-message-nam-toggle.png", t);
    let l = texts(hidden(pageOf("message"), ["namP", "namA", "namB"]), {
      topF0: "B04 A M2",
      mtypeX: "NAMPLIFIRE",
      omniT: "LOAD",
      numL: "PRESET",
      valL: "NAME",
      chanL: "",
      numT: "012",
      valT: "LEAD BOOST",
      chanT: "-",
      loopsT: "PICK",
    });
    l = set(relit(l, M.normal, M.lit, ["actS1", "mtypeX"]), "chanT", { pco: 42161 });
    shoot("04-message-nam-load.png", l);
    shoot("04-message-loaded.png", texts(hidden(pageOf("message"), ["omni", "omniT", "loopsBtn", "loopsT", "namP", "namA", "namB"]), { numT: "", valT: "", chanT: "", numL: "", valL: "" }));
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
    own: { assignBg, perfUserNam: perfUserNamId, perfUserNamLit: perfUserNamLitId, messageNam: messageNamId },
    sheets: { assign: sheetsOf("assign"), types: sheetsOf("types"), perfUser: sheetsOf("perfUser"), message: sheetsOf("message") },
    pictures: project.pictures.map((p) => `${p.id} ${p.fileName}`),
  };
};
