// What the block UI tests share: checks, and the gestures of the pane.
import { execFileSync } from "node:child_process";
import { mkdirSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { errorsOf, exportSaved, openPane, SERVER } from "./pane.mjs";

export const here = dirname(fileURLToPath(import.meta.url));
export const TOOL = join(here, "../../..");

export function session(file, shots) {
  if (shots) mkdirSync(shots, { recursive: true });
  const state = { failed: 0, page: null };
  const check = (what, ok, detail) => {
    if (!ok) state.failed++;
    console.log(`${ok ? "ok  " : "FAIL"} ${what}${ok || detail === undefined ? "" : "  " + (typeof detail === "string" ? detail : JSON.stringify(detail))}`);
    return ok;
  };
  return { state, check, shots };
}

/** Run a tool of the library; never throws. */
export const run = (command, args, timeout = 180000) => {
  try {
    return { ok: true, out: execFileSync(command, args, { encoding: "utf8", stdio: ["ignore", "pipe", "pipe"], timeout }) };
  } catch (error) {
    return { ok: false, out: `${error.stdout ?? ""}${error.stderr ?? ""}` };
  }
};

/** The gestures, bound to one open pane. */
export function gestures(page, shots) {
  const q = (js) => page.eval(js);
  let canvas = null;
  const measure = async () => {
    canvas = await page.rect("document.querySelector('[data-page-canvas]')");
    return canvas;
  };
  /** A page pixel in window coordinates. */
  const at = async (x, y) => {
    await measure();
    const zoom = canvas.w / 480;
    return { x: canvas.x + (x + 0.5) * zoom, y: canvas.y + (y + 0.5) * zoom };
  };
  const g = {
    q,
    at,
    shot: async (name) => shots && page.shot(`${shots}/${name}.png`),
    click: async (x, y, extra) => {
      const p = await at(x, y);
      await page.click(p.x, p.y, extra);
      await page.sleep(300);
    },
    dblclick: async (x, y) => {
      const p = await at(x, y);
      await page.click(p.x, p.y);
      await page.click(p.x, p.y, { clickCount: 2 });
      await page.sleep(300);
    },
    drag: async (x1, y1, x2, y2) => {
      const a = await at(x1, y1);
      const b = await at(x2, y2);
      await page.drag(a.x, a.y, b.x, b.y);
      await page.sleep(300);
    },
    el: async (selector) => {
      await page.waitFor(`document.querySelector(${JSON.stringify(selector)}) !== null`);
      await q(`document.querySelector(${JSON.stringify(selector)}).scrollIntoView({ block: "center" })`);
      await page.sleep(120);
      await page.clickEl(`document.querySelector(${JSON.stringify(selector)})`);
      await page.sleep(300);
    },
    text: (selector) => q(`document.querySelector(${JSON.stringify(selector)})?.textContent ?? null`),
    has: (selector) => q(`document.querySelector(${JSON.stringify(selector)}) !== null`),
    count: (selector) => q(`document.querySelectorAll(${JSON.stringify(selector)}).length`),
    changes: () => q("document.querySelector('[data-step=edit]')?.textContent ?? ''"),
    notice: () => q("document.querySelector('[data-notice]')?.textContent ?? ''"),
    blockName: () => q("document.querySelector('[data-block-name]')?.textContent ?? null"),
    status: () => q("document.querySelector('[data-block-inspector] [data-block-status]')?.dataset.blockStatus ?? null"),
    undo: async () => g.el("[data-action=undo]"),
    redo: async () => g.el("[data-action=redo]"),
    /** A new blank page at the end; it is then the one shown. */
    addPage: async () => {
      await g.el("[data-action=add-page]");
      await g.el("[data-template=blank]");
      await page.sleep(300);
    },
    showPage: async (name) => {
      await g.el(`[data-page-row="${name}"]`);
      await page.sleep(400);
    },
    /** A block from the insert palette, placed with a click at a page position. Answers its name. */
    insert: async (id, x, y) => {
      await g.el("[data-action=insert]");
      await g.el(`[data-insert-block="${id}"]`);
      await page.waitFor("document.querySelector('[data-placing]') !== null");
      // The palette closes with a short fade; a click before that lands on it.
      await page.sleep(350);
      await g.click(x, y);
      return g.blockName();
    },
    tab: async (name) => g.el(`[data-block-tab=${name}]`),
    /** Type into a field of the inspector by its aria-label, replacing what is there. */
    field: async (label, text) => {
      const selector = `[data-inspector] [aria-label="${label}"]`;
      await g.el(selector);
      await q(`document.querySelector(${JSON.stringify(selector)}).select?.()`);
      await page.type(text);
      await page.key("Enter");
      await page.sleep(300);
    },
    /** Save through the pipeline; answers the notice shown afterwards. */
    save: async () => {
      await g.el("[data-step=save]");
      await page.waitFor("document.querySelector('[data-step=save]')?.dataset.stepState === 'done' || document.querySelector('[data-notice=error]') !== null", 90000);
      await page.sleep(700);
      return g.notice();
    },
    /** Compile through the pipeline; answers the compiler's summary line. */
    compile: async () => {
      await g.el("[data-step=compile]");
      await page.waitFor("['done','failed'].includes(document.querySelector('[data-step=compile]')?.dataset.stepState)", 240000);
      const line = "document.body.innerText.match(/Compile[^\\n]*Errors[^\\n]*/)?.[0] ?? null";
      let found = await q(line);
      if (!found) {
        await g.el("[data-action=toggle-log]");
        await page.sleep(400);
        found = await q(line);
      }
      return found ?? (await q("document.querySelector('[data-step=compile]').dataset.stepState"));
    },
    /** The page canvas as a PNG file: what the editor draws, pixel for pixel. */
    canvasPng: async (path) => {
      const data = await q("document.querySelector('[data-page-canvas]').toDataURL('image/png').split(',')[1]");
      writeFileSync(path, Buffer.from(data, "base64"));
    },
    /** A number that changes when the page canvas shows something else. */
    canvasSum: () =>
      q(`(() => { const c = document.querySelector('[data-page-canvas]'); const d = c.getContext('2d').getImageData(0, 0, c.width, c.height).data; let sum = 0; for (let i = 0; i < d.length; i += 4) sum = (sum * 31 + d[i] * 3 + d[i + 1] * 5 + d[i + 2] * 7) % 2147483647; return sum; })()`),
    exportSaved: (path) => exportSaved(page, path),
    errors: () => errorsOf(page).filter((line) => !line.startsWith("[vite]")),
  };
  return g;
}

export { openPane, SERVER };
