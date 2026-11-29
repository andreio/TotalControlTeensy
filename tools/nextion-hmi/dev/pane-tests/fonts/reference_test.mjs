// How close the pane's generator comes to Nextion Editor's own, for the same
// typeface and height: metrics (advance, overhangs, where a capital sits) and
// pixels. The two rasterise differently (the editor: GDI+ with hinting; the
// pane: the browser), so the pixels are not expected to be equal; this says by
// how much they are not.
//
//   node dev/pane-tests/fonts/reference_test.mjs REFDIR [--out DIR]
//
// REFDIR holds fonts made with editor_font.py, named <typeface><height>_....zi
// with <typeface> "fira" (Fira Sans Regular) or "arial". Needs vite running
// (VITE_PORT, default 5205); see generate_test.mjs.
import { copyFileSync, mkdirSync, readdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { homedir } from "node:os";
import { launch } from "../../cdp.mjs";

const HERE = dirname(fileURLToPath(import.meta.url));
const APP = process.env.PANE_ROOT ?? join(homedir(), "projects/totalcontrol");
const VITE = `http://127.0.0.1:${process.env.VITE_PORT ?? 5205}`;
const args = process.argv.slice(2);
const refs = args[0];
if (!refs) { console.error("usage: reference_test.mjs REFDIR [--out DIR]"); process.exit(2); }
const OUT = resolve(args.includes("--out") ? args[args.indexOf("--out") + 1] : join(homedir(), ".local/share/nextion-hmi-dev/scratch/z2/proof"));
const HARNESS = "zz-fontgen-harness.html";
const TYPEFACES = { fira: join(homedir(), "Library/Fonts/FiraSans-Regular.ttf"), arial: "/System/Library/Fonts/Supplemental/Arial.ttf" };

mkdirSync(OUT, { recursive: true });
copyFileSync(join(HERE, "harness.html"), join(APP, HARNESS));
let page;
try {
  page = await launch(`${VITE}/${HARNESS}`, join(OUT, "chrome-profile"), [1200, 900]);
  const IN_PAGE = readFileSync(join(HERE, "in_page.js"), "utf8");
  const setup = [];
  const call = async (expression, keep = false) => {
    for (let attempt = 0; ; attempt++) {
      if (!(await page.eval("typeof T === 'object' && window.harnessReady === true"))) {
        await page.waitFor("window.harnessReady === true", 30000);
        await page.eval(IN_PAGE);
        for (const again of setup) await page.eval(again);
      }
      const value = await page.eval(expression);
      if (value !== undefined || attempt >= 2) { if (keep) setup.push(expression); return value; }
    }
  };
  for (const [key, path] of Object.entries(TYPEFACES)) await call(`T.typeface(${JSON.stringify(key)}, ${JSON.stringify(readFileSync(path).toString("base64"))}).then(() => true)`, true);
  const files = readdirSync(refs).map((name) => ({ name, match: /^(fira|arial)(\d+)_.*\.zi$/.exec(name) })).filter((f) => f.match)
    .sort((a, b) => a.match[1].localeCompare(b.match[1]) || Number(a.match[2]) - Number(b.match[2]));
  console.log("font                     em     capital rows  (editor)   advance same/±1   left  right  width   pixels: equal  ±1 level  mean diff  ink    | baselines aligned: equal  ±1");
  const totals = { glyphs: 0, advanceSame: 0, advanceOff1: 0, leftSame: 0, rightSame: 0, baselineSame: 0, fonts: 0 };
  for (const { name, match } of files) {
    const r = await call(`T.reference(${JSON.stringify(match[1])}, ${JSON.stringify(readFileSync(join(refs, name)).toString("base64"))}, "Hamburgefonstiv 0123 (gjpqy) fj").catch((e) => ({ error: String(e) }))`);
    if (!r || r.error) { console.log(`${name.padEnd(24)} not compared: ${r?.error ?? page.logs.slice(-2).join(" | ")}`); continue; }
    writeFileSync(join(OUT, `reference-${name.replace(/\.zi$/, "")}.png`), Buffer.from(r.sheet.slice(r.sheet.indexOf(",") + 1), "base64"));
    const a = r.asPlaced, b = r.baselinesAligned;
    totals.fonts++; totals.glyphs += r.glyphs; totals.advanceSame += r.advanceSame; totals.advanceOff1 += r.advanceOff1; totals.leftSame += r.leftSame; totals.rightSame += r.rightSame;
    if (r.capitalRowsOurs[1] === r.capitalRowsTheirs[1]) totals.baselineSame++;
    console.log(`${name.padEnd(24)} ${String(r.emOurs).padEnd(6)} ${String(r.capitalRowsOurs).padEnd(7)} ${("(" + r.capitalRowsTheirs + ")").padEnd(10)}` +
      `    ${String(r.advanceSame).padStart(3)}/${String(r.advanceOff1).padStart(2)} of ${r.glyphs}   ${String(r.leftSame).padStart(3)}   ${String(r.rightSame).padStart(3)}   ${r.lineWidthRatio.toFixed(3)}` +
      `   ${String(a.equal).padStart(5)}%  ${String(a.within1Level).padStart(5)}%   ${a.meanLevelDifference.toFixed(2)}     ${a.inkRatio.toFixed(2)}` +
      (b ? `   | ${String(b.equal).padStart(5)}%  ${String(b.within1Level).padStart(5)}%` : "   | (same row)"));
  }
  console.log(`\n${totals.fonts} fonts, ${totals.glyphs} glyphs: advance equal for ${totals.advanceSame} (${(100 * totals.advanceSame / totals.glyphs).toFixed(1)}%), one pixel off for ${totals.advanceOff1}; ` +
    `left overhang equal for ${totals.leftSame}, right for ${totals.rightSame}; the capital H ends on the same row in ${totals.baselineSame} of ${totals.fonts} fonts`);
  console.log(`sheets (editor's font above ours, on black and on white, 3x): ${join(OUT, "reference-*.png")}`);
} finally {
  rmSync(join(APP, HARNESS), { force: true });
  if (page) await page.close();
}
