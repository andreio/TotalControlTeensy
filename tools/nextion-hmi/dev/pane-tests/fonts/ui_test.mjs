// The FontGenerator component in headless Chrome: mounts it alone, drives its
// controls, takes screenshots, presses "Add to project" and checks the file
// it hands over with the Python decoder.
//
//   node dev/pane-tests/fonts/ui_test.mjs [--out DIR]
//
// Needs vite running (VITE_PORT, default 5205). Look at the screenshots.
import { spawnSync } from "node:child_process";
import { copyFileSync, mkdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { homedir } from "node:os";
import { launch } from "../../cdp.mjs";

const HERE = dirname(fileURLToPath(import.meta.url));
const TOOL = resolve(HERE, "../../..");
const APP = process.env.PANE_ROOT ?? join(homedir(), "projects/totalcontrol");
const VITE = `http://127.0.0.1:${process.env.VITE_PORT ?? 5205}`;
const args = process.argv.slice(2);
const OUT = resolve(args.includes("--out") ? args[args.indexOf("--out") + 1] : join(homedir(), ".local/share/nextion-hmi-dev/scratch/z2/proof"));
const HARNESS = "zz-fontgen-harness.html";
const FILE = join(homedir(), "Library/Fonts/FiraSans-Regular.ttf");

let failed = 0;
const check = (ok, text) => { console.log(`${ok ? "ok  " : "FAIL"} ${text}`); if (!ok) failed++; return ok; };
const decode = (path) => {
  const result = spawnSync("python3", ["-c", `
import sys
from nextion_hmi.fonts import load_font
f = load_font(open(sys.argv[1], "rb").read())
for c in f.code_points(): f.glyph(c)
print("%s|%s|%d|%d" % (f.name, f.encoding, f.height, len(f)))`, path], { encoding: "utf8", cwd: TOOL });
  return result.status === 0 ? result.stdout.trim().split("|") : ["ERROR " + result.stderr.trim().split("\n").pop()];
};

mkdirSync(OUT, { recursive: true });
copyFileSync(join(HERE, "harness.html"), join(APP, HARNESS));
let page;
try {
  page = await launch(`${VITE}/${HARNESS}`, join(OUT, "chrome-profile"), [1000, 900]);
  await page.waitFor("window.harnessReady === true", 30000);
  await page.eval(readFileSync(join(HERE, "in_page.js"), "utf8"));
  const facts = () => page.eval(`document.querySelector("[data-font-facts]")?.textContent ?? null`);
  const notes = () => page.eval(`Array.from(document.querySelectorAll("[data-font-note]"), (n) => n.textContent)`);
  const pick = async (control, optionIndex) => {
    await page.clickEl(`document.querySelector('[data-control="${control}"]')`);
    await page.waitFor(`document.querySelectorAll('[role="option"]').length > 0`);
    await page.clickEl(`document.querySelectorAll('[role="option"]')[${optionIndex}]`);
    await page.waitFor(`document.querySelectorAll('[role="option"]').length === 0`);
    await page.sleep(200);
  };

  await page.eval(`T.mount({ takenNames: ["Bahns 32"] })`);
  await page.waitFor(`!!document.querySelector("[data-font-facts]")`);
  await page.sleep(300);
  await page.shot(join(OUT, "ui-1-default.png"));
  const first = await facts();
  console.log("default:", first);
  let dark = await page.eval(`T.previewInk("dark")`), light = await page.eval(`T.previewInk("light")`);
  check(dark.ink > 200 && dark.brightest === 255 && light.ink === dark.ink && light.brightest === 0, `previews drawn from the glyphs: ${dark.ink} pixels of text on dark (white), ${light.ink} on light (black), canvas ${dark.w}x${dark.h}`);

  // height 32 by its chip
  await page.clickEl(`Array.from(document.querySelectorAll("[data-font-generator] button")).find((b) => b.textContent === "32")`);
  await page.sleep(300);
  const at32 = await facts();
  check(at32 !== first && (await page.eval(`document.querySelector('[data-control="name"]').value`)).endsWith(" 32"), `height 32: ${at32}; name ${await page.eval(`document.querySelector('[data-control="name"]').value`)}`);

  // a font file
  await page.eval(`T.chooseFile("FiraSans-Regular.ttf", ${JSON.stringify(readFileSync(FILE).toString("base64"))})`);
  await page.waitFor(`!!document.querySelector("[data-font-file]")`);
  await page.sleep(500);
  await page.eval(`T.setInput('[data-control="sample"]', "Fjord 12 Clean \\u00e9t\\u00e9 120 bpm")`);
  await page.sleep(300);
  await page.shot(join(OUT, "ui-2-file.png"));
  console.log("file:", await page.eval(`document.querySelector("[data-font-file]").textContent`), "|", await facts(), "| weight disabled:", await page.eval(`document.querySelector('[data-control="weight"]').disabled`));
  check((await page.eval(`document.querySelector('[data-control="name"]').value`)) === "Fira Sans 32", "the name follows the file: Fira Sans 32");

  // Latin-1, then a list of characters with one the typeface lacks
  await pick("characters", 1);
  const latin = await facts();
  check(/224 characters/.test(latin) && /iso-8859-1/.test(latin), `Latin-1: ${latin}`);
  await pick("characters", 2);
  await page.eval(`T.setInput('[data-control="chars"]', "0123456789:. bpm\\u20ac\\u4e2d")`);
  await page.sleep(300);
  await page.clickEl(`Array.from(document.querySelectorAll("[data-font-generator] button")).find((b) => b.textContent === "3x")`);
  await page.eval(`T.setInput('[data-control="sample"]', "120 bpm 3\\u20ac 12:45")`);
  await page.sleep(300);
  await page.shot(join(OUT, "ui-3-list.png"));
  const listed = await facts(), listNotes = await notes();
  console.log("list:", listed, "| notes:", JSON.stringify(listNotes));
  check(/utf-8/.test(listed) && listNotes.some((n) => n.includes("中")), "a listed character the typeface lacks is named and left out; the euro sign makes it utf-8");

  // black and white, spacing, then add
  await page.clickEl(`Array.from(document.querySelectorAll("[data-font-generator] button")).find((b) => b.textContent === "1x")`);
  await page.clickEl(`document.querySelector('[data-control="antialias"]')`);
  await page.eval(`T.setInput('[data-control="spacing"]', "2")`);
  await page.sleep(300);
  await page.shot(join(OUT, "ui-4-mono.png"));
  const shown = await page.eval(`document.querySelector("[data-font-size]").textContent`);
  await page.eval(`(document.querySelector('[data-action="add-generated-font"]').scrollIntoView({ block: "center" }), true)`);
  await page.sleep(200);
  await page.shot(join(OUT, "ui-5-add.png"));
  await page.clickEl(`document.querySelector('[data-action="add-generated-font"]')`);
  await page.waitFor(`T.added !== null`);
  const added = await page.eval(`T.added`);
  const file = join(OUT, "ui-added.zi");
  writeFileSync(file, Buffer.from(added.b64, "base64"));
  const [name, encoding, height, glyphs] = decode(file);
  check(shown.replace(/[^0-9]/g, "").startsWith(String(added.size)), `the size shown (${shown}) is the size of the file handed over (${added.size} bytes)`);
  check(added.fileName === "Fira Sans 32.zi" && name === "Fira Sans 32" && encoding === "utf-8" && height === "32" && glyphs === "17",
    `"Add to project" gave ${added.fileName}; fonts.py reads it: ${name}, ${encoding}, ${height}px, ${glyphs} glyphs`);
  console.log(`screenshots: ${join(OUT, "ui-*.png")}`);
} finally {
  rmSync(join(APP, HARNESS), { force: true });
  if (page) await page.close();
}
console.log(failed ? `\n${failed} check(s) FAILED` : "\nall checks passed");
process.exit(failed ? 1 : 0);
