// "New project" and "Device settings" in headless Chrome.
//
//   node drive.mjs REAL-COPY.HMI [SHOT_DIR]
//
// Needs the test server (with a compile environment) and the dev server with
// the temporary page; pane.sh starts both. REAL-COPY.HMI is only read (the
// pane saves into the browser's private file system). Compiles twice.
//
//   1. From the empty state: New project, a model found by typing part of its
//      number, direction 90, Create. The save dialog is stood in for by a file
//      in the browser's private file system. The editor shows a blank page of
//      the turned size; a text is added, the project saved and compiled.
//   2. A copy of the real project: Device settings, direction 90, the
//      warnings, Apply, save, compile.
//   3. A server from before all this: the action explains itself.
import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { mkdirSync, readFileSync, rmSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { launch } from "../../cdp.mjs";

const here = dirname(fileURLToPath(import.meta.url));
const TOOL = join(here, "../../..");
const SERVER = process.env.NEWPROJECT_SERVER ?? "http://127.0.0.1:8415";
const PANE = process.env.NEWPROJECT_PANE ?? "http://localhost:5215/newprojectPreviewTmp.html";
const SCRATCH = process.env.NEWPROJECT_SCRATCH ?? process.env.TMPDIR ?? "/tmp";
const [real, shots] = process.argv.slice(2);
const only = process.env.NEWPROJECT_ONLY?.split(",") ?? ["new", "device", "old"];
if (shots) mkdirSync(shots, { recursive: true });

let failed = 0;
const check = (what, ok, detail) => {
  if (!ok) failed++;
  console.log(`${ok ? "ok  " : "FAIL"} ${what}${ok || detail === undefined ? "" : "  " + (typeof detail === "string" ? detail : JSON.stringify(detail))}`);
  return ok;
};

const open = async (name, query = "") => {
  const page = await launch(PANE + query, `${SCRATCH}/newproject-chrome-${process.pid}-${name}`, [1500, 980]);
  const q = (js) => page.eval(js);
  const g = {
    page,
    q,
    shot: async (file) => shots && page.shot(`${shots}/${file}.png`),
    has: (selector) => q(`document.querySelector(${JSON.stringify(selector)}) !== null`),
    text: (selector) => q(`document.querySelector(${JSON.stringify(selector)})?.textContent ?? null`),
    count: (selector) => q(`document.querySelectorAll(${JSON.stringify(selector)}).length`),
    wait: (selector, timeout) => page.waitFor(`document.querySelector(${JSON.stringify(selector)}) !== null`, timeout),
    el: async (selector) => {
      await g.wait(selector);
      await q(`document.querySelector(${JSON.stringify(selector)}).scrollIntoView({ block: "nearest" })`);
      await page.sleep(120);
      await page.clickEl(`document.querySelector(${JSON.stringify(selector)})`);
      await page.sleep(300);
    },
    /** Replace what a text box holds, as typing does. */
    fill: async (selector, text) => {
      await g.el(selector);
      await q(`document.querySelector(${JSON.stringify(selector)}).select()`);
      await page.type(text);
      await page.sleep(200);
    },
    save: async () => {
      await g.el("[data-step=save]");
      await page.waitFor("document.querySelector('[data-step=save]')?.dataset.stepState === 'done' || document.querySelector('[data-notice=error]') !== null", 90000);
      await page.sleep(600);
      return q("document.querySelector('[data-notice]')?.textContent ?? ''");
    },
    compile: async () => {
      await g.el("[data-step=compile]");
      await page.waitFor("['done','failed'].includes(document.querySelector('[data-step=compile]')?.dataset.stepState)", 300000);
      const line = "document.body.innerText.match(/Compile[^\\n]*Errors[^\\n]*/)?.[0] ?? null";
      let found = await q(line);
      if (!found) {
        await g.el("[data-action=toggle-log]");
        await page.sleep(500);
        found = await q(line);
      }
      return found ?? (await q("document.querySelector('[data-step=compile]').dataset.stepState"));
    },
    errors: () => page.logs.filter((l) => /EXCEPTION|Warning:|Error:/.test(l)),
  };
  await page.waitFor("document.querySelector('[data-empty=project]') !== null", 30000);
  return g;
};

/** The file behind a handle kept in the page, as a size and a SHA-256. */
const fileOf = (g, handle) =>
  g.q(`(async () => {
    const file = await window.${handle}.getFile();
    const hash = await crypto.subtle.digest("SHA-256", await file.arrayBuffer());
    return { name: file.name, size: file.size, sha: [...new Uint8Array(hash)].map((b) => b.toString(16).padStart(2, "0")).join("") };
  })()`);

/** What the server makes of the file behind a handle. */
const reopened = (g, handle) =>
  g.q(`(async () => {
    const file = await window.${handle}.getFile();
    const project = await (await fetch(${JSON.stringify(SERVER)} + "/api/open?name=check.HMI", { method: "POST", headers: { "Content-Type": "application/octet-stream" }, body: file })).json();
    const device = await (await fetch(${JSON.stringify(SERVER)} + "/api/device", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ session: project.session, preview: true }) })).json();
    return { width: project.width, height: project.height, model: project.model, fonts: project.fonts.length,
             pages: project.pages.map((p) => ({ name: p.name, size: [p.components[0].attributes.find((a) => a.name === "w").value, p.components[0].attributes.find((a) => a.name === "h").value], components: p.components.slice(1).map((c) => c.typeName) })),
             direction: device.device.direction, encoding: device.device.encoding };
  })()`);

// ---- 1. a new project ------------------------------------------------------------------------
if (only.includes("new")) {
  const g = await open("new");
  const { page } = g;
  try {
    check("the empty state offers a new project beside opening a file", (await g.has("[data-action=open]")) && (await g.has("[data-action=new-project]")));
    await g.shot("1-empty-state");
    await g.el("[data-action=new-project]");
    await g.wait("[data-new-project] [data-model]", 15000);
    check("the dialog lists every model the editor offers", (await g.count("[data-new-project] [data-model]")) === 27, await g.count("[data-new-project] [data-model]"));
    check("by series, each with a line on what it is", (await g.count("[data-new-project] [data-series]")) === 6);
    check("nothing is chosen, so nothing can be created", await g.q("document.querySelector('[data-action=create-project]').disabled"));
    check("the encoding starts at the editor's own default, which is exact here", (await g.q("document.querySelector('[data-encoding]').value")) === "iso-8859-1" && (await g.q("document.querySelector('[data-encoding-note]').dataset.encodingNote")) === "exact");
    await g.shot("2-dialog");

    // The search box has the focus: type part of a part number.
    await page.type("4827p");
    await page.sleep(300);
    const found = await g.q("[...document.querySelectorAll('[data-new-project] [data-model]')].map((n) => n.dataset.model)");
    check("typing 4827p leaves the one model", JSON.stringify(found) === '["NX4827P043_011"]', found);
    await page.key("Enter");
    await page.sleep(300);
    check("Enter takes it", (await g.q("document.querySelector('[data-model][aria-selected=true]')?.dataset.model")) === "NX4827P043_011");
    check("drawn at 480 × 272", (await g.q("document.querySelector('[data-display-preview]').dataset.displayPreview")) === "480x272");
    await g.el("[data-direction='90']");
    check("direction 90 turns it: 272 × 480", (await g.q("document.querySelector('[data-display-preview]').dataset.displayPreview")) === "272x480" && (await g.text("[data-preview-size]")).replace(/\s+/g, " ").trim() === "272 × 480");
    await g.fill("[data-project-name]", "pedal board");
    const summary = await g.text("[data-new-project-summary]");
    check("the summary says what will be made", summary.includes("pedal board.HMI") && summary.includes("NX4827P043_011") && summary.includes("272 × 480 at 90°") && summary.includes("iso-8859-1"), summary);
    await g.shot("3-dialog-chosen");

    // Other searches, before going on.
    await g.fill("[data-model-search]", "800x480 7.0");
    const sevens = await g.q("[...document.querySelectorAll('[data-new-project] [data-model]')].map((n) => n.dataset.model)");
    check("a size and a resolution find models too", JSON.stringify(sevens) === '["NX8048T070_011","NX8048K070_011","NX8048P070_011"]', sevens);
    await g.fill("[data-model-search]", "zzz");
    check("no match says how a part number reads", (await g.text("[data-model-none]"))?.includes("NX4827P043_011"));
    await g.fill("[data-model-search]", "4827p");
    await g.el("[data-encoding]");
    await g.q(`(() => { const s = document.querySelector('[data-encoding]'); Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype, "value").set.call(s, "utf-8"); s.dispatchEvent(new Event("change", { bubbles: true })); return true; })()`);
    await page.sleep(200);
    check("another encoding says honestly what typing here does with it", (await g.q("document.querySelector('[data-encoding-note]').dataset.encodingNote")) === "ascii" && (await g.text("[data-encoding-note]")).includes("one byte per character"));
    await g.q(`(() => { const s = document.querySelector('[data-encoding]'); Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype, "value").set.call(s, "iso-8859-1"); s.dispatchEvent(new Event("change", { bubbles: true })); return true; })()`);
    await page.sleep(200);

    // Create: the save dialog is a file in the browser's private file system.
    await g.q(`(() => {
      window.showSaveFilePicker = async (options) => {
        window.__asked = options;
        const root = await navigator.storage.getDirectory();
        window.__newHandle = await root.getFileHandle(options.suggestedName, { create: true });
        return window.__newHandle;
      };
      return true;
    })()`);
    await g.el("[data-action=create-project]");
    await page.waitFor("document.querySelector('[data-page-canvas]') !== null", 30000);
    await page.sleep(800);
    check("Create asked where to save, suggesting the name", (await g.q("window.__asked?.suggestedName")) === "pedal board.HMI");
    check("the dialog is gone and the project is open", !(await g.has("[data-new-project]")) && (await g.text("[data-project-menu]")).includes("pedal board.HMI"));
    check("the editor shows a page of 272 × 480", (await g.text("[data-project-menu]")).includes("272 × 480"), await g.text("[data-project-menu]"));
    const canvas = await g.q("(() => { const c = document.querySelector('[data-page-canvas]'); const r = c.getBoundingClientRect(); return { ratio: r.width / r.height, width: c.width, height: c.height }; })()");
    check("the page is drawn upright, 272 : 480", Math.abs(canvas.ratio - 272 / 480) < 0.01, canvas);
    await g.shot("4-created");

    // The file the browser holds is the library's, byte for byte.
    const made = await fileOf(g, "__newHandle");
    const reference = `${SCRATCH}/reference-${process.pid}.HMI`;
    rmSync(reference, { force: true });
    execFileSync(join(TOOL, "hmi"), ["new", reference, "--model", "NX4827P043_011", "--direction", "90", "--starter-font"], { stdio: "ignore" });
    const expected = createHash("sha256").update(readFileSync(reference)).digest("hex");
    check("the new file is what `hmi new --starter-font` writes, byte for byte", made.sha === expected && made.name === "pedal board.HMI", made);
    const fresh = await reopened(g, "__newHandle");
    check("it is a 272 × 480 project at 90° in iso-8859-1 with one font and an empty page0", fresh.width === 272 && fresh.height === 480 && fresh.direction === 90 && fresh.encoding === "iso-8859-1" && fresh.fonts === 1 && JSON.stringify(fresh.pages) === '[{"name":"page0","size":[272,480],"components":[]}]', fresh);

    // A text on the page, then save and compile.
    await g.el("[data-action=insert]");
    const kinds = await g.q("[...document.querySelectorAll('[data-insert]')].map((n) => n.dataset.insert)");
    const textKind = kinds.find((k) => /^text$/i.test(k)) ?? kinds.find((k) => /text/i.test(k));
    await g.el(`[data-insert="${textKind}"]`);
    await page.waitFor("document.querySelector('[data-placing]') !== null");
    await page.sleep(350);
    const box = await page.rect("document.querySelector('[data-page-canvas]')");
    await page.click(box.x + box.w * 0.3, box.y + box.h * 0.25);
    await page.sleep(500);
    await g.shot("5-text-added");
    const notice = await g.save();
    check("saved into the new file", (await g.q("document.querySelector('[data-step=save]')?.dataset.stepState")) === "done", notice);
    const saved = await reopened(g, "__newHandle");
    check("the file now has the text on page0", saved.pages[0].components.length === 1 && /text/i.test(saved.pages[0].components[0]) && saved.width === 272, saved);
    const compiled = await g.compile();
    check("it compiles with 0 errors", /Compile Successful.* 0 Errors/.test(compiled ?? ""), compiled);
    console.log("     " + compiled);
    await g.shot("6-compiled");

    // With a project open: the palette and the project menu offer both.
    await g.el("[data-action=palette]");
    await page.type("device");
    await page.sleep(300);
    check("the command palette has Device settings", await g.has("[data-command=device-settings]"));
    await page.key("Escape");
    await page.sleep(300);
    await g.el("[data-project-menu]");
    check("the project menu has New project and Device settings", (await g.has("[data-action=new-project]")) && (await g.has("[data-action=device-settings]")));
    await g.shot("7-project-menu");
    await page.key("Escape");
    check("no console errors", g.errors().length === 0, g.errors().slice(0, 5));
  } catch (error) {
    failed++;
    console.log("FAIL " + error.message);
    await g.shot("failed-new");
    console.log(page.logs.slice(-10).join("\n"));
  } finally {
    await page.close();
  }
}

// ---- 2. device settings of the real project --------------------------------------------------
if (only.includes("device")) {
  const g = await open("device");
  const { page } = g;
  try {
    // The file picker can't be driven: hand the pane a real file handle from
    // the browser's private file system (through the server: megabytes don't
    // go through the protocol).
    const name = "real.HMI";
    const opened = await (
      await fetch(`${SERVER}/api/open?name=${name}`, { method: "POST", headers: { "Content-Type": "application/octet-stream", Origin: new URL(PANE).origin }, body: readFileSync(real) })
    ).json();
    await g.q(`(async () => {
      const data = await (await fetch(${JSON.stringify(SERVER)} + "/api/file?session=${opened.session}")).arrayBuffer();
      const root = await navigator.storage.getDirectory();
      const handle = await root.getFileHandle(${JSON.stringify(name)}, { create: true });
      const writable = await handle.createWritable();
      await writable.write(data);
      await writable.close();
      window.showOpenFilePicker = async () => [handle];
      window.__realHandle = handle;
      return data.byteLength;
    })()`);
    const before = await fileOf(g, "__realHandle");
    await g.el("[data-action=open]");
    await g.wait("[data-page-canvas]", 30000);
    await page.sleep(500);
    await g.el("[data-project-menu]");
    await g.el("[data-action=device-settings]");
    await g.wait("[data-device-settings] [data-direction]", 15000);
    await page.sleep(400);
    check("the dialog shows the project's own settings", (await g.q("document.querySelector('[data-model][aria-selected=true]')?.dataset.model")) === "NX4827P043_011" && (await g.q("document.querySelector('[data-direction][aria-checked=true]')?.dataset.direction")) === "0" && (await g.q("document.querySelector('[data-encoding]').value")) === "utf-8");
    check("and says that nothing changes yet", (await g.has("[data-device-nothing]")) && (await g.q("document.querySelector('[data-action=apply-device]').disabled")));
    await g.shot("8-device");
    await g.el("[data-device-settings] [data-direction='90']");
    await g.wait("[data-device-warning]", 15000);
    const changes = await g.q("[...document.querySelectorAll('[data-device-changes] li')].map((n) => n.textContent)");
    const warnings = await g.q("[...document.querySelectorAll('[data-device-warning]')].map((n) => n.textContent)");
    check("before applying: the direction, the fonts, the new screen size", changes.some((c) => c.includes("90° instead of 0°")) && changes.some((c) => /fonts? stored again for 90°/.test(c)) && changes.some((c) => c.includes("272 × 480 pixels instead of 480 × 272")), changes);
    check("and the warnings: components off the screen, the keyboard page", warnings.some((w) => /components are off the screen now/.test(w)) && warnings.some((w) => w.includes("keybdA")), warnings);
    check("the file has not changed yet", (await fileOf(g, "__realHandle")).sha === before.sha);
    await g.shot("9-device-warning");
    await g.el("[data-action=apply-device]");
    await g.wait("[data-device-applied]", 60000);
    check("applied: the same sentences, and how to go back", (await g.text("[data-device-applied]")).includes("Undo doesn't cover this") && (await g.count("[data-device-applied] [data-device-warning]")) === warnings.length);
    await g.shot("10-device-applied");
    await g.el("[data-action=close-device]");
    await page.sleep(500);
    check("the editor shows the project at 272 × 480", (await g.text("[data-project-menu]")).includes("272 × 480"), await g.text("[data-project-menu]"));
    check("the change is not in the file until Save", (await fileOf(g, "__realHandle")).sha === before.sha);
    check("and Undo has nothing to undo", await g.q("document.querySelector('[data-action=undo]').disabled"));
    await g.shot("11-device-turned");
    const notice = await g.save();
    check("Save writes it into the file", (await fileOf(g, "__realHandle")).sha !== before.sha, notice);
    const after = await reopened(g, "__realHandle");
    check("the saved file is at 90°, every page 272 × 480", after.direction === 90 && after.pages.every((p) => p.size[0] === 272 && p.size[1] === 480), after);
    const compiled = await g.compile();
    check("it compiles with 0 errors", /Compile Successful.* 0 Errors/.test(compiled ?? ""), compiled);
    console.log("     " + compiled);
    await g.shot("12-device-compiled");

    // With unsaved edits the dialog asks for a save first.
    await g.el("[data-nav=program]");
    await g.wait("[data-view=program] [data-code-editor]");
    // The code box becomes the real editor when the mouse comes over it.
    const code = await page.rect("document.querySelector('[data-view=program] [data-code-editor]')");
    await page.mouse("mouseMoved", code.x + 200, code.y + code.h - 40, { buttons: 0 });
    await g.wait("[data-view=program] [data-code-editor=live]");
    await page.click(code.x + 200, code.y + code.h - 40);
    await page.type("// x");
    await page.sleep(500);
    check("an edit makes the project unsaved", !(await g.text("[data-step=edit]")).includes("no changes"), await g.text("[data-step=edit]"));
    await g.el("[data-project-menu]");
    await g.el("[data-action=device-settings]");
    await g.wait("[data-device-settings] [data-direction]", 15000);
    check("with unsaved edits it asks to save first", (await g.has("[data-device-unsaved]")) && (await g.has("[data-action=save-before-device]")) && !(await g.has("[data-action=apply-device]")));
    await g.shot("13-device-unsaved");
    await g.el("[data-action=cancel-device]");
    check("no console errors", g.errors().length === 0, g.errors().slice(0, 5));
  } catch (error) {
    failed++;
    console.log("FAIL " + error.message);
    await g.shot("failed-device");
    console.log(page.logs.slice(-10).join("\n"));
  } finally {
    await page.close();
  }
}

// ---- 3. an older server ----------------------------------------------------------------------
if (only.includes("old")) {
  const g = await open("old", "?old=1");
  const { page } = g;
  try {
    await g.el("[data-action=new-project]");
    await g.wait("[data-setup-waiting]");
    check("a server without it: the action says to restart the server", (await g.has("[data-setup-old-server]")) && (await g.text("[data-setup-waiting]")).includes("tools/nextion-hmi/hmi-server"));
    await g.shot("14-old-server");
  } catch (error) {
    failed++;
    console.log("FAIL " + error.message);
    await g.shot("failed-old");
  } finally {
    await page.close();
  }
}

console.log(failed === 0 ? "ok   new project and device settings in the pane" : `FAIL new project and device settings: ${failed} failed`);
process.exit(failed === 0 ? 0 : 1);
