// Total Control: the on-screen keyboard (page 12, keybdA) in the look of the other pages.
// Made with the pane's block engine and the real art code in headless Chrome; run through driver.mjs:
//
//   HMI_SERVER=http://127.0.0.1:8572 HTTP_PORT=5272 node driver.mjs keyboard.ts IN.HMI OUT_DIR ['{"save":false}']
//
// It can be run again on its own result (after a change of the theme, or of the layout below):
// every step says what the page should be, not what to change. No component changes its id or
// its name, one variable (`capsOn`) is appended to the page, and no other page is touched.
//
// What the page is made of afterwards:
// - every key is a Text with a crop background (a piece of the page's two sheets), under its
//   old name at its old id, with the code it had. The letter, symbol and word keys and CLR and OK
//   are blocks ("tile" and "button" on the sheets), so the pane knows them;
// - the back key (b251), DEL (b200) and the field (show) are plain Texts that show a piece of the
//   sheets too. Their art (an icon in a body, the card) is in two pictures of this script's own,
//   keybd_bg.png and keybd_bg_lit.png, which the page's sheets are drawn over (the page's
//   "backdrop"): a block with an icon would need a crop under its text, and so a component more
//   under an id that is taken;
// - a tile has no pressed look of its own, so each key's press and release events switch its
//   picture between the two sheets (the numbers are written by this script, after the sheets are made);
// - whether capitals are on is kept in the variable `capsOn` (1 = on), appended to the page. The stock
//   code kept it in the text of the CAPS key ("caps" while on, "CAPS" while off); the key always reads
//   CAPS now, and is lit while capitals are on;
// - the keyboard opens in capitals (names on this pedal are capitals almost always): the page's
//   preinitialize code says so before it has the keys labelled, so one touch on CAPS gives lowercase.
import { DisplayComponent, DisplayPage, DisplayProject, getCatalog, getProjectFile, openProject, pictureUrl, putPicture, saveProject } from "@pane/api";
import { Doc, docOf, newComponent, pagesToSave, withComponents } from "@pane/document";
import { componentName, intAttr, TYPE, withValues } from "@pane/model";
import { adoptBlock, applyPictureIds, assertIdsStable, BlockSpec, canvasRenderer, checkPage, findBlock, moveBlock, planPictures, readPageBlocks, updateBlock, updatePageBlocks } from "@pane/blocks";
import { ART, blockContext } from "@pane/blocks/browser";
import * as art from "@pane/blocks/art";
import type { ArtRequest, BlockKind, BlockLook, BlockState } from "@pane/blocks/art";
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

const PAGE = "keybdA";

// ---- the layout: a 48 px header, a 4 px gap, four rows of keys ---------------------------------
const HEADER = 48;
const ROW_Y = [52, 107, 162, 217];
const ROW_H = 55;
const BACK: Rect = { x: 0, y: 0, w: 56, h: HEADER };
const CARD: Rect = { x: 56, y: 0, w: 312, h: HEADER };
// The typed text, inside the card: where the title of the other pages' cards starts, clear of its edge lines.
const FIELD: Rect = { x: CARD.x + 10, y: 4, w: CARD.w - 20, h: HEADER - 8 };
const CLEAR: Rect = { x: 368, y: 0, w: 56, h: HEADER };
const OK: Rect = { x: 424, y: 0, w: 56, h: HEADER };
const row = (r: number, x: number, w: number): Rect => ({ x, y: ROW_Y[r], w, h: ROW_H });
const WIDE = 66; // CAPS and 123
const KEY3 = 46; // the keys beside them
const DEL = row(3, WIDE + 7 * KEY3, 2 * KEY3);
// Nothing lies in the gap under the header: the hotspot that relabels the keys and the hidden TB key go there.
const REFSHOW: Rect = { x: 0, y: HEADER, w: 4, h: 4 };
const PARKED: Rect = { x: 476, y: HEADER, w: 4, h: 4 };

type Key = { name: string; label: string; rect: Rect; word?: boolean };
const KEYS: Key[] = [
  ...["q", "w", "e", "r", "t", "y", "u", "i", "o", "p"].map((label, i) => ({ name: `b${i}`, label, rect: row(0, i * 48, 48) })),
  ...["a", "s", "d", "f", "g", "h", "j", "k", "l"].map((label, i) => ({ name: `b${20 + i}`, label, rect: row(1, i * 48, 48) })),
  { name: "b232", label: ";", rect: row(1, 432, 48) },
  { name: "b220", label: "CAPS", rect: row(2, 0, WIDE), word: true },
  ...["z", "x", "c", "v", "b", "n", "m"].map((label, i) => ({ name: `b${40 + i}`, label, rect: row(2, WIDE + i * KEY3, KEY3) })),
  { name: "b230", label: ",", rect: row(2, WIDE + 7 * KEY3, KEY3) },
  { name: "b231", label: ".", rect: row(2, WIDE + 8 * KEY3, KEY3) },
  { name: "b240", label: "123", rect: row(3, 0, WIDE), word: true },
  { name: "b241", label: "<", rect: row(3, WIDE, KEY3) },
  { name: "b242", label: "SPACE", rect: row(3, WIDE + KEY3, 4 * KEY3), word: true },
  { name: "b243", label: ">", rect: row(3, WIDE + 5 * KEY3, KEY3) },
  { name: "b244", label: "?", rect: row(3, WIDE + 6 * KEY3, KEY3) },
];
/** How a key looks: a tile, as the preset tiles of the other pages; lit, it has the accent frame. */
const KEY_LOOK: BlockLook = { labelLive: true, variant: "plate", tone: "accent" };
const DEL_ICON = { name: "backspace", size: 32 };
/** The variable that says whether capitals are on. */
const CAPS = "capsOn";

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
  // Letters, digits and symbols large; words smaller; the typed text as large as the letters.
  const FONT = { key: fontId("din32"), word: fontId("din20"), ok: fontId("din24"), field: fontId("din32") };

  const before = docOf(project);
  let doc: Doc = before;
  const ctx = () => blockContext(project, catalog, doc);
  const P = doc.pages.findIndex((p) => p.name === PAGE);
  if (P < 0) throw new Error("no page " + PAGE);
  const page = () => doc.pages[P];
  const theme = ctx().theme;

  // ---- helpers ---------------------------------------------------------------------------
  const component = (name: string) => {
    const found = page().components.find((c, i) => i > 0 && componentName(c) === name);
    if (!found) throw new Error(`no component ${PAGE}.${name}`);
    return found;
  };
  const editPage = (f: (p: DisplayPage) => DisplayPage) => {
    doc = { ...doc, pages: doc.pages.map((p, i) => (i === P ? f(p) : p)) };
  };
  const edit = (name: string, f: (c: DisplayComponent) => DisplayComponent) => {
    component(name);
    editPage((p) => ({ ...p, components: p.components.map((c, i) => (i > 0 && componentName(c) === name ? f(c) : c)) }));
  };
  const values = (name: string, v: Record<string, number | string>) => edit(name, (c) => withValues(c, v));
  const code = (name: string, section: string, f: (code: string) => string) =>
    edit(name, (c) => {
      if (!c.events.some((e) => e.section === section)) throw new Error(`${PAGE}.${name} has no event ${section}`);
      return { ...c, events: c.events.map((e) => (e.section === section ? { ...e, code: f(e.code) } : e)) };
    });
  const pageCode = (section: string, f: (code: string) => string) =>
    editPage((p) => ({
      ...p,
      components: p.components.map((c, i) => {
        if (i !== 0) return c;
        if (!c.events.some((e) => e.section === section)) throw new Error(`page ${PAGE} has no event ${section}`);
        return { ...c, events: c.events.map((e) => (e.section === section ? { ...e, code: f(e.code) } : e)) };
      }),
    }));
  const entry = (type: number) => {
    const e = catalog.components.find((c) => c.type === type);
    if (!e) throw new Error("no catalog entry " + type);
    return e;
  };
  const ids = () => page().components.map((c, i) => `${i}:${i === 0 ? PAGE : componentName(c)}`);
  const idsBefore = ids();

  /** A key as a block on the page's sheets: a Text under the key's name at the key's id, with the key's code. */
  const block = (name: string, kind: BlockKind, look: BlockLook, rect: Rect, font: number) => {
    // The length the key's text had stays (the keyboard's code writes into it).
    const length = intAttr(component(name), "txt_maxl") ?? 1;
    if (!findBlock(page(), name)) doc = adoptBlock(doc, P, { name, kind, art: "wrap", parts: { touch: name, state: name, label: name } });
    doc = updateBlock(doc, P, name, (s) => ({ ...s, kind, art: "sheet", look, font, textLength: length, report: "none" }) as BlockSpec, ctx(), { force: true });
    doc = moveBlock(doc, P, name, rect, ctx());
    if (component(name).type !== TYPE.TEXT) throw new Error(`${name} did not become a text`);
  };
  /** A key that is not a block: a Text with a crop background, with the code it had. */
  const plainText = (name: string, rect: Rect, v: Record<string, number | string>) =>
    edit(name, (c) => {
      let text = c;
      if (c.type !== TYPE.TEXT) {
        const made = newComponent(entry(TYPE.TEXT), name, rect);
        text = withValues(
          { ...made, events: made.events.map((e) => ({ ...e, code: c.events.find((old) => old.section === e.section)?.code ?? "" })) },
          { txt_maxl: intAttr(c, "txt_maxl") ?? 1 }
        );
      }
      return withValues(text, { ...rect, sta: 0, style: 0, sendkey: 0, xcen: 1, ycen: 1, isbr: 0, ...v });
    });

  // ---- pictures of this script's own: what the sheets are drawn over -----------------------------
  const canvasOf = (w = 480, h = 272) => {
    const canvas = document.createElement("canvas");
    canvas.width = w;
    canvas.height = h;
    const c = canvas.getContext("2d", { willReadFrequently: true });
    if (!c) throw new Error("no canvas");
    return { canvas, c };
  };
  const request = (kind: BlockKind, look: BlockLook, state: BlockState, rect: Rect): ArtRequest => ({
    kind,
    look: { ...art.defaultLook(kind, theme), ...look },
    theme,
    state,
    width: rect.w,
    height: rect.h,
  });
  const ink = art.parseColour(theme.text ?? "#f6ead6");
  const loadImage = async (id: number) => createImageBitmap(await (await fetch(pictureUrl(project, id))).blob());
  const backdropOf = (lit: boolean) => {
    const { c } = canvasOf();
    art.drawBackdrop(c, theme, 480, 272);
    // the back key, as on every other page
    art.drawBlock(c, request("button", { icon: "left", label: "", variant: "tonal" }, lit ? "pressed" : "normal", BACK), BACK.x, BACK.y);
    // the card the typed text stands in, as the other pages' title card
    art.drawBlock(c, { ...request("header", { label: "", options: [], variant: "card" }, "normal", CARD), value: -1 }, CARD.x, CARD.y);
    // DEL: a key as the others, with an icon in place of a letter
    art.drawBlock(c, request("tile", { ...KEY_LOOK, label: "" }, lit ? "on" : "normal", DEL), DEL.x, DEL.y);
    art.drawIcon(c, DEL_ICON.name, DEL.x + Math.round((DEL.w - DEL_ICON.size) / 2), DEL.y + Math.round((DEL.h - DEL_ICON.size) / 2), DEL_ICON.size, ink, { weight: theme.weight });
    return art.quantise565(c.getImageData(0, 0, 480, 272), true);
  };
  /** Puts a picture of this script's own under its file name; `changed` says whether it was drawn differently before. */
  const putOwn = async (fileName: string, image: ImageData) => {
    const existing = project.pictures.find((p) => p.fileName === fileName);
    if (existing) {
      const { c } = canvasOf();
      c.drawImage(await loadImage(existing.id), 0, 0);
      const now = c.getImageData(0, 0, 480, 272).data;
      if (now.length === image.data.length && now.every((v, i) => v === image.data[i])) return { id: existing.id, changed: false };
    }
    const png = await art.encodePng(image);
    const answer = await putPicture(project.session, { id: existing ? existing.id : null, fileName, file: base64(png), width: 480, height: 272, rgba: base64(image.data) });
    project = answer.project;
    if (answer.id === undefined) throw new Error("no picture id");
    log.push(`picture ${answer.id} ${fileName} ${existing ? "replaced" : "added"}`);
    return { id: answer.id, changed: true };
  };
  const under = { normal: await putOwn("keybd_bg.png", backdropOf(false)), lit: await putOwn("keybd_bg_lit.png", backdropOf(true)) };
  const backdrop = { normal: under.normal.id, lit: under.lit.id };

  // ---- where "capitals are on" is kept ---------------------------------------------------------------
  // A number variable at the end of the page (a new, highest id); 1, because the keyboard opens in capitals.
  if (!page().components.some((c, i) => i > 0 && componentName(c) === CAPS)) {
    const made = withValues(newComponent(entry(TYPE.VARIABLE), CAPS), { sta: 0, val: 1 });
    editPage((p) => withComponents(p, [...p.components, made]));
  }
  if (component(CAPS).type !== TYPE.VARIABLE) throw new Error(`${CAPS} is not a variable`);
  values(CAPS, { sta: 0, val: 1 });

  // ---- the keys ------------------------------------------------------------------------------------
  for (const key of KEYS) block(key.name, "tile", { ...KEY_LOOK, label: key.label }, key.rect, key.word ? FONT.word : FONT.key);
  // CLR in place of the stock keyboard's "^_^" (which showed or hid a password): the field empties in one touch.
  code("b249", "codesup", (old) => {
    if (old.includes('input.txt=""')) return old;
    const stock = /if\(show\.pw==0\)\s*\{\s*show\.pw=1\s*\}else\s*\{\s*show\.pw=0\s*\}/;
    if (!stock.test(old)) throw new Error("b249 has code this script does not know:\n" + old);
    return old.replace(stock, 'input.txt=""\nshow.txt=input.txt');
  });
  block("b249", "button", { label: "CLR", labelLive: true, variant: "tonal", tone: "neutral" }, CLEAR, FONT.word);
  // OK in the accent tone, as Edit on the presets page.
  block("b210", "button", { label: "OK", labelLive: true, variant: "filled", tone: "accent" }, OK, FONT.ok);
  // The page's sheets are drawn over the two pictures above.
  doc = updatePageBlocks(doc, P, (now) => ({ record: { ...now.record, backdrop }, blocks: now.blocks }));

  // ---- the page's two sheets ---------------------------------------------------------------------
  // As the pane's save makes them (materialise), for this page only. A sheet's name says what is
  // drawn on it, but not the pixels of the picture under it: after that one changed it is drawn again.
  {
    const plan = planPictures(doc, ctx());
    const render = canvasRenderer(ART, theme, { picture: loadImage });
    const made: Record<string, number> = {};
    for (const job of plan.jobs) {
      if (job.pageIndex !== P) {
        if (!job.upToDate) log.push(`left alone: ${job.key} (${job.fileName}) is not what the project holds`);
        continue;
      }
      if (job.upToDate && !under.normal.changed && !under.lit.changed) continue;
      const rendered = await render(job);
      const answer = await putPicture(project.session, { id: job.replaceId, fileName: job.fileName, file: base64(rendered.png), width: rendered.width, height: rendered.height, rgba: base64(rendered.rgba) });
      project = answer.project;
      if (answer.id === undefined) throw new Error("no picture id");
      made[job.key] = answer.id;
      log.push(`picture ${answer.id} ${job.fileName} ${job.replaceId !== null ? "replaced" : "added"}`);
    }
    log.push(...plan.notes);
    doc = applyPictureIds(doc, plan.jobs.filter((job) => job.pageIndex === P), made, ctx());
  }
  const record = readPageBlocks(page()).record;
  if (record.sheets?.normal === undefined || record.sheets?.lit === undefined) throw new Error("the page has no sheets");
  const SHEET = { normal: record.sheets.normal, lit: record.sheets.lit };

  // ---- what is not a block ---------------------------------------------------------------------------
  const cream = art.to565(ink);
  plainText("b251", BACK, { picc: SHEET.normal, txt: "", font: FONT.word, pco: cream });
  plainText("b200", DEL, { picc: SHEET.normal, txt: "", font: FONT.word, pco: cream });
  // The typed text: left-aligned, one line, in the card.
  values("show", { ...FIELD, sta: 0, style: 0, picc: SHEET.normal, font: FONT.field, pco: cream, xcen: 0, ycen: 1, isbr: 0 });
  // The hotspot the keyboard's code clicks to relabel the keys lay over the top left corner, where the back key is now.
  values("refshow", REFSHOW);
  // TB (two spaces) has no place on this keyboard: hidden when the page loads, and out of the way.
  const surface = art.to565(art.parseColour(theme.surface ?? "#16120f"));
  values("b201", { ...PARKED, style: 0, bco: surface, bco2: surface, pco: surface, pco2: surface, borderc: surface });
  pageCode("codesload", (old) => (old.split("\n").some((l) => l.trim() === "vis b201,0") ? old : old.replace(/\n+$/, "") + "\nvis b201,0"));

  // ---- the pressed look, and the lit look of CAPS and 123 ----------------------------------------------
  // First line of the press event: the lit sheet. First line of the release event: the normal one.
  const first = (line: string, own: RegExp) => (old: string) => {
    const rest = old.split("\n");
    if (rest.length > 0 && own.test(rest[0].trim())) rest.shift();
    return [line, ...rest].join("\n").replace(/\n+$/, "");
  };
  // CAPS and 123 are lit while they are on, so their release event has no such line: it ends in the state
  // lines below, which light the key or put it out. With the line, a key that was just turned on would go
  // dark for a moment before it lights again.
  const STATE_KEYS = ["b220", "b240"];
  for (const name of [...KEYS.map((k) => k.name), "b251", "b200"]) {
    const own = new RegExp(`^${name}\\.picc=\\d+$`);
    code(name, "codesdown", first(`${name}.picc=${SHEET.lit}`, own));
    if (STATE_KEYS.includes(name)) code(name, "codesup", (old) => old.split("\n").filter((l, i) => i > 0 || !own.test(l.trim())).join("\n"));
    else code(name, "codesup", first(`${name}.picc=${SHEET.normal}`, own));
  }
  // CAPS: the stock code keeps "capitals are on" in the key's own text (`b220.txt=="caps"`), so the key read
  // "caps" while it was on. The state is the variable now, and nothing writes the key's text any more.
  code("b220", "codesup", (old) =>
    old
      .split("\n")
      .map((line) =>
        line
          .replace(/^(\s*)if\(b220\.txt=="caps"\)/, `$1if(${CAPS}.val==1)`)
          .replace(/^(\s*)b220\.txt="CAPS"\s*$/, `$1${CAPS}.val=0`)
          .replace(/^(\s*)b220\.txt="caps"\s*$/, `$1${CAPS}.val=1`)
      )
      .join("\n")
  );
  // refshow labels the letter keys by it.
  code("refshow", "codesup", (old) => {
    const now = old.replace(/if\(b220\.txt=="CAPS"\)/, `if(${CAPS}.val==0)`);
    if (!now.includes(`if(${CAPS}.val==0)`)) throw new Error("refshow has code this script does not know:\n" + old);
    return now;
  });
  // The stock code shows CAPS and 123 as on with a grey of its own (`b220.bco=21330`, back with `bco=b0.bco`).
  // Here on is the lit sheet: every such line follows the line that says which state it is: for 123 the line
  // that sets the key's text, for CAPS the line that sets the variable. They are the only lines of the
  // release event that set the key's picture, so the state they set is what stays after a touch.
  const onOff = (old: string) => {
    const said: Record<string, boolean> = {};
    return old
      .split("\n")
      .map((line) => {
        const text = /^\s*(b240)\.txt="([^"]*)"/.exec(line);
        if (text) said[text[1]] = text[2] === "abc";
        const caps = new RegExp(`^\\s*${CAPS}\\.val=([01])\\s*$`).exec(line);
        if (caps) said.b220 = caps[1] === "1";
        const state = /^(\s*)(b2[24]0)\.(?:bco=(?:b0\.bco|21330)|picc=\d+)\s*$/.exec(line);
        if (!state || said[state[2]] === undefined) return line;
        const on = said[state[2]];
        delete said[state[2]];
        return `${state[1]}${state[2]}.picc=${on ? SHEET.lit : SHEET.normal}`;
      })
      .join("\n");
  };
  code("b220", "codesup", onOff);
  code("b240", "codesup", onOff);
  for (const name of ["b220", "b240"]) {
    const left = component(name).events.find((e) => e.section === "codesup")?.code ?? "";
    if (/\.bco\s*=/.test(left)) throw new Error(`${name} still sets a colour:\n${left}`);
  }
  {
    // What CAPS does when it is released, in words the script can check: it sets its picture twice, once
    // in each branch, lit right after capitals go on and dark right after they go off.
    const up = (component("b220").events.find((e) => e.section === "codesup")?.code ?? "").split("\n").map((l) => l.trim());
    const on = up.indexOf(`${CAPS}.val=1`);
    const off = up.indexOf(`${CAPS}.val=0`);
    const sets = up.filter((l) => /^b220\.picc=/.test(l)).length;
    if (sets !== 2 || on < 0 || off < 0 || up[on + 1] !== `b220.picc=${SHEET.lit}` || up[off + 1] !== `b220.picc=${SHEET.normal}`) {
      throw new Error("b220 has code this script does not know:\n" + up.join("\n"));
    }
    const up123 = (component("b240").events.find((e) => e.section === "codesup")?.code ?? "").split("\n").map((l) => l.trim());
    if (up123.filter((l) => /^b240\.picc=/.test(l)).length !== 2) throw new Error("b240 has code this script does not know:\n" + up123.join("\n"));
  }

  // ---- it opens in capitals ------------------------------------------------------------------------------
  // The page says that capitals are on, and lights CAPS, before its `click refshow,0` labels the keys: these
  // two lines, once, in front of that one. One touch on CAPS then gives lowercase.
  pageCode("codesload", (old) => {
    const own = new RegExp(`^\\s*(b220\\.(txt="caps"|picc=\\d+)|${CAPS}\\.val=1)\\s*$`);
    const rest = old.split("\n").filter((l) => !own.test(l));
    const at = rest.findIndex((l) => l.trim().startsWith("click refshow,0"));
    if (at < 0) throw new Error("the page's preinitialize code does not click refshow:\n" + old);
    rest.splice(at, 0, `${CAPS}.val=1`, `b220.picc=${SHEET.lit}`);
    return rest.join("\n");
  });
  // Nothing reads or writes the text of CAPS any more: it always says CAPS.
  for (const c of page().components) {
    for (const e of c.events) if (/b220\.txt/.test(e.code)) throw new Error(`${componentName(c)} still uses b220.txt:\n${e.code}`);
  }
  if (component("b220").attributes.find((a) => a.name === "txt")?.value !== "CAPS") throw new Error("the CAPS key does not say CAPS");

  // ---- checks ------------------------------------------------------------------------------------------
  assertIdsStable(before, doc, {});
  const idsAfter = ids();
  // Every component is where it was; the variable, if this run made it, is the one new id at the end.
  const kept = idsBefore.filter((id) => !id.endsWith(":" + CAPS));
  if (idsAfter.slice(0, kept.length).join(" ") !== kept.join(" ") || idsAfter.slice(kept.length).join(" ") !== `${kept.length}:${CAPS}`) {
    throw new Error("the page's ids changed:\n" + idsBefore.join(" ") + "\n" + idsAfter.join(" "));
  }
  before.pages.forEach((p, i) => {
    if (i !== P && doc.pages[i] !== p) throw new Error(`page ${p.name} was changed`);
  });
  if (doc.program !== before.program) throw new Error("the startup script was changed");
  for (const c of page().components.slice(1)) {
    const was = before.pages[P].components.find((o) => componentName(o) === componentName(c));
    const had = was ? intAttr(was, "txt_maxl") : undefined;
    const has = intAttr(c, "txt_maxl");
    if (had !== undefined && (has === undefined || has < had)) throw new Error(`${componentName(c)}.txt_maxl was ${had}, is ${has}`);
    const r = { x: intAttr(c, "x"), y: intAttr(c, "y"), w: intAttr(c, "w"), h: intAttr(c, "h") };
    if (r.x !== undefined && (r.x < 0 || r.y! < 0 || r.x + r.w! > 480 || r.y! + r.h! > 272)) throw new Error(`${componentName(c)} is off the screen`);
  }
  const states: string[] = [];
  for (const s of checkPage(doc, P, ctx())) if (s.state !== "ok") states.push(`${PAGE}.${s.name}: ${s.state} ${s.differences.map((d) => d.text).join("; ")}`);

  // ---- screenshots -----------------------------------------------------------------------------------------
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
  const shoot = (name: string, shown: DisplayPage) => {
    const { canvas, c } = canvasOf();
    // TB is hidden when the page loads.
    const visible = { ...shown, components: shown.components.filter((comp, i) => i === 0 || componentName(comp) !== "b201") };
    drawPage(c, visible, 480, 272, images, project.fonts, { fontProvider, hints: false });
    files[name] = canvas.toDataURL("image/png").split(",")[1];
  };
  const relit = (shown: DisplayPage, only?: (name: string) => boolean): DisplayPage => ({
    ...shown,
    components: shown.components.map((comp, i) => (i > 0 && intAttr(comp, "picc") === SHEET.normal && (!only || only(componentName(comp))) ? withValues(comp, { picc: SHEET.lit }) : comp)),
  });
  const texts = (shown: DisplayPage, t: Record<string, string>): DisplayPage => ({
    ...shown,
    components: shown.components.map((comp, i) => (i > 0 && componentName(comp) in t ? withValues(comp, { txt: t[componentName(comp)] }) : comp)),
  });
  const typed = texts(page(), { show: "DRIVE|" });
  // As it opens: capitals on the keys and CAPS lit (what refshow and the lines above make of it).
  const upper: Record<string, string> = {};
  for (const key of KEYS) if (/^[a-z]$/.test(key.label)) upper[key.name] = key.label.toUpperCase();
  const opened = texts(typed, upper);
  shoot("12-keybdA.png", relit(opened, (n) => n === "b220"));
  shoot("12-keybdA-lit.png", relit(opened));
  // After one touch on CAPS: lowercase, CAPS dark (the design texts and pictures).
  shoot("12-keybdA-lower.png", typed);
  // What the keyboard's own code (refshow) writes on the keys in 123 mode; capitals stay on behind it.
  const digits: Record<string, string> = { b240: "abc" };
  "0123456789".split("").forEach((t, i) => (digits[`b${i}`] = t));
  ["/", "*", "#", "@", "&", "!", "-", "?", '"'].forEach((t, i) => (digits[`b${20 + i}`] = t));
  shoot("12-keybdA-123.png", relit(texts(opened, { ...digits, show: "LOOP 12|" }), (n) => n === "b240" || n === "b220"));

  // ---- save ----------------------------------------------------------------------------------------------------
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
    for (const s of checkPage(after, P, ctx2)) if (s.state !== "ok") states.push(`after save: ${PAGE}.${s.name}: ${s.state} ${s.differences.map((d) => d.text).join("; ")}`);
    log.push(...answer.changes.slice(0, 80));
  }
  return {
    session: saved,
    files,
    log,
    states,
    idChanges,
    warnings,
    sheets: SHEET,
    backdrop,
    pictures: project.pictures.map((p) => `${p.id} ${p.fileName}`),
  };
};
