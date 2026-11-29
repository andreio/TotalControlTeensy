// Opens a project in the Display pane under headless Chrome, for the block UI
// tests. Needs a test hmi-server and a vite dev server of the web app with the
// temporary page blockuiPreviewTmp.html (run.sh sets all of it up).
import { readFileSync } from "node:fs";
import { launch } from "../../cdp.mjs";

export const SERVER = process.env.BLOCKUI_SERVER ?? "http://127.0.0.1:8412";
export const PANE = process.env.BLOCKUI_PANE ?? "http://localhost:5212/blockuiPreviewTmp.html";
export const SCRATCH = process.env.BLOCKUI_SCRATCH ?? `${process.env.HOME}/.local/share/nextion-hmi-dev/scratch/u2`;

/** Start Chrome on the pane with `file` (an .HMI path, only read) open. */
export async function openPane(file, { profile, size = [1720, 1040] } = {}) {
  const page = await launch(PANE, profile ?? `${SCRATCH}/chrome-${process.pid}-${Date.now()}`, size);
  try {
    await page.waitFor("document.querySelector('[data-action=open]') !== null");
    // The file picker can't be driven: hand the pane a real file handle from the
    // browser's private file system instead (through the server, because
    // megabytes don't go through the protocol).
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
      window.__paneHandle = handle;
      return data.byteLength;
    })()`);
    await page.clickEl("document.querySelector('[data-action=open]')");
    await page.waitFor("document.querySelector('[data-nav=flow]') !== null", 30000);
    await page.sleep(600);
  } catch (error) {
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

/** Write the file the pane saved (the browser's private copy) to `path`, through the server. */
export async function exportSaved(page, path) {
  const { writeFileSync } = await import("node:fs");
  const session = await page.eval(`(async () => {
    const file = await window.__paneHandle.getFile();
    const opened = await (await fetch(${JSON.stringify(SERVER)} + "/api/open?name=export.HMI", { method: "POST", headers: { "Content-Type": "application/octet-stream" }, body: file })).json();
    return opened.session;
  })()`);
  const data = Buffer.from(await (await fetch(`${SERVER}/api/file?session=${session}`)).arrayBuffer());
  writeFileSync(path, data);
  return data.length;
}

/** Console errors and exceptions so far (React warnings included). */
export const errorsOf = (page) => page.logs.filter((line) => /EXCEPTION|Error|Warning:/.test(line) && !/Download the React DevTools/.test(line));
