// Screenshots of the flow view, to look at. Usage:
//   node shots.mjs FILE.HMI OUT_DIR [fixture|none]
import { mkdirSync } from "node:fs";
import { centre, openPane } from "./pane.mjs";

const [file, out, firmware = "fixture"] = process.argv.slice(2);
mkdirSync(out, { recursive: true });
const page = await openPane(file, { firmware: firmware === "none" ? null : "fixture" });
try {
  await page.clickEl("document.querySelector('[data-nav=flow]')");
  await page.waitFor("document.querySelectorAll('[data-flow-node]').length > 0");
  await page.sleep(1500);
  await page.shot(`${out}/1-overview.png`);
  console.log(await page.eval("document.querySelector('[data-flow-story]').textContent"));
  console.log("nodes", await page.eval("[...document.querySelectorAll('[data-flow-node]')].map((n) => n.dataset.flowNode).join(' ')"));
  console.log("links", await page.eval("[...document.querySelectorAll('[data-flow-link]')].map((n) => n.dataset.linkKind).join(' ')"));
  const spot = await page.eval("document.querySelector('[data-flow-control]')?.dataset.flowControl");
  if (spot) {
    const pick = process.env.SHOT_CONTROL ?? spot;
    const at = await centre(page, `document.querySelector('[data-flow-control="${pick}"]')`);
    await page.mouse("mouseMoved", at.x, at.y);
    await page.sleep(300);
    await page.shot(`${out}/2-hover.png`);
    await page.click(at.x, at.y);
    await page.sleep(400);
    await page.shot(`${out}/3-control.png`);
  }
  if (await page.eval("document.querySelector('[data-flow-node=firmware] [data-flow-handle]') !== null")) {
    const chip = await page.eval("document.querySelector('[data-fw-touch]') !== null");
    if (chip) {
      await page.clickEl("document.querySelector('[data-fw-touch=\"8\"]') ?? document.querySelector('[data-fw-touch]')");
      await page.sleep(400);
      await page.shot(`${out}/4-firmware-touch.png`);
    }
  }
  await page.clickEl("document.querySelector('[data-flow-node^=\"page:\"] [data-flow-handle]')");
  await page.sleep(400);
  await page.shot(`${out}/5-page.png`);
  const link = await page.eval("document.querySelector('[data-flow-link] path.pointer-events-auto') !== null");
  if (link) {
    await page.eval("document.querySelector('[data-flow-link] path.pointer-events-auto').dispatchEvent(new MouseEvent('click', { bubbles: true }))");
    await page.sleep(400);
    await page.shot(`${out}/6-link.png`);
  }
  const errors = page.logs.filter((l) => /EXCEPTION|Error|Warning:/.test(l));
  console.log(errors.length ? "console:\n" + errors.join("\n") : "console: clean");
} catch (error) {
  await page.shot(`${out}/failed.png`);
  console.log(page.logs.slice(-15).join("\n"));
  throw error;
} finally {
  await page.close();
}
