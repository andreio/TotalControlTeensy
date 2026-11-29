// The test page built from blocks with the real art code. A page bundled from
// browser-page.ts runs in headless Chrome: it draws the pictures on a canvas,
// puts them on the test server and saves, as the pane will. This script then
// compiles the result and has the official editor render the page, next to
// the sheet the browser drew, for comparing by eye. Run through e2e.sh.
//
// Nothing is written into a repository: the bundle and the pictures go to WORK/browser.
import { execFileSync, spawn } from "node:child_process";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { launch } from "../../cdp.mjs";

const here = dirname(fileURLToPath(import.meta.url));
const [original, work] = process.argv.slice(2);
const server = process.env.BLOCKS_SERVER ?? "http://127.0.0.1:8402";
const tool = process.env.BLOCKS_TOOL;
const web = process.env.WEB_REPO;
const port = Number(process.env.BLOCKS_HTTP_PORT ?? 5202);
const out = join(work, "browser");
mkdirSync(out, { recursive: true });

let failed = 0;
const say = (what, ok, detail) => {
  if (!ok) failed++;
  console.log(`${ok ? "ok  " : "FAIL"} ${what}${!ok && detail !== undefined ? `\n     ${typeof detail === "string" ? detail : JSON.stringify(detail)}` : ""}`);
};
const json = async (path, init) => (await fetch(server + path, init)).json();
const post = (path, body) => json(path, { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) });
const run = (command, args, timeout = 120000) => {
  try {
    return { ok: true, out: execFileSync(command, args, { encoding: "utf8", stdio: ["ignore", "pipe", "pipe"], timeout }) };
  } catch (error) {
    return { ok: false, out: `${error.stdout ?? ""}${error.stderr ?? ""}` };
  }
};

const pane = join(web, "src/editor/displayEditor");
execFileSync(join(web, "node_modules/.bin/esbuild"), [
  join(here, "browser-page.ts"), "--bundle", "--format=iife", "--platform=browser", "--log-level=error",
  `--alias:@pane=${pane}`, `--alias:@=${join(web, "src")}`,
  `--define:import.meta.env.VITE_HMI_SERVER=${JSON.stringify(server)}`, "--define:import.meta.env.DEV=false",
  `--outfile=${join(out, "page.js")}`,
], { stdio: "inherit", env: { ...process.env, NODE_PATH: join(web, "node_modules") } });
writeFileSync(join(out, "index.html"), `<!doctype html><meta charset="utf-8"><title>blocks</title><body><script src="page.js"></script>`);

// The server only answers pages from localhost, so the page is served from there.
const http = spawn("python3", ["-m", "http.server", String(port), "--bind", "127.0.0.1", "-d", out], { stdio: "ignore" });
let page;
try {
  await new Promise((resolve) => setTimeout(resolve, 800));
  const opened = await json("/api/open?name=browser-source.HMI", { method: "POST", headers: { "Content-Type": "application/octet-stream" }, body: readFileSync(original) });
  page = await launch(`http://127.0.0.1:${port}/index.html`, join(out, "chrome-" + Date.now()), [800, 600]);
  await page.waitFor("typeof window.runBlocks === 'function'");
  const answer = await page.eval(`window.runBlocks(${JSON.stringify(opened.session)}).then((r) => JSON.stringify(r), (e) => "ERROR " + (e && e.stack || e))`);
  if (typeof answer !== "string" || answer.startsWith("ERROR")) {
    say("the page built and saved the blocks", false, `${answer}\n${page.logs.join("\n")}`);
    throw new Error("page failed");
  }
  const result = JSON.parse(answer);
  console.log(`     ${result.components} components; pictures drawn in the browser:\n${result.pictures.map((p) => "       " + p).join("\n")}`);
  say("every block is what it describes once its pictures exist", result.states.every((s) => s.endsWith(":ok")), result.states);
  say(`${result.put.length} pictures added, none replaced`, result.put.length > 0 && result.put.every((p) => !p.replaced), result.put);
  say("a second save draws the same and uploads nothing", result.secondSave === 0, result.secondSave);
  say("saved without any id change", result.idChanges.length === 0, result.idChanges);

  const file = join(work, "browser-page.HMI");
  writeFileSync(file, Buffer.from(await (await fetch(`${server}/api/file?session=${result.session}`)).arrayBuffer()));
  const diff = run(join(tool, "hmi"), ["ids", original, "--diff", file]);
  say("hmi ids --diff: only additions", diff.ok && !/^(removed|CHANGED)/m.test(diff.out), diff.out);
  let job = await post("/api/compile", { session: result.session });
  while (job.running) {
    await new Promise((resolve) => setTimeout(resolve, 500));
    job = await json(`/api/job?id=${job.id}`);
  }
  say("compiles with 0 errors and 0 warnings", job.ok === true && /0 Errors, 0 Warnings/.test(job.log), job.log);
  for (const put of result.put) {
    const data = Buffer.from(await (await fetch(`${server}/api/picture?session=${result.session}&id=${put.id}`)).arrayBuffer());
    writeFileSync(join(out, `picture-${put.id}.png`), data);
  }
  console.log(`     the pictures as the browser drew them: ${out}/picture-N.png`);

  // The official editor's own rendering of the page, for comparing with the sheet by eye.
  const nxed = join(tool, "dev/nxed");
  const shot = join(out, "editor.png");
  let shown = false;
  run(join(tool, "nextion-compile"), ["--stop"], 60000);
  for (let attempt = 0; attempt < 3 && !shown; attempt++) {
    const started = run(nxed, ["start", file], 90000);
    if (started.ok && run(nxed, ["ask", "text main"], 30000).out.includes(".HMI")) {
      run(nxed, ["ask", `call pageadmin1 selectindex ${result.page}`]);
      await new Promise((resolve) => setTimeout(resolve, 1500));
      shown = run(nxed, ["ask", `shotc Z:${shot.replace(/\//g, "\\")}|TFTEDIT0`]).ok;
    }
    run(nxed, ["stop"]);
  }
  say(`the official editor opened it and rendered the page: ${shot}`, shown);
} finally {
  await page?.close();
  http.kill();
}
console.log(failed === 0 ? "\nblocks in the browser: all good" : `\nblocks in the browser: ${failed} FAILED`);
process.exit(failed === 0 ? 0 : 1);
