// Bundles a page script, serves it from localhost, runs window.run(session, args) in headless Chrome
// against my own hmi-server, and writes what it returns.
//   node driver.mjs PAGE.ts IN.HMI OUT_DIR [json args]
import { execFileSync, spawn } from "node:child_process";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { fileURLToPath } from "node:url";

const TOOL = fileURLToPath(new URL("../..", import.meta.url)).replace(/\/$/, "");
// The web editor whose Display pane code is bundled: WEB_EDITOR, else the main checkout.
const WEB = process.env.WEB_EDITOR ?? "/Users/andrei/projects/totalcontrol";
const { launch } = await import(TOOL + "/dev/cdp.mjs");
const [script, input, outDir, argText] = process.argv.slice(2);
const server = process.env.HMI_SERVER ?? "http://127.0.0.1:8591";
const port = Number(process.env.HTTP_PORT ?? 5291);
const build = join(outDir, "bundle");
mkdirSync(build, { recursive: true });
const pane = join(WEB, "src/editor/displayEditor");
execFileSync(join(WEB, "node_modules/.bin/esbuild"), [
  script, "--bundle", "--format=iife", "--platform=browser", "--log-level=error",
  `--alias:@pane=${pane}`, `--alias:@=${join(WEB, "src")}`,
  `--define:import.meta.env.VITE_HMI_SERVER=${JSON.stringify(server)}`, "--define:import.meta.env.DEV=false",
  `--outfile=${join(build, "page.js")}`,
], { stdio: "inherit", env: { ...process.env, NODE_PATH: join(WEB, "node_modules") } });
writeFileSync(join(build, "index.html"), `<!doctype html><meta charset="utf-8"><title>build</title><body><script src="page.js"></script>`);
const http = spawn("python3", ["-m", "http.server", String(port), "--bind", "127.0.0.1", "-d", build], { stdio: "ignore" });
let page;
let code = 0;
try {
  await new Promise((r) => setTimeout(r, 800));
  const opened = await (await fetch(`${server}/api/open?name=TotalControl.HMI`, { method: "POST", headers: { "Content-Type": "application/octet-stream" }, body: readFileSync(input) })).json();
  page = await launch(`http://127.0.0.1:${port}/index.html`, join(outDir, "chrome-" + Date.now()), [900, 700]);
  await page.waitFor("typeof window.run === 'function'");
  const answer = await page.eval(`window.run(${JSON.stringify(opened.session)}, ${argText ?? "{}"}).then((r) => JSON.stringify(r), (e) => "ERROR " + (e && e.stack || e))`);
  if (typeof answer !== "string" || answer.startsWith("ERROR")) {
    console.log(String(answer));
    console.log(page.logs.join("\n"));
    code = 1;
  } else {
    const result = JSON.parse(answer);
    const { files, session, ...rest } = result;
    // files: { name: base64 } written to OUT_DIR
    for (const [name, data] of Object.entries(files ?? {})) writeFileSync(join(outDir, name), Buffer.from(data, "base64"));
    if (session) {
      const bytes = Buffer.from(await (await fetch(`${server}/api/file?session=${session}`)).arrayBuffer());
      writeFileSync(join(outDir, "TotalControl.HMI"), bytes);
      console.log(`saved ${join(outDir, "TotalControl.HMI")} ${bytes.length} bytes`);
    }
    console.log(JSON.stringify(rest, null, 1));
    if (page.logs.length) console.log("logs:\n" + page.logs.join("\n"));
  }
} finally {
  await page?.close();
  http.kill();
}
process.exit(code);
