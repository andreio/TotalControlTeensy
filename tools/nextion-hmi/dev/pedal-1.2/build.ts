// Total Control 1.2: the display changes, made with the pane's block engine and
// the real art code in headless Chrome. Run through driver.mjs.
import { addFont, DisplayComponent, DisplayPage, DisplayProject, getCatalog, getProjectFile, openProject, pictureUrl, putPicture, saveProject } from "@pane/api";
import { Doc, docOf, newComponent, newPage, pagesToSave, renamedPage, withComponents } from "@pane/document";
import { componentName, intAttr, rectOf, TYPE, withValues } from "@pane/model";
import { addBlock, assertIdsStable, BlockSpec, checkPage, moveBlock, readPageBlocks, regenerateBlock, removeGen, updateBlock, updatePageBlocks } from "@pane/blocks";
import { blockContext, materialiseOnServer } from "@pane/blocks/browser";
import * as art from "@pane/blocks/art";
import { generateFont } from "@pane/fonts/generate/generate";
import { loadTypeface } from "@pane/fonts/generate/typeface";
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

const DIN = '"DIN Alternate", "Bahnschrift", "Roboto Condensed", "Arial Narrow", Arial, sans-serif';

window.run = async (session: string, args) => {
  let project: DisplayProject = await openProject("TotalControl.HMI", await getProjectFile(session));
  const got = await getCatalog(project.session, { canCompile: true, canUpload: false, structural: true } as never);
  if (!got) throw new Error("no catalog");
  const catalog = got.catalog;
  const log: string[] = [];

  // ---- a small font for live captions (the baked captions are 10 px DIN) ----------------
  let captionFont = project.fonts.find((f) => f.name === "din13")?.id;
  if (captionFont === undefined) {
    const typeface = await loadTypeface({ family: DIN, weight: 700 });
    const made = generateFont({ typeface, height: 13, characters: "ascii", name: "din13" });
    const answer = await addFont(project.session, made.fileName, base64(made.bytes));
    project = answer.project;
    captionFont = answer.id ?? project.fonts.find((f) => f.name === "din13")?.id;
    log.push(`font din13 -> id ${captionFont} (${made.fileName}, em ${made.emSize})`);
  }
  if (captionFont === undefined) throw new Error("no caption font");
  const FONT = { din24: 1, din32: 2, din28: 5, din20: 6, caption: captionFont };

  const before = docOf(project);
  let doc: Doc = before;
  const ctx = () => blockContext(project, catalog, doc);
  const pageIndex = (name: string) => {
    const i = doc.pages.findIndex((p) => p.name === name);
    if (i < 0) throw new Error("no page " + name);
    return i;
  };

  // ---- helpers ---------------------------------------------------------------------------
  const add = (page: string, spec: Spec, rect: Rect, useFree?: number[]) => {
    doc = addBlock(doc, pageIndex(page), { art: "sheet", parts: {}, ...spec } as BlockSpec, rect, ctx(), useFree ? { useFree } : {});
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
  const append = (text: string) => (old: string) => (old.trim() === "" ? text : old.replace(/\n+$/, "") + "\n" + text);
  const prepend = (text: string) => (old: string) => (old.trim() === "" ? text : text + "\n" + old);
  const withoutLines = (...gone: string[]) => (old: string) => old.split("\n").filter((l) => !gone.includes(l.trim())).join("\n");
  const entry = (type: number) => {
    const e = catalog.components.find((c) => c.type === type);
    if (!e) throw new Error("no catalog entry " + type);
    return e;
  };
  const appendComponent = (page: string, component: DisplayComponent) => editPage(page, (p) => withComponents(p, [...p.components, component]));
  const addPage = (name: string) => {
    doc = { ...doc, pages: [...doc.pages, renamedPage(newPage(doc, catalog, "blank"), name)] };
  };
  const idOf = (page: string, name: string) => doc.pages[pageIndex(page)].components.findIndex((c, i) => i > 0 && componentName(c) === name);
  const expectIds = (page: string, names: Record<string, number>) => {
    for (const [name, id] of Object.entries(names)) {
      const at = idOf(page, name);
      if (at !== id) throw new Error(`${page}.${name} is id ${at}, the contract says ${id}`);
    }
  };

  // Shared chrome of a setup page: back (id 1), header (2), home (3), then the header's fields (4...).
  const chrome = (page: string, title: string, backTo: string, fields: string[] = []) => {
    add(page, { name: "back", kind: "button", look: { icon: "left", label: "", variant: "tonal" }, report: "none" }, { x: 0, y: 0, w: 56, h: 48 });
    add(page, { name: "top", kind: "header", look: { label: title, options: [], textSize: 20, variant: "card" } }, { x: 56, y: 0, w: 368, h: 48 });
    add(page, { name: "home", kind: "button", look: { icon: "home", label: "", variant: "tonal" }, report: "none" }, { x: 424, y: 0, w: 56, h: 48 });
    if (fields.length > 0) {
      update(page, "top", (s) => ({ ...s, font: FONT.din20, textLength: 12, look: { ...s.look, labelLive: false, options: fields } }));
    }
    code(page, "back", "codesup", append(`page ${backTo}`));
    code(page, "home", "codesup", append("page main"));
  };

  // ======================= page 0 main: LOOPS and RACK in the free ids 4 and 5 ==============
  move("main", "bankDown", { x: 0, y: 52, w: 40, h: 48 });
  move("main", "pInf0", { x: 40, y: 52, w: 46, h: 48 });
  move("main", "pInf1", { x: 86, y: 52, w: 138, h: 48 });
  move("main", "bankUp", { x: 224, y: 52, w: 40, h: 48 });
  move("main", "pInf2", { x: 264, y: 52, w: 56, h: 48 });
  move("main", "edit", { x: 400, y: 52, w: 40, h: 48 });
  move("main", "menu", { x: 440, y: 52, w: 40, h: 48 });
  add("main", { name: "perfL", kind: "button", look: { icon: "loop", label: "Loops", variant: "tonal", layout: "stack" }, report: "release" }, { x: 320, y: 52, w: 40, h: 48 }, [4]);
  add("main", { name: "perfR", kind: "button", look: { icon: "amp", label: "Rack", variant: "tonal", layout: "stack" }, report: "release" }, { x: 360, y: 52, w: 40, h: 48 }, [5]);
  expectIds("main", { perfL: 4, perfR: 5, edit: 3, bankUp: 6, bankDown: 7, menu: 10, save: 16, pInf2: 36 });
  // sys1: the performance page the menu's back returns to.
  pageCode("main", "codesloadend", prepend("sys1=0"));
  code("menu", "back", "codesup", (old) => old.replace(/^\s*page main\s*$/m, "page sys1"));

  // ======================= page 3 preset: the summaries of the new types are longer ("DELAY 1270ms") ===
  update("preset", "msg%d", (sp) => ({ ...sp, font: FONT.din20 }));

  // ======================= page 4 message ====================================================
  move("message", "mtype", { x: 0, y: 100, w: 352, h: 48 });
  add(
    "message",
    { name: "mtypeX", kind: "toggle", look: { label: "MORE", labelLive: true, variant: "outline", deep: true, tone: "accent" }, stateBy: "firmware", firmware: ["state", "label"], report: "release", font: FONT.din20, textLength: 12 },
    { x: 352, y: 100, w: 128, h: 48 }
  );
  for (let i = 0; i < 5; i++) code("message", `mtypeS${i}`, "codesdown", append("mtypeX.picc=8"));
  // The three steppers. Their values have to hold names and words now ("CLEAN", "LINE EQ", "250ms"),
  // which the one-body stepper has no room for: its value is two fifths of its width. So each becomes
  // minus, a value tile and plus, as the bank row of main is built, with a live caption above. The
  // components keep their ids, names and types; the old art crops (num, val, chan) stay as plain crops
  // under the captions.
  const STEPPERS: { name: string; x: number; w: number; value: number; sample: string }[] = [
    { name: "num", x: 0, w: 172, value: 96, sample: "12" },
    { name: "val", x: 172, w: 188, value: 112, sample: "127" },
    { name: "chan", x: 360, w: 120, value: 44, sample: "1" },
  ];
  const SIDE = 38;
  for (const st of STEPPERS) {
    const P = pageIndex("message");
    const specs: BlockSpec[] = [
      { name: `${st.name}M`, kind: "button", art: "sheet", parts: { state: `${st.name}M`, touch: `${st.name}M` }, look: { icon: "minus", label: "", variant: "tonal" }, report: "both" },
      { name: `${st.name}P`, kind: "button", art: "sheet", parts: { state: `${st.name}P`, touch: `${st.name}P` }, look: { icon: "plus", label: "", variant: "tonal" }, report: "both" },
      { name: `${st.name}T`, kind: "tile", art: "sheet", parts: { label: `${st.name}T`, state: `${st.name}T`, touch: `${st.name}T` }, look: { label: st.sample, labelLive: true }, firmware: ["label"], report: "none", font: FONT.din24, textLength: 10 },
    ];
    doc = updatePageBlocks(doc, P, (now) => ({ record: now.record, blocks: now.blocks.flatMap((b) => (b.name === st.name ? specs : [b])) }));
    for (const part of ["M", "P"]) for (const section of ["codesdown", "codesup"]) code("message", st.name + part, section, (old) => removeGen(old, (name) => name === st.name));
    values("message", `${st.name}M`, { x: st.x, y: 164, w: SIDE, h: 52 });
    values("message", `${st.name}T`, { x: st.x + SIDE, y: 164, w: st.value, h: 52 });
    values("message", `${st.name}P`, { x: st.x + SIDE + st.value, y: 164, w: SIDE, h: 52 });
    values("message", st.name, { x: st.x + 1, y: 148, w: st.w - 2, h: 15 });
    for (const part of ["M", "P", "T"]) doc = regenerateBlock(doc, P, st.name + part, ctx());
  }
  const caption = (name: string, text: string, x: number, w: number) =>
    appendComponent(
      "message",
      withValues(newComponent(entry(TYPE.TEXT), name, { x, y: 148, w, h: 16 }), {
        sta: 0,
        style: 0,
        picc: 8,
        font: FONT.caption,
        pco: 42161,
        xcen: 1,
        ycen: 1,
        txt: text,
        txt_maxl: 10,
        isbr: 0,
        sendkey: 0,
      })
    );
  caption("numL", "NUMBER", 0, 172);
  caption("valL", "VALUE", 172, 188);
  caption("chanL", "CHANNEL", 360, 120);
  // The option button and the LOOPS / PICK button: an icon part (the old component, which still
  // reports the touch) and a live text beside it. The two never overlap, so either can be redrawn alone.
  update("message", "omni", (s) => ({ ...s, kind: "tile", look: { icon: "sync", label: "", labelLive: false, variant: "plate", tone: "positive", join: "right" }, report: "release" }));
  move("message", "omni", { x: 0, y: 216, w: 44, h: 56 });
  add("message", { name: "omniT", kind: "tile", look: { label: "ALL CH", labelLive: true, variant: "plate", tone: "positive", join: "left" }, firmware: ["label"], report: "none", font: FONT.din24, textLength: 10 }, { x: 44, y: 216, w: 116, h: 56 });
  update("message", "loopsBtn", (s) => ({ ...s, kind: "tile", look: { icon: "chevronRight", label: "", labelLive: false, variant: "plate", tone: "accent", join: "left" }, report: "release" }));
  move("message", "loopsBtn", { x: 276, y: 216, w: 44, h: 56 });
  add("message", { name: "loopsT", kind: "tile", look: { label: "LOOPS", labelLive: true, variant: "plate", tone: "accent", join: "right" }, firmware: ["label"], report: "none", font: FONT.din24, textLength: 8 }, { x: 160, y: 216, w: 116, h: 56 });
  code("message", "loopsBtn", "codesup", withoutLines("sys0=4", "page loops"));
  const lit = lines("loopsBtn.picc=9", "loopsT.picc=9");
  const dark = lines("loopsBtn.picc=8", "loopsT.picc=8");
  code("message", "loopsBtn", "codesdown", append(lit));
  code("message", "loopsBtn", "codesup", append(dark));
  code("message", "loopsT", "codesdown", append(lit));
  // The text part reports the touch as the button itself does: 65, page 4, id 31, release.
  code("message", "loopsT", "codesup", append(lines(dark, "printh 65 04 1F 00 FF FF FF")));
  code("message", "omniT", "codesup", append("printh 65 04 1E 00 FF FF FF"));
  // Two more actions, Double Tap (7) and On Leave (8). A segmented control draws eight segments at
  // most, so the row is built as the type row under it: the eight switch actions in the track
  // (actS7 is its new last segment) and On Leave as a button of its own at the right, as MORE is.
  move("message", "act", { x: 0, y: 52, w: 424, h: 48 });
  update("message", "act", (sp) => ({ ...sp, look: { ...sp.look, options: ["Off", "Press", "Release", "Long", "Long up", "Tap", "2nd", "2x tap"], textSize: 9 } }));
  add("message", { name: "actS8", kind: "toggle", look: { label: "Leave", variant: "outline", deep: true, tone: "accent", textSize: 11 }, stateBy: "firmware", firmware: ["state"], report: "release" }, { x: 424, y: 52, w: 56, h: 48 });
  // All nine stay one choice: the track's own code handles its eight, these lines the ninth.
  for (let i = 0; i < 8; i++) code("message", `actS${i}`, "codesdown", append("actS8.picc=8"));
  code("message", "actS8", "codesdown", append(lines(...[0, 1, 2, 3, 4, 5, 6, 7].map((i) => `actS${i}.picc=8`), "actS8.picc=9")));
  // The text half of the option button follows the state the firmware gives the icon half (omni.picc).
  {
    let timer = withValues(newComponent(entry(TYPE.TIMER), "optSync"), { tim: 50, en: 1 });
    timer = { ...timer, events: timer.events.map((e) => (e.section === "codestimer" ? { ...e, code: lines("if(omniT.picc!=omni.picc)", "{", "  omniT.picc=omni.picc", "}") } : e)) };
    appendComponent("message", timer);
  }
  expectIds("message", { mtypeX: 34, numL: 35, valL: 36, chanL: 37, omniT: 38, loopsT: 39, actS7: 40, actS8: 41, optSync: 42, omni: 30, loopsBtn: 31, clear: 32, actS6: 33, actS0: 6, actS5: 11 });

  // ======================= page 8 midi: the TAE button ========================================
  move("midi", "note", { x: 0, y: 200, w: 356, h: 72 });
  add("midi", { name: "taeBtn", kind: "button", look: { icon: "volume", label: "TAE" }, report: "release" }, { x: 356, y: 200, w: 124, h: 72 });
  expectIds("midi", { taeBtn: 19, note: 18 });

  // ======================= the two performance pages ==========================================
  const MODES = ["Presets", "Loops", "Rack"];
  const modeRow = (page: string, here: number) => {
    MODES.forEach((label, i) => {
      const rect = { x: i * 80, y: 92, w: 80, h: 88 };
      // The mode that is on is drawn lit and stays so; the other two are buttons.
      if (i === here) add(page, { name: `modeS${i}`, kind: "toggle", look: { label, variant: "fill", tone: "accent", textSize: 15 }, stateBy: "firmware", report: "release", value: 1 }, rect);
      else add(page, { name: `modeS${i}`, kind: "button", look: { label, variant: "tonal", textSize: 15 }, report: "release" }, rect);
    });
  };

  // ---- page 13 perfLoops ----
  addPage("perfLoops");
  modeRow("perfLoops", 1);
  add(
    "perfLoops",
    {
      name: "fs%d",
      kind: "toggle",
      look: { label: "LOOP", labelLive: true, variant: "outline", deep: true },
      stateBy: "firmware",
      firmware: ["state", "label"],
      report: "release",
      font: FONT.din28,
      textLength: 8,
      repeat: { count: 8, cols: 4, gapX: 0, gapY: 88, texts: ["L1", "L2", "L3", "L4", "L5", "L6", "L7", "S1"] },
    },
    { x: 0, y: 0, w: 120, h: 92 }
  );
  add(
    "perfLoops",
    { name: "fs7s2", kind: "toggle", look: { label: "S2", labelLive: true, variant: "outline", deep: true }, stateBy: "firmware", firmware: ["state", "label"], report: "release", font: FONT.din28, textLength: 8 },
    { x: 360, y: 92, w: 120, h: 62 }
  );
  add("perfLoops", { name: "save", kind: "toggle", look: { icon: "database", label: "Save", tone: "accent", variant: "outline" }, stateBy: "firmware", firmware: ["state"], report: "release" }, { x: 240, y: 92, w: 64, h: 88 });
  add("perfLoops", { name: "menu", kind: "button", look: { icon: "menu", label: "", variant: "tonal" }, report: "none" }, { x: 304, y: 92, w: 56, h: 88 });
  add("perfLoops", { name: "hold", kind: "banner", look: { label: "Hold 8", icon: "down", variant: "tonal", tone: "neutral", textSize: 12 } }, { x: 360, y: 154, w: 120, h: 26 });
  code("perfLoops", "menu", "codesup", append("page menu"));
  pageCode("perfLoops", "codesloadend", () => lines("sys1=13", "sendme"));
  for (let i = 0; i < 8; i++) values("perfLoops", `fs${i}`, { vscope: 1 });
  values("perfLoops", "fs7s2", { vscope: 1 });
  values("perfLoops", "save", { vscope: 1 });
  expectIds("perfLoops", { modeS0: 1, modeS1: 2, modeS2: 3, fs0: 4, fs7: 11, fs7s2: 12, save: 13, menu: 14, hold: 15 });

  // ---- page 14 perfRack ----
  addPage("perfRack");
  modeRow("perfRack", 2);
  add(
    "perfRack",
    { name: "fs%d", kind: "tile", look: { label: "PRESET", labelLive: true }, firmware: ["label"], report: "release", font: FONT.din28, textLength: 8, repeat: { count: 8, cols: 4, gapX: 0, gapY: 88, textPattern: "00%d" } },
    { x: 0, y: 0, w: 120, h: 92 }
  );
  add("perfRack", { name: "pageM", kind: "button", look: { icon: "minus", label: "", variant: "tonal" }, report: "both" }, { x: 240, y: 92, w: 48, h: 44 });
  add("perfRack", { name: "pageP", kind: "button", look: { icon: "plus", label: "", variant: "tonal" }, report: "both" }, { x: 384, y: 92, w: 48, h: 44 });
  add("perfRack", { name: "pageT", kind: "tile", look: { label: "001-008", labelLive: true }, firmware: ["label"], report: "none", font: FONT.din24, textLength: 8 }, { x: 288, y: 92, w: 96, h: 44 });
  add("perfRack", { name: "loopsT", kind: "tile", look: { label: "1 2 4 S1", labelLive: true, join: "left" }, firmware: ["label"], report: "none", font: FONT.din24, textLength: 20 }, { x: 284, y: 136, w: 196, h: 44 });
  add("perfRack", { name: "menu", kind: "button", look: { icon: "menu", label: "", variant: "tonal" }, report: "none" }, { x: 432, y: 92, w: 48, h: 44 });
  add("perfRack", { name: "loopsI", kind: "tile", look: { icon: "loop", label: "", labelLive: false, join: "right" }, report: "none" }, { x: 240, y: 136, w: 44, h: 44 });
  code("perfRack", "menu", "codesup", append("page menu"));
  pageCode("perfRack", "codesloadend", () => lines("sys1=14", "sendme"));
  for (let i = 0; i < 8; i++) values("perfRack", `fs${i}`, { vscope: 1 });
  values("perfRack", "pageT", { vscope: 1 });
  values("perfRack", "loopsT", { vscope: 1 });
  expectIds("perfRack", { modeS0: 1, modeS2: 3, fs0: 4, fs7: 11, pageM: 12, pageP: 13, pageT: 14, loopsT: 15, menu: 16, loopsI: 17 });

  // ---- page 15 types ----
  addPage("types");
  chrome("types", "Type", "message", ["Message"]);
  add(
    "types",
    {
      name: "t%d",
      kind: "toggle",
      look: { label: "", variant: "fill", tone: "accent" },
      stateBy: "firmware",
      firmware: ["state"],
      report: "release",
      repeat: { count: 14, cols: 4, gapX: 0, gapY: 0, texts: ["None", "CC", "PC", "Note", "Loops", "Rack", "TAE", "Mode", "Start-Stop", "Delay", "Bank", "Preset", "PC scroll", "CC scroll"] },
    },
    { x: 0, y: 52, w: 120, h: 55 }
  );
  pageCode("types", "codesloadend", () => "sendme");
  expectIds("types", { back: 1, top: 2, home: 3, topF0: 4, t0: 5, t13: 18 });

  // ---- page 16 pick ----
  addPage("pick");
  chrome("pick", "Pick", "message", ["For"]);
  add("pick", { name: "bankM", kind: "button", look: { icon: "minus", label: "", variant: "tonal" }, report: "both" }, { x: 0, y: 52, w: 56, h: 56 });
  add("pick", { name: "bankP", kind: "button", look: { icon: "plus", label: "", variant: "tonal" }, report: "both" }, { x: 424, y: 52, w: 56, h: 56 });
  add("pick", { name: "bankT", kind: "tile", look: { label: "001-008", labelLive: true, join: "right" }, firmware: ["label"], report: "none", font: FONT.din28, textLength: 8 }, { x: 56, y: 52, w: 144, h: 56 });
  add("pick", { name: "bankName", kind: "tile", look: { label: "VERSE", labelLive: true, join: "left", ink: "tone" }, firmware: ["label"], report: "none", font: FONT.din28, textLength: 8 }, { x: 200, y: 52, w: 224, h: 56 });
  add(
    "pick",
    { name: "p%d", kind: "tile", look: { label: "PRESET", labelLive: true }, firmware: ["label"], report: "release", font: FONT.din28, textLength: 8, repeat: { count: 8, cols: 4, gapX: 0, gapY: 0 } },
    { x: 0, y: 108, w: 120, h: 82 }
  );
  pageCode("pick", "codesloadend", () => "sendme");
  expectIds("pick", { back: 1, top: 2, home: 3, topF0: 4, bankM: 5, bankP: 6, bankT: 7, bankName: 8, p0: 9, p7: 16 });

  // ---- page 17 tae ----
  addPage("tae");
  chrome("tae", "TAE", "midi");
  // Two columns of four: channel and the first three functions at the left, the other four at the right.
  const CELLS = ["ch", "f0", "f1", "f2", "f3", "f4", "f5", "f6"];
  const cell = (i: number) => ({ x: i < 4 ? 0 : 240, y: 52 + (i % 4) * 42 });
  CELLS.forEach((name, i) => {
    const { x, y } = cell(i);
    add("tae", { name: `${name}M`, kind: "button", look: { icon: "minus", label: "", variant: "tonal" }, report: "both" }, { x: x + 92, y, w: 44, h: 42 });
    add("tae", { name: `${name}P`, kind: "button", look: { icon: "plus", label: "", variant: "tonal" }, report: "both" }, { x: x + 196, y, w: 44, h: 42 });
    add("tae", { name: `${name}T`, kind: "tile", look: { label: i === 0 ? "1" : String(79 + i), labelLive: true }, firmware: ["label"], report: "none", font: FONT.din24, textLength: 4 }, { x: x + 136, y, w: 60, h: 42 });
  });
  add("tae", { name: "note", kind: "banner", look: { label: "Set the same CC numbers in the TAE editor (MIDI SETTING).", tone: "neutral", variant: "tonal", textSize: 12 } }, { x: 0, y: 220, w: 480, h: 26 });
  add("tae", { name: "note2", kind: "banner", look: { label: "Delay: on/off only over MIDI.", tone: "neutral", variant: "tonal", icon: "clock", textSize: 12 } }, { x: 0, y: 246, w: 480, h: 26 });
  // The captions, drawn: a repeater fills its grid row by row.
  add(
    "tae",
    { name: "cap%d", kind: "tile", look: { label: "", labelLive: false, ink: "muted", align: "left", textSize: 13 }, report: "none", repeat: { count: 8, cols: 2, gapX: 148, gapY: 0, texts: ["Channel", "Delay", "FX loop", "Reverb", "Amp ctl", "SP EQ", "Comp", "Line EQ"] } },
    { x: 0, y: 52, w: 92, h: 42 }
  );
  pageCode("tae", "codesloadend", () => "sendme");
  expectIds("tae", { back: 1, top: 2, home: 3, chM: 4, chP: 5, chT: 6, f0M: 7, f0P: 8, f0T: 9, f6M: 25, f6P: 26, f6T: 27, note: 28 });

  assertIdsStable(before, doc, {});
  expectIds("main", { perfL: 4, perfR: 5 });
  const order = doc.pages.map((p) => p.name).join(" ");
  if (!order.endsWith("keybdA perfLoops perfRack types pick tae")) throw new Error("page order: " + order);

  // ---- pictures ---------------------------------------------------------------------------------
  const made = await materialiseOnServer(doc, project, catalog);
  project = made.project;
  doc = made.doc;
  log.push(...made.put.map((p) => `picture ${p.id} ${p.fileName} ${p.replaced ? "replaced" : "added"}`), ...made.notes);

  const loadImage = async (id: number) => createImageBitmap(await (await fetch(pictureUrl(project, id))).blob());
  const canvasOf = (w = 480, h = 272) => {
    const canvas = document.createElement("canvas");
    canvas.width = w;
    canvas.height = h;
    const c = canvas.getContext("2d", { willReadFrequently: true });
    if (!c) throw new Error("no canvas");
    return { canvas, c };
  };
  const putOwn = async (fileName: string, c: CanvasRenderingContext2D) => {
    const image = art.quantise565(c.getImageData(0, 0, 480, 272), true);
    const png = await art.encodePng(image);
    const existing = project.pictures.find((p) => p.fileName === fileName);
    const answer = await putPicture(project.session, { id: existing ? existing.id : null, fileName, file: base64(png), width: 480, height: 272, rgba: base64(image.data) });
    project = answer.project;
    if (answer.id === undefined) throw new Error("no picture id");
    log.push(`picture ${answer.id} ${fileName}`);
    return answer.id;
  };
  const theme = ctx().theme;
  const sheetsOf = (page: string) => {
    const record = readPageBlocks(doc.pages[pageIndex(page)]).record;
    if (record.sheets?.normal === undefined || record.sheets?.lit === undefined) throw new Error("no sheets on " + page);
    return { normal: record.sheets.normal, lit: record.sheets.lit };
  };

  // The loops page's third look, Keep: the normal sheet with every loop tile drawn again as
  // a raised plate in a dashed cream frame with a KEEP tab.
  {
    const { canvas, c } = canvasOf();
    c.drawImage(await loadImage(sheetsOf("loops").normal), 0, 0);
    const page = doc.pages[pageIndex("loops")];
    const hex = (v: string) => v;
    const cream = hex(theme.text ?? "#f6ead6");
    const raised = hex(theme.raised ?? "#2b241e");
    for (let i = 0; i < 9; i++) {
      const tile = page.components.find((comp, at) => at > 0 && componentName(comp) === `ls${i}`);
      if (!tile) throw new Error("no ls" + i);
      const r = rectOf(tile);
      const m = theme.spacing ?? 2;
      const b = { x: r.x + m, y: r.y + m, w: r.w - 2 * m, h: r.h - 2 * m };
      // the body: flat, so the live name reads on it
      c.fillStyle = hex(theme.surface ?? "#16120f");
      c.fillRect(r.x, r.y, r.w, r.h);
      c.fillStyle = raised;
      c.beginPath();
      c.roundRect(b.x, b.y, b.w, b.h, theme.radius ?? 3);
      c.fill();
      // the dashed frame, two pixels, on whole pixels
      c.save();
      c.strokeStyle = cream;
      c.lineWidth = 2;
      c.setLineDash([7, 5]);
      c.beginPath();
      c.roundRect(b.x + 1, b.y + 1, b.w - 2, b.h - 2, theme.radius ?? 3);
      c.stroke();
      c.restore();
      // the tab: KEEP in dark letters on cream, in the top left corner
      const tab = { x: b.x, y: b.y, w: 38, h: 13 };
      c.fillStyle = cream;
      c.beginPath();
      c.roundRect(tab.x, tab.y, tab.w, tab.h, [theme.radius ?? 3, 0, 3, 0]);
      c.fill();
      c.fillStyle = hex(theme.surface ?? "#16120f");
      c.font = `700 10px ${DIN}`;
      c.textBaseline = "alphabetic";
      c.textAlign = "center";
      c.fillText("KEEP", tab.x + tab.w / 2, tab.y + 10.5);
    }
    await putOwn("loops_keep.png", c);
    void canvas;
  }

  // The message page's own background: the normal sheet without the option button and the
  // LOOPS / PICK button, so that `vis NAME,0` leaves nothing of them on the screen.
  let messageBg: number;
  {
    const { c } = canvasOf();
    c.drawImage(await loadImage(sheetsOf("message").normal), 0, 0);
    c.save();
    c.beginPath();
    c.rect(0, 216, 320, 56);
    c.clip();
    art.drawBackdrop(c, theme, 480, 272);
    c.restore();
    messageBg = await putOwn("message_bg.png", c);
  }
  editPage("message", (p) => ({ ...p, components: p.components.map((comp, i) => (i === 0 ? withValues(comp, { sta: 2, pic: messageBg }) : comp)) }));

  // ---- what the engine thinks of the result -----------------------------------------------------
  const states: string[] = [];
  doc.pages.forEach((page, index) => {
    for (const s of checkPage(doc, index, ctx())) if (s.state !== "ok") states.push(`${page.name}.${s.name}: ${s.state} ${s.differences.map((d) => d.text).join("; ")}`);
  });

  // ---- screenshots of the pages as designed, and with everything lit ----------------------------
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
  const PIC = /^(pic|picc)$/;
  const relit = (page: DisplayPage, from: number, to: number, only?: (name: string) => boolean): DisplayPage => ({
    ...page,
    components: page.components.map((comp, i) => {
      if (i === 0 || (only && !only(componentName(comp)))) return comp;
      const v: Record<string, number> = {};
      for (const a of comp.attributes) if (PIC.test(a.name) && a.value === from) v[a.name] = to;
      return Object.keys(v).length ? withValues(comp, v) : comp;
    }),
  });
  const texts = (page: DisplayPage, t: Record<string, string>): DisplayPage => ({
    ...page,
    components: page.components.map((comp, i) => (i > 0 && componentName(comp) in t ? withValues(comp, { txt: t[componentName(comp)] }) : comp)),
  });
  const SHOTS: [string, string][] = [
    ["00-main", "main"],
    ["03-preset", "preset"],
    ["04-message", "message"],
    ["05-loops", "loops"],
    ["08-midi", "midi"],
    ["13-perfLoops", "perfLoops"],
    ["14-perfRack", "perfRack"],
    ["15-types", "types"],
    ["16-pick", "pick"],
    ["17-tae", "tae"],
  ];
  for (const [file, name] of SHOTS) {
    const page = doc.pages[pageIndex(name)];
    const { normal, lit: litId } = sheetsOf(name);
    shoot(`${file}.png`, page);
    shoot(`${file}-lit.png`, relit(page, normal, litId));
  }
  // The loops page with the three states side by side: keep, on, off.
  {
    const page = doc.pages[pageIndex("loops")];
    const { normal, lit: litId } = sheetsOf("loops");
    const keep = project.pictures.find((p) => p.fileName === "loops_keep.png")!.id;
    let demo = relit(page, normal, keep, (n) => ["ls0", "ls3", "ls4", "ls8"].includes(n));
    demo = relit(demo, normal, litId, (n) => ["ls1", "ls5", "ls6"].includes(n));
    demo = texts(demo, { ls0: "COMP", ls1: "DRIVE", ls2: "FUZZ", ls3: "CHORUS", ls4: "PHASER", ls5: "DELAY", ls6: "REVERB", ls7: "S1", ls8: "S2", topF0: "B04 A MSG 3" });
    shoot("05-loops-keep.png", demo);
  }
  // Texts at their longest, to see what fits.
  {
    let m = texts(doc.pages[pageIndex("message")], { mtypeX: "START-STOP", numL: "FUNCTION", valL: "VELOCITY", chanL: "CHANNEL", omniT: "CONTINUE", loopsT: "LOOPS", numT: "LINE EQ", valT: "OVERDRIV", chanT: "16", topF0: "B04 A MSG 3" });
    const s = sheetsOf("message");
    m = relit(m, s.normal, s.lit, (n) => ["mtypeX", "omni", "omniT"].includes(n));
    shoot("x-message-long.png", m);
    shoot("x-message-hidden.png", { ...m, components: m.components.filter((comp, i) => i === 0 || !["omni", "omniT", "loopsBtn", "loopsT"].includes(componentName(comp))) });
    shoot("x-main-long.png", texts(doc.pages[pageIndex("main")], { pInf0: "15", pInf1: "OVERDRIV", pInf2: "240", loop0: "OVERDRIV" }));
    const r = sheetsOf("perfRack");
    let pr = texts(doc.pages[pageIndex("perfRack")], { loopsT: "1 2 3 4 5 6 7 S1 S2", pageT: "121-128", fs0: "OVERDRIV", fs1: "CLEAN", fs2: "CRUNCH", fs3: "LEAD", fs4: "AMBIENT", fs5: "SOLO", fs6: "012", fs7: "FUNK" });
    pr = relit(pr, r.normal, r.lit, (n) => n === "fs2");
    shoot("x-perfRack-long.png", pr);
    const l = sheetsOf("perfLoops");
    let pl = texts(doc.pages[pageIndex("perfLoops")], { fs0: "OVERDRIV", fs1: "COMP", fs2: "CHORUS", fs3: "PHASER", fs4: "DELAY", fs5: "REVERB", fs6: "TREMOLO", fs7: "CLEAN", fs7s2: "LEAD" });
    pl = relit(pl, l.normal, l.lit, (n) => ["fs1", "fs4", "fs5", "fs7s2", "save"].includes(n));
    shoot("x-perfLoops-long.png", pl);
    const p = sheetsOf("pick");
    let pk = texts(doc.pages[pageIndex("pick")], { topF0: "RACK PRESET", bankT: "121-128", bankName: "OVERDRIV", p0: "OVERDRIV", p1: "B04 A", p2: "012" });
    pk = relit(pk, p.normal, p.lit, (n) => n === "p1");
    shoot("x-pick-long.png", pk);
    const t = sheetsOf("types");
    shoot("x-types-one.png", relit(texts(doc.pages[pageIndex("types")], { topF0: "B04 A MSG 3" }), t.normal, t.lit, (n) => n === "t6"));
    shoot("x-preset-long.png", texts(doc.pages[pageIndex("preset")], { msg0: "NOTE OFF 60", msg1: "DELAY 1270ms", msg2: "MODE PRESETS", msg3: "TAE AMP CTL", msg4: "RACK 012 T", msg5: "CC127 SCR -", msg6: "ENG B04 A", msg7: "-", topF0: "B04 A" }));
    shoot("x-tae-long.png", texts(doc.pages[pageIndex("tae")], { chT: "16", f0T: "OFF", f1T: "81", f5T: "OFF" }));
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
      for (const s of checkPage(after, index, ctx2)) if (s.state !== "ok") states.push(`after save: ${page.name}.${s.name}: ${s.state} ${s.differences.map((d) => d.text).join("; ")}`);
    });
    log.push(...answer.changes.slice(0, 60));
  }
  return {
    session: saved,
    files,
    log,
    states,
    idChanges,
    warnings,
    pictures: project.pictures.map((p) => `${p.id} ${p.fileName}`),
    fonts: project.fonts.map((f) => `${f.id} ${f.name} ${f.height}`),
  };
};
