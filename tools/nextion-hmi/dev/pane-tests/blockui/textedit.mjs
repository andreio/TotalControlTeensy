// Typing a text on the canvas: double click, type, Enter; Escape; the limit.
//
//   node textedit.mjs COPY.HMI [SHOT_DIR]
import { mkdirSync } from "node:fs";
import { openPane, errorsOf } from "./pane.mjs";

const [file, shots] = process.argv.slice(2);
if (shots) mkdirSync(shots, { recursive: true });
let failed = 0;
const check = (what, ok, detail) => {
  if (!ok) failed++;
  console.log(`${ok ? "ok  " : "FAIL"} ${what}${ok || detail === undefined ? "" : "  " + JSON.stringify(detail)}`);
};
const page = await openPane(file);
const q = (js) => page.eval(js);
const shot = async (name) => shots && page.shot(`${shots}/${name}.png`);
const pick = async (name) => {
  await q(`document.querySelector('[data-layer="${name}"]').scrollIntoView({ block: "center" })`);
  await page.clickEl(`document.querySelector('[data-layer="${name}"]')`);
  await page.sleep(150);
};
/** Where a component is in the window, from the selection label of the canvas. */
const boxOf = async (name) => {
  await pick(name);
  const label = await q("document.querySelector('[data-selection-label]')?.textContent");
  const [, x, y, w, h] = /(-?\d+), (-?\d+)\s+(\d+) × (\d+)/.exec(label).map(Number);
  const canvas = await page.rect("document.querySelector('[data-page-canvas]')");
  const zoom = canvas.w / 480;
  return { x: canvas.x + (x + w / 2) * zoom, y: canvas.y + (y + h / 2) * zoom };
};
const dblclick = async (at) => {
  await page.click(at.x, at.y);
  await page.click(at.x, at.y, { clickCount: 2 });
  await page.sleep(250);
};
/** The txt of the selected component, as the inspector shows it. */
const txt = () => q("(document.querySelector('[data-attribute=txt] textarea, [data-attribute=txt] input'))?.value");
const typeOver = async (text) => {
  // The box opens with its text selected: typing replaces it.
  await page.type(text);
  await page.sleep(100);
};

try {
  const at = await boxOf("loop0");
  const before = await txt();
  await dblclick(at);
  check("a double click on loop0 opens a box on it", await q("document.querySelector('[data-text-editor] textarea') !== null"));
  check("with its text selected", await q("(() => { const t = document.querySelector('[data-text-editor] textarea'); return document.activeElement === t && t.selectionStart === 0 && t.selectionEnd === t.value.length; })()"));
  check("it says how much the text holds", /\d+ \/ \d+/.test(await q("document.querySelector('[data-text-count]')?.textContent ?? ''")), await q("document.querySelector('[data-text-count]')?.textContent"));
  await typeOver("Solo");
  await shot("text-typing");
  await page.key("Enter");
  await page.sleep(250);
  check("Enter closes the box", await q("document.querySelector('[data-text-editor]') === null"));
  check("the document has the new text", (await txt()) === "Solo", await txt());
  check("the project is edited", (await q("document.querySelector('[data-step=edit]')?.textContent")).includes("1 change"), await q("document.querySelector('[data-step=edit]')?.textContent"));
  await shot("text-set");
  await page.clickEl("document.querySelector('[data-action=undo]')");
  await page.sleep(250);
  check("one undo brings the old text back", (await txt()) === before && (await q("document.querySelector('[data-step=edit]')?.textContent")).includes("no changes"), await txt());

  // Escape leaves it as it was.
  await dblclick(at);
  await typeOver("Nope");
  await page.key("Escape");
  await page.sleep(250);
  check("Escape closes the box and changes nothing", (await q("document.querySelector('[data-text-editor]') === null")) && (await txt()) === before && (await q("document.querySelector('[data-step=edit]')?.textContent")).includes("no changes"), await txt());

  // The limit: txt_maxl.
  await dblclick(at);
  const max = Number((await q("document.querySelector('[data-text-count]').textContent")).split("/")[1]);
  await typeOver("x".repeat(max));
  await page.type("y");
  await page.sleep(100);
  const held = await q("document.querySelector('[data-text-editor] textarea').value");
  check(`it stops at the ${max} characters the component holds, and says so`, held === "x".repeat(max) && (await q("document.querySelector('[data-text-hint]').textContent")).includes(String(max)), { held, hint: await q("document.querySelector('[data-text-hint]').textContent") });
  await shot("text-full");
  // A click elsewhere takes the text.
  const canvas = await page.rect("document.querySelector('[data-page-canvas]')");
  await page.click(canvas.x + canvas.w - 6, canvas.y + canvas.h - 6);
  await page.sleep(300);
  await pick("loop0");
  check("clicking away takes the text", (await txt()) === "x".repeat(max), await txt());
  await page.clickEl("document.querySelector('[data-action=undo]')");
  await page.sleep(200);

  // Something without text: nothing opens.
  const crop = await boxOf("edit");
  await dblclick(crop);
  check("a double click on a crop opens nothing", await q("document.querySelector('[data-text-editor]') === null"));

  // A locked layer is not edited this way.
  await pick("loop0");
  await page.key("l", 8 | 4, "KeyL"); // shift + cmd
  await page.sleep(200);
  const locked = await q(`document.querySelector('[data-layer-lock="loop0"]')?.getAttribute('aria-label')`);
  await dblclick(at);
  check("a locked layer is not edited this way", locked === "Unlock loop0" && (await q("document.querySelector('[data-text-editor]') === null")), locked);
  await page.key("l", 8 | 4, "KeyL");
  const errors = errorsOf(page);
  check("no console errors", errors.length === 0, errors);
} catch (error) {
  failed++;
  console.log("FAIL", error.message);
  if (shots) await page.shot(`${shots}/text-failed.png`);
  console.log(page.logs.slice(-8).join("\n"));
} finally {
  await page.close();
}
process.exit(failed ? 1 : 0);
