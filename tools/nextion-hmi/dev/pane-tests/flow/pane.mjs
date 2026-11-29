// Opens a project in the Display pane under headless Chrome, for the flow
// tests. Needs a test hmi-server and a vite dev server of the web app with the
// temporary page flowPreviewF2.html (see dev/README.md, "Testing the web pane
// without a screen").
import { readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { launch } from "../../cdp.mjs";

const here = dirname(fileURLToPath(import.meta.url));

export const SERVER = process.env.FLOW_SERVER ?? "http://127.0.0.1:8404";
export const PANE = process.env.FLOW_PANE ?? "http://localhost:5204/flowPreviewF2.html";

/**
 * Start Chrome on the pane with `file` (an .HMI path) open. `firmware` is what
 * GET /api/firmware answers: "fixture" for firmware.fixture.json, an object, or
 * null to let the request reach the server.
 */
export async function openPane(file, { profile, firmware = "fixture", size = [1720, 1000] } = {}) {
  const page = await launch(PANE, profile ?? `${process.env.FLOW_SCRATCH ?? process.env.TMPDIR ?? "/tmp"}/flow-chrome-${process.pid}`, size);
  try {
    await page.waitFor("document.querySelector('[data-action=open]') !== null");
    const fixture = firmware === "fixture" ? JSON.parse(readFileSync(join(here, "firmware.fixture.json"), "utf8")) : firmware;
    if (fixture) await page.eval(`window.__flowFirmware = ${JSON.stringify(fixture)}; true`);
    // The file picker can't be driven: hand the pane a real file handle from the
    // browser's private file system instead.
    // (Through the server, because megabytes don't go through the protocol.)
    const name = file.split("/").pop();
    const opened = await (
      await fetch(`${SERVER}/api/open?name=${encodeURIComponent(name)}`, {
        method: "POST",
        headers: { "Content-Type": "application/octet-stream", Origin: new URL(PANE).origin },
        body: readFileSync(file),
      })
    ).json();
    if (!opened.session) throw new Error("the test server did not open the file: " + JSON.stringify(opened).slice(0, 200));
    await page.eval(`(async () => {
      const data = await (await fetch(${JSON.stringify(SERVER)} + "/api/file?session=" + ${JSON.stringify(opened.session)})).arrayBuffer();
      const root = await navigator.storage.getDirectory();
      const handle = await root.getFileHandle(${JSON.stringify(name)}, { create: true });
      const writable = await handle.createWritable();
      await writable.write(data);
      await writable.close();
      window.showOpenFilePicker = async () => [handle];
      window.__flowHandle = handle;
      return data.byteLength;
    })()`);
    await page.clickEl("document.querySelector('[data-action=open]')");
    await page.waitFor("document.querySelector('[data-nav=flow]') !== null", 30000);
  } catch (error) {
    if (process.env.FLOW_FAIL_SHOT) await page.shot(process.env.FLOW_FAIL_SHOT);
    console.log(page.logs.slice(-12).join("\n"));
    await page.close();
    throw error;
  }
  return page;
}

/** The middle of an element, in the window. */
export const centre = async (page, js) => {
  const r = await page.rect(js);
  if (!r) throw new Error("no element: " + js);
  return { x: r.x + r.w / 2, y: r.y + r.h / 2 };
};

/** The saved file as the pane wrote it back, as a SHA-256 and a size. */
export const savedFile = (page) =>
  page.eval(`(async () => {
    const file = await window.__flowHandle.getFile();
    const hash = await crypto.subtle.digest("SHA-256", await file.arrayBuffer());
    return { size: file.size, sha: [...new Uint8Array(hash)].map((b) => b.toString(16).padStart(2, "0")).join("") };
  })()`);
