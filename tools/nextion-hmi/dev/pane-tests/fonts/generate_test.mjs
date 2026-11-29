// End-to-end proof for the pane's font generator (fonts/generate in the web app).
//
//   1. generate fonts in headless Chrome from real typefaces
//   2. round trip: the bytes, read by nextion_hmi/fonts.py and by the server's
//      atlas (GET /api/font), must give the pixels that were rasterised
//   3. add them to a scratch project through the test server, put text
//      components on a new page that use them, nextion-compile -> 0 errors
//   4. open that project in the headless editor (nxed), save the editor's own
//      rendering of every text component, and compare it pixel by pixel with
//      what the pane draws (render.ts drawComponent with the server's atlases)
//
// Needs, already running and all your own (see dev/README.md):
//   NEXTION_COMPILE_HOME, NEXTION_HMI_HOME exported
//   hmi-server --port $HMI_PORT (default 8405)
//   vite --port $VITE_PORT --strictPort (default 5205) with VITE_HMI_SERVER pointing at that server
//
//   node dev/pane-tests/fonts/generate_test.mjs [--out DIR] [--skip-editor]
//
// Exit status 0 only if every step passed. Nothing is uploaded anywhere.
import { spawnSync } from "node:child_process";
import { copyFileSync, mkdirSync, readFileSync, rmSync, writeFileSync, existsSync, chmodSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { homedir } from "node:os";
import { launch } from "../../cdp.mjs";

const HERE = dirname(fileURLToPath(import.meta.url));
const TOOL = resolve(HERE, "../../..");
const APP = process.env.PANE_ROOT ?? join(homedir(), "projects/totalcontrol");
const SERVER = `http://127.0.0.1:${process.env.HMI_PORT ?? 8405}`;
const VITE = `http://127.0.0.1:${process.env.VITE_PORT ?? 5205}`;
const args = process.argv.slice(2);
const flag = (name) => args.includes(name);
const option = (name, fallback) => (args.includes(name) ? args[args.indexOf(name) + 1] : fallback);
const OUT = resolve(option("--out", join(homedir(), ".local/share/nextion-hmi-dev/scratch/z2/proof")));
const SAMPLE = option("--sample", join(homedir(), ".local/share/nextion-hmi-dev/samples/total.HMI"));
const HARNESS = "zz-fontgen-harness.html";

const TYPEFACES = {
  fira: join(homedir(), "Library/Fonts/FiraSans-Regular.ttf"),
  arial: "/System/Library/Fonts/Supplemental/Arial.ttf",
};

// The fonts to make. `typeface` is a key of TYPEFACES, or { family, weight } for one the browser has.
const FONTS = [
  { key: "fira32", typeface: "fira", options: { height: 32, characters: "ascii", name: "ZG Fira 32" } },
  { key: "fira20l1", typeface: "fira", options: { height: 20, characters: "latin1", name: "ZG Fira 20 L1" } },
  { key: "fira24set", typeface: "fira", options: { height: 24, characters: { chars: "0123456789:.-+% BPMbpm€°µ" }, name: "ZG Fira 24 set" } },
  { key: "fira16mono", typeface: "fira", options: { height: 16, characters: "ascii", antialias: false, name: "ZG Fira 16 mono" } },
  { key: "arial30", typeface: "arial", options: { height: 30, characters: "ascii", name: "ZG Arial 30" } },
  { key: "cond22", typeface: { family: '"Avenir Next Condensed", "Arial Narrow", sans-serif', weight: 600 }, wish: { size: 22, measure: "em", boxHeight: 34 }, options: { letterSpacing: 1 } },
];

// Text components on the test page. `txt` is the file's bytes, one JS character per byte.
const utf8 = (text) => String.fromCharCode(...new TextEncoder().encode(text));
const CASES = [
  { font: "fira32", txt: "Hamburgefonstiv 0123", w: 320, h: 40, xcen: 1, ycen: 1 },
  { font: "fira32", txt: "jfj (fjord) Wy_|", w: 260, h: 36, xcen: 0, ycen: 0, bco: 65535, pco: 0 },
  { font: "fira32", txt: "The quick brown fox jumps over", w: 150, h: 104, xcen: 0, ycen: 0, isbr: 1, spay: 2 },
  { font: "fira20l1", txt: "Straße été Ångström 20° ¿qué?", w: 320, h: 26, xcen: 1, ycen: 1 },
  { font: "fira24set", txt: utf8("120 BPM +5% 3€ 20° Q9"), w: 280, h: 30, xcen: 2, ycen: 1, pco: 2047 },
  { font: "fira16mono", txt: "Mono 16: The quick brown fox", w: 300, h: 20, xcen: 0, ycen: 1 },
  { font: "arial30", txt: "Arial (gjpqy) 30 fj", w: 300, h: 34, xcen: 1, ycen: 1 },
  { font: "cond22", txt: "PRESET 12 Clean jy", w: 220, h: 34, xcen: 1, ycen: 1, spax: 1, bco: 2113, pco: 65504 },
];

const log = (...parts) => console.log(...parts);
let failed = 0;
const check = (ok, text) => {
  log(`${ok ? "ok  " : "FAIL"} ${text}`);
  if (!ok) failed++;
  return ok;
};

async function api(path, { method = "GET", json, body, raw } = {}) {
  const response = await fetch(SERVER + path, {
    method,
    headers: { Origin: VITE, ...(json ? { "Content-Type": "application/json" } : body ? { "Content-Type": "application/octet-stream" } : {}) },
    body: json ? JSON.stringify(json) : body,
  });
  if (!response.ok) throw new Error(`${method} ${path}: ${response.status} ${await response.text()}`);
  return raw ? new Uint8Array(await response.arrayBuffer()) : response.json();
}

const python = (code, ...argv) => {
  const result = spawnSync("python3", ["-c", code, ...argv], { encoding: "utf8", cwd: TOOL, maxBuffer: 1 << 26 });
  if (result.status !== 0) throw new Error(result.stderr);
  return result.stdout.trim();
};

// Same digest as T.digest in the page: per glyph code, advance, left, right, then the coverage bytes.
const DIGEST_PY = `
import sys, hashlib, struct
from nextion_hmi.fonts import load_font
font = load_font(open(sys.argv[1], "rb").read())
h = hashlib.sha256()
pixels = 0
for code in font.code_points():
    m = font.metrics(code)
    w, hgt, px = font.glyph(code)
    h.update(struct.pack("<HBBB", code, m.advance, m.left, m.right)); h.update(px); pixels += len(px)
print(h.hexdigest(), len(font), pixels, font.name, font.encoding, font.height)
`;

const IN_PAGE = readFileSync(join(HERE, "in_page.js"), "utf8");

const dataUrlBytes = (url) => Buffer.from(url.slice(url.indexOf(",") + 1), "base64");

async function main() {
  mkdirSync(OUT, { recursive: true });
  copyFileSync(join(HERE, "harness.html"), join(APP, HARNESS));
  let page;
  try {
    page = await launch(`${VITE}/${HARNESS}`, join(OUT, "chrome-profile"), [1200, 900]);
    // The dev server reloads the page whenever a module it uses is saved (the app is
    // being worked on). State made in the page is rebuilt then: `keep` remembers how.
    const setup = [];
    const ready = async () => {
      if (await page.eval("typeof T === 'object' && window.harnessReady === true")) return;
      await page.waitFor("window.harnessReady === true", 30000);
      await page.eval(IN_PAGE);
      for (const expression of setup) await page.eval(expression);
    };
    const call = async (expression, keep = false) => {
      for (let attempt = 0; ; attempt++) {
        await ready();
        const value = await page.eval(expression);
        if (value !== undefined || attempt >= 2) {
          if (keep) setup.push(expression);
          return value;
        }
      }
    };

    // ---- 1. generate ----------------------------------------------------------
    log("\n== 1. generate");
    for (const [key, path] of Object.entries(TYPEFACES)) {
      const info = await call(`T.typeface(${JSON.stringify(key)}, ${JSON.stringify(readFileSync(path).toString("base64"))})`, true);
      log(`typeface ${key}: ${info.label}, ${JSON.stringify(info.file)}, metrics ${JSON.stringify(info.metrics)}`);
    }
    const made = {};
    for (const font of FONTS) {
      let typefaceKey = font.typeface;
      if (typeof typefaceKey !== "string") {
        typefaceKey = font.key + "-face";
        const info = await call(`T.typeface(${JSON.stringify(typefaceKey)}, ${JSON.stringify(font.typeface)})`, true);
        log(`typeface ${typefaceKey}: ${info.label} (browser family, drawn with ${await call(`H.gen.resolvedFamily(${JSON.stringify(font.typeface.family)})`)}), metrics ${JSON.stringify(info.metrics)}`);
      }
      const result = await call(`T.make(${JSON.stringify(font.key)}, ${JSON.stringify(typefaceKey)}, ${JSON.stringify(font.options)}, ${JSON.stringify(font.wish ?? null)})`, true);
      if (!result) throw new Error(`generating ${font.key} failed: ${page.logs.slice(-3).join(" | ")}`);
      const { b64, ...info } = result;
      made[font.key] = info;
      writeFileSync(join(OUT, `${font.key}.zi`), Buffer.from(b64, "base64"));
      log(`${font.key}: "${info.name}" ${info.encoding} ${info.height}px, em ${info.emSize.toFixed(3)}px, baseline row ${info.baseline} (shift ${info.baselineShift}), ${info.glyphs} glyphs, ${info.size} bytes, ${info.ms} ms` +
          `, missing ${info.missing.length}, clipped ${info.clipped.length}${info.suggestion ? ", suggestion " + JSON.stringify(info.suggestion) : ""}`);
      check(info.readBackSame, `${font.key}: readZi(bytes) gives back the generated glyphs`);
    }

    // ---- 2. round trip through the Python decoder ---------------------------------
    log("\n== 2. round trip (nextion_hmi/fonts.py)");
    for (const font of FONTS) {
      const [hash, count, pixels, ...rest] = python(DIGEST_PY, join(OUT, `${font.key}.zi`)).split(" ");
      const info = made[font.key];
      check(hash === info.hash && Number(count) === info.glyphs && Number(pixels) === info.pixels,
        `${font.key}: fonts.py decodes ${count} glyphs, ${pixels} pixels, identical to what was rasterised (sha256 ${hash.slice(0, 12)}); header reads "${rest.join(" ")}"`);
    }

    // ---- 3. into a project, through the server ---------------------------------------
    log("\n== 3. project");
    let project = await api("/api/open?name=fonttest.HMI", { method: "POST", body: readFileSync(SAMPLE) });
    const session = project.session;
    const ids = {};
    for (const font of FONTS) {
      const answer = await api("/api/font", { method: "POST", json: { session, fileName: made[font.key].fileName, file: readFileSync(join(OUT, `${font.key}.zi`)).toString("base64") } });
      project = answer.project;
      ids[font.key] = answer.id ?? project.fonts.length - 1;
      const listed = project.fonts.find((f) => f.id === ids[font.key]);
      check(listed && listed.name === made[font.key].name && listed.height === made[font.key].height && listed.encoding === made[font.key].encoding,
        `${font.key}: server added it as font ${ids[font.key]} (${listed?.name}, ${listed?.encoding}, ${listed?.height}px)`);
      const atlas = await call(`T.atlasCheck(${JSON.stringify(session)}, ${ids[font.key]}, ${JSON.stringify(font.key)})`);
      check(atlas && atlas.badGlyphs === 0 && atlas.absent === 0 && atlas.glyphs === made[font.key].glyphs && atlas.sameMetrics,
        `${font.key}: GET /api/font atlas: ${atlas?.glyphs} glyphs, ${atlas?.pixels} pixels compared, ${atlas?.badPixels} differ, ${atlas?.absent} absent; missingAdvance ${atlas?.missingAdvance}, codeMask 0x${atlas?.codeMask?.toString(16)} (atlasFromZi agrees: ${atlas?.sameMetrics})`);
    }

    const catalog = await api(`/api/catalog?session=${session}`);
    const textType = catalog.components.find((c) => c.typeName === "text");
    const withValues = (attributes, values) => attributes.map((a) => (a.name in values ? { ...a, value: values[a.name] } : a));
    // Everything stays on the 480x272 screen (the editor draws only what is on it):
    // the tall wrapped case in a column of its own on the right.
    let y = 2;
    const components = CASES.map((c, index) => {
      const column = c.h > 60;
      const values = { objname: `zg${index}`, x: column ? 328 : 4, y: column ? 2 : y, w: c.w, h: c.h, sta: 1, style: 0, font: ids[c.font], bco: c.bco ?? 0, pco: c.pco ?? 65535,
        xcen: c.xcen, ycen: c.ycen, isbr: c.isbr ?? 0, spax: c.spax ?? 0, spay: c.spay ?? 0, txt_maxl: Math.max(10, c.txt.length), txt: c.txt };
      if (!column) y += c.h + 2;
      if (values.x + c.w > project.width || values.y + c.h > project.height) throw new Error(`case ${index} does not fit the screen`);
      return { key: null, type: textType.type, typeName: textType.typeName, attributes: withValues(textType.attributes, values), events: textType.events };
    });
    const first = project.pages[0].components[0];
    const pageComponent = { ...first, key: null, attributes: withValues(first.attributes, { objname: "fonttest", sta: 1, bco: 31 }), events: first.events.map((e) => ({ ...e, code: "" })) };
    const pages = [...project.pages, { key: null, entry: "", name: "fonttest", template: "blank", components: [pageComponent, ...components] }];
    const saved = await api("/api/save", { method: "POST", json: { session, program: project.program, macros: project.macros, pages } });
    project = saved.project;
    const pageIndex = project.pages.findIndex((p) => p.name === "fonttest");
    check(pageIndex >= 0 && project.pages[pageIndex].components.length === CASES.length + 1, `saved page "fonttest" (page ${pageIndex}) with ${CASES.length} text components`);
    const hmi = join(OUT, "fonttest.HMI");
    writeFileSync(hmi, await api(`/api/file?session=${session}`, { raw: true }));

    if (flag("--skip-editor")) return;

    // ---- 4. the editor accepts it -------------------------------------------------------
    log("\n== 4. nextion-compile");
    const tft = join(OUT, "fonttest.tft");
    rmSync(tft, { force: true });
    const compile = spawnSync(join(TOOL, "nextion-compile"), [hmi, tft], { encoding: "utf8" });
    const report = (compile.stdout + compile.stderr).trim();
    writeFileSync(join(OUT, "compile.log"), report + "\n");
    log(report.split("\n").slice(-6).join("\n"));
    check(compile.status === 0 && existsSync(tft) && /\b0 Errors?\b/i.test(report), `nextion-compile: exit ${compile.status}, .tft ${existsSync(tft) ? readFileSync(tft).length + " bytes" : "missing"}`);

    // ---- 5. the editor draws it as the pane does ---------------------------------------------
    log("\n== 5. editor rendering against the pane's");
    const copy = join(OUT, "fonttest-nxed.HMI");
    copyFileSync(hmi, copy);
    chmodSync(copy, 0o644);
    const nxed = (...argv) => spawnSync("python3", [join(TOOL, "dev/nxed"), ...argv], { encoding: "utf8" });
    const ask = (command) => nxed("ask", command).stdout.trim();
    const win = (path) => "Z:" + path.replaceAll("/", "\\");
    const started = nxed("start", copy);
    if (!check(started.status === 0, `nxed start: ${started.stdout.trim().split("\n").pop()}`)) return;
    try {
      await call(`(T.project = ${JSON.stringify(project)}, true)`, true);
      log("select page:", ask(`call pageadmin1 selectindex ${pageIndex}`));
      await new Promise((r) => setTimeout(r, 2500));
      const shot = join(OUT, "editor-main.png");
      ask(`shot ${win(shot)}|main`);
      let worst = 0;
      for (let index = 0; index < CASES.length; index++) {
        const file = join(OUT, `case${index}-editor.png`);
        rmSync(file, { force: true });
        const answer = ask(`saveimg ${win(file)}|TFTEDIT0@allobjedits[${index + 1}]|mybm`);
        if (!existsSync(file)) { check(false, `case ${index}: the editor gave no picture (${answer})`); continue; }
        const pane = await call(`T.render(T.project, ${pageIndex}, ${index + 1}).catch((e) => ({ error: String(e && e.stack || e) }))`);
        if (!pane || pane.error) { check(false, `case ${index}: the pane could not draw it: ${pane?.error ?? page.logs.slice(-3).join(" | ")}`); continue; }
        writeFileSync(join(OUT, `case${index}-pane.png`), dataUrlBytes(pane.url));
        const result = await call(`T.compare(${JSON.stringify("data:image/png;base64," + readFileSync(file).toString("base64"))}, ${JSON.stringify(pane.url)})`);
        const c = CASES[index];
        if (!result.sameSize) { check(false, `case ${index}: sizes differ, editor ${result.editor}, pane ${result.pane}`); continue; }
        writeFileSync(join(OUT, `case${index}-sheet.png`), dataUrlBytes(result.sheet));
        worst = Math.max(worst, result.over8);
        check(pane.atlas && result.over8 === 0,
          `case ${index} (${c.font}, ${JSON.stringify(c.txt.length > 24 ? c.txt.slice(0, 24) + "..." : c.txt)}, ${result.w}x${result.h}): ${result.ink} pixels of text in the editor's picture; ` +
          `${result.differ} of ${result.pixels} pixels differ at all, ${result.over8} by more than 8/255, largest difference ${result.most}/255`);
      }
      log(`sheets (editor, pane, difference; 3x): ${join(OUT, "case*-sheet.png")}`);
    } finally {
      nxed("stop");
    }
  } finally {
    rmSync(join(APP, HARNESS), { force: true });
    if (page) await page.close();
  }
}

await main().catch((error) => { console.error(error); failed++; });
log(failed ? `\n${failed} check(s) FAILED` : "\nall checks passed");
process.exit(failed ? 1 : 0);
