// Builds the block-art gallery, opens each section in headless Chrome and
// saves screenshots; `checks` runs the pixel checks and prints the result.
//
//   node run.mjs [--out DIR] [--scale 1,2] [section ...]      sections: see gallery.tsx; default = all
//
// The bundle and the pictures go to DIR (default: the scratch folder), never into a repository.
import { execFileSync } from "node:child_process";
import { mkdirSync, writeFileSync, rmSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { homedir } from "node:os";
import { launch } from "../../cdp.mjs";

const here = dirname(fileURLToPath(import.meta.url));
const web = process.env.TOTALCONTROL_WEB ?? join(homedir(), "projects/totalcontrol");
const args = process.argv.slice(2);
const take = (flag, fallback) => { const i = args.indexOf(flag); return i < 0 ? fallback : args.splice(i, 2)[1]; };
const out = take("--out", join(homedir(), ".local/share/nextion-hmi-dev/scratch/r2/gallery"));
const scales = take("--scale", "1,2").split(",").map(Number);
mkdirSync(join(out, "shots"), { recursive: true });

execFileSync(join(web, "node_modules/.bin/esbuild"), [
  join(here, "gallery.tsx"), "--bundle", "--format=iife", "--jsx=automatic", "--log-level=warning",
  `--alias:@art=${join(web, "src/editor/displayEditor/blocks/art")}`,
  // React from the web app, for this folder's files too (they are outside it, and one page must not hold two Reacts).
  `--alias:react=${join(web, "node_modules/react")}`, `--alias:react-dom=${join(web, "node_modules/react-dom")}`,
  `--outfile=${join(out, "gallery.js")}`,
], { stdio: "inherit", env: { ...process.env, NODE_PATH: join(web, "node_modules") } });
writeFileSync(join(out, "gallery.html"),
  `<!doctype html><meta charset="utf-8"><title>Block art</title><body><div id="g"></div><script src="gallery.js"></script>`);

const url = (section, scale) => `file://${join(out, "gallery.html")}?s=${scale}#${section}`;
const profile = (n) => join(out, "chrome-" + n);
let launches = 0;
const open = async (section, scale, size) => {
  // A profile per launch: the one before may still be closing.
  const page = await launch(url(section, scale), profile(launches++), size);
  await page.waitFor("window.galleryDone", 60000);
  return page;
};

let sections = args;
if (!sections.length) {
  const page = await open("list", 1, [400, 300]);
  sections = await page.eval("window.gallerySections");
  await page.close();
}
let failed = false;
for (const section of sections) {
  if (section === "checks") {
    const page = await open("checks", 1, [900, 700]);
    const result = await page.eval("JSON.stringify(window.galleryDone)");
    // The pictures the checks made, for verify_png.py (an independent decoder and the display's own encoder).
    mkdirSync(join(out, "export"), { recursive: true });
    for (const name of await page.eval("Object.keys(window.galleryExports ?? {})")) {
      writeFileSync(join(out, "export", name + ".png"), Buffer.from(await page.eval(`window.galleryExports[${JSON.stringify(name)}]`), "base64"));
    }
    for (const line of page.logs) console.log("  log:", line);
    await page.close();
    const parsed = JSON.parse(result);
    for (const check of parsed.checks) {
      console.log(`${check.ok ? "ok  " : "FAIL"} ${check.name}${check.detail ? ": " + check.detail : ""}`);
      if (!check.ok) failed = true;
    }
    continue;
  }
  for (const scale of scales) {
    const probe = await open(section, scale, [1200, 800]);
    const size = await probe.eval("window.galleryDone");
    const errors = probe.logs.filter((l) => l.startsWith("EXCEPTION"));
    await probe.close();
    if (errors.length) { console.log("FAIL", section, errors.join("\n")); failed = true; continue; }
    // The window is taller than its viewport by the (invisible) browser frame; ask for more and the body's own colour fills the rest.
    const page = await open(section, scale, [Math.ceil(size.w), Math.ceil(size.h) + 90]);
    const file = join(out, "shots", `${section}@${scale}x.png`);
    await page.shot(file);
    await page.close();
    console.log(`${section} ${scale}x ${size.w}x${size.h} -> ${file}`);
  }
}
await new Promise((r) => setTimeout(r, 500));
for (let n = 0; n < launches; n++) rmSync(profile(n), { recursive: true, force: true, maxRetries: 5, retryDelay: 200 });
process.exit(failed ? 1 : 0);
