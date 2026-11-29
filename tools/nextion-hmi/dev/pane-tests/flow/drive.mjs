// The flow view in headless Chrome, on a copy of a project: drag a control
// onto a page, remove the link, drag again, save, compile, undo.
//
//   node drive.mjs COPY.HMI [SHOT_DIR]
//
// COPY.HMI is only read (the pane saves into the browser's private copy).
// Needs the test server (with a compile environment) and the dev server; see
// pane.mjs. Compiles once: about half a minute.
import { mkdirSync } from "node:fs";
import { centre, openPane, SERVER } from "./pane.mjs";

const [file, shots] = process.argv.slice(2);
if (shots) mkdirSync(shots, { recursive: true });
let failed = 0;
const check = (what, ok, detail) => {
  if (!ok) failed++;
  console.log(`${ok ? "ok  " : "FAIL"} ${what}${ok || detail === undefined ? "" : "  " + JSON.stringify(detail)}`);
};
const shot = async (page, name) => shots && page.shot(`${shots}/${name}.png`);

// FLOW_REAL_FIRMWARE=1: let GET /api/firmware reach the server instead of
// answering it with firmware.fixture.json.
const page = await openPane(file, { firmware: process.env.FLOW_REAL_FIRMWARE ? null : "fixture" });
const q = (js) => page.eval(js);
const links = () =>
  q(`[...document.querySelectorAll('[data-flow-link]')].map((n) => n.dataset.linkKind + ":" + n.dataset.linkFrom + ">" + n.dataset.linkTo + (n.dataset.linkConditional === "true" ? "?" : ""))`);
const releaseRows = () =>
  q(`[...document.querySelectorAll('[data-panel-event=codesup] [data-action-row], [data-panel-event=codesup] [data-code-row]')].map((n) => n.textContent.trim())`);
const pageIndex = (name) => q(`[...document.querySelectorAll('[data-flow-page]')].find((n) => n.dataset.flowPage === ${JSON.stringify(name)})?.dataset.flowNode.slice(5)`);
const controlOf = (pageName, name) =>
  q(`document.querySelector('[data-flow-page=${JSON.stringify(pageName).replace(/"/g, "\\'")}] [data-control-name=${JSON.stringify(name).replace(/"/g, "\\'")}]')?.dataset.flowControl`);

try {
  await page.clickEl("document.querySelector('[data-nav=flow]')");
  await page.waitFor("document.querySelectorAll('[data-flow-node]').length > 0");
  await page.waitFor("document.querySelector('[data-flow-node=firmware] [data-fw-touch]') !== null");
  await page.sleep(800);

  // ---- the story of the real project --------------------------------------------------
  const story = await q("document.querySelector('[data-flow-story]').textContent");
  console.log("     " + story);
  const before = await links();
  check("pages and the firmware are nodes", (await q("document.querySelectorAll('[data-flow-node^=\"page:\"]').length")) === 4 && (await q("document.querySelector('[data-flow-node=firmware]') !== null")));
  check("no page link to begin with", before.every((l) => !l.startsWith("page:")), before);
  check("three pages report to the firmware", before.filter((l) => l.startsWith("report:")).length === 3, before);
  check("the firmware opens pages, dashed", before.filter((l) => l.startsWith("firmware:firmware>") && l.endsWith("?")).length === 4, before);
  check("swipes are drawn (a swipe and its way back as one line)", before.filter((l) => l.startsWith("swipe:")).length === 3, before);
  check("PAGE_LEFT = 8 is a touch the firmware acts on", await q("document.querySelector('[data-fw-touch=\"8\"]')?.dataset.fwHandled === 'true' && document.querySelector('[data-fw-touch=\"8\"]').textContent.includes('PAGE_LEFT')"));
  check("EDIT = 3 is named but not acted on", await q("document.querySelector('[data-fw-touch=\"3\"]')?.dataset.fwHandled === 'false'"));
  check("q13 is reported without a name", await q("document.querySelector('[data-fw-unnamed]')?.textContent.includes('q13')"));
  check("r%d.picc is said to exist only on main", await q("document.querySelector('[data-fw-set=\"r%d.picc\"]')?.textContent.includes('only on main')"));
  check("keybdA: only the firmware opens it", await q("document.querySelector('[data-flow-page=keybdA] [data-fact=problem]')?.textContent.includes('only the firmware')"));
  check("keybdA goes back to its caller", await q("document.querySelector('[data-flow-page=keybdA] [data-fact=returns]') !== null"));
  check("main starts", await q("document.querySelector('[data-flow-page=main] [data-start]') !== null"));
  await shot(page, "story");

  // ---- drag pageLeft on main onto performance -------------------------------------------
  const source = await controlOf("main", "pageLeft");
  check("main.pageLeft is a spot on the picture", source === `${await pageIndex("main")}/8`, source);
  const from = await centre(page, `document.querySelector('[data-flow-control="${source}"]')`);
  const to = await centre(page, "document.querySelector('[data-flow-page=performance]')");
  await page.mouse("mousePressed", from.x, from.y);
  for (let i = 1; i <= 10; i++) await page.mouse("mouseMoved", from.x + ((to.x - from.x) * i) / 10, from.y + ((to.y - from.y) * i) / 10);
  await page.sleep(200);
  check("while dragging: the page lights up as the target", (await q("document.querySelector('[data-flow-page=performance]').dataset.drop")) === "over");
  check("while dragging: a loose line follows", await q("document.querySelector('[data-flow-loose]') !== null"));
  await shot(page, "dragging");
  await page.mouse("mouseReleased", to.x, to.y);
  await page.sleep(500);
  const main = await pageIndex("main");
  const performance = await pageIndex("performance");
  let now = await links();
  check("dropping adds one link main > performance", now.filter((l) => l === `page:page:${main}>page:${performance}`).length === 1 && now.length === before.length + 1, now);
  check("the notice says so", (await q("document.querySelector('[data-flow-notice]')?.textContent ?? ''")).includes("pageLeft now goes to performance"));
  check("the control is picked and its release event reads the action", (await releaseRows()).some((r) => r.startsWith("Go to page performance")), await releaseRows());
  const rowsWith = await releaseRows();
  await shot(page, "linked");

  // ---- remove the link: only that statement goes ------------------------------------------
  await q("document.querySelector('[data-flow-link][data-link-kind=page] path.pointer-events-auto').dispatchEvent(new MouseEvent('click', { bubbles: true }))");
  await page.waitFor("document.querySelector('[data-action=remove-link]') !== null");
  await shot(page, "link-picked");
  await page.clickEl("document.querySelector('[data-action=remove-link]')");
  await page.sleep(400);
  now = await links();
  check("removing the link removes it", JSON.stringify(now) === JSON.stringify(before), now);
  const rowsWithout = await releaseRows();
  check("the rest of the release event is as it was", JSON.stringify(rowsWithout) === JSON.stringify(rowsWith.filter((r) => !r.startsWith("Go to page"))), rowsWithout);

  // ---- link through the menu instead ----------------------------------------------------
  await page.eval(`(() => {
    const select = document.querySelector('select[aria-label="Go to a page when released"]');
    const setter = Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype, "value").set;
    setter.call(select, "${performance}");
    select.dispatchEvent(new Event("change", { bubbles: true }));
    return true;
  })()`);
  await page.sleep(400);
  now = await links();
  check("choosing a page from the list adds the same link", now.filter((l) => l === `page:page:${main}>page:${performance}`).length === 1, now);

  // ---- a link inside an if is drawn as conditional ---------------------------------------
  // (typed in the inspector's code box would do the same; here through undo-able edits)

  // ---- save, compile ----------------------------------------------------------------------
  await page.clickEl("document.querySelector('[data-step=save]')");
  await page.waitFor("document.querySelector('[data-step=save]')?.dataset.stepState === 'done'", 30000);
  check("saved", true);
  const code = await page.eval(`(async () => {
    const file = await window.__flowHandle.getFile();
    const opened = await (await fetch(${JSON.stringify(SERVER)} + "/api/open?name=check.HMI", { method: "POST", headers: { "Content-Type": "application/octet-stream" }, body: file })).json();
    const component = opened.pages.find((p) => p.name === "main").components[8];
    return component.events.find((e) => e.section === "codesup").code;
  })()`);
  check("the saved file has the statement at the end of the release event", code === "pageLeft.picc=2\npage performance", code);
  await page.clickEl("document.querySelector('[data-step=compile]')");
  await page.waitFor("['done','failed'].includes(document.querySelector('[data-step=compile]')?.dataset.stepState)", 180000);
  const compiled = await q("document.querySelector('[data-step=compile]').dataset.stepState");
  const log = await page.eval(`(async () => { const b = document.querySelector('[data-action=toggle-log]'); if (b) b.click(); await new Promise((r) => setTimeout(r, 400)); return document.body.innerText.match(/Compile[^\\n]*Errors[^\\n]*/)?.[0] ?? ""; })()`);
  check("it compiles with 0 errors", compiled === "done", log);
  console.log("     " + log);
  await shot(page, "compiled");

  // ---- undo ---------------------------------------------------------------------------------
  await page.clickEl("document.querySelector('[data-action=undo]')");
  await page.sleep(500);
  now = await links();
  check("undo removes the link", JSON.stringify(now) === JSON.stringify(before), now);
  await page.clickEl("document.querySelector('[data-action=redo]')");
  await page.sleep(400);
  check("redo brings it back", (await links()).filter((l) => l.startsWith("page:")).length === 1);
  await page.clickEl("document.querySelector('[data-action=undo]')");
  await page.sleep(300);

  // ---- trying it: touch, and follow --------------------------------------------------------
  await page.clickEl("document.querySelector('[data-action=try-flow]')");
  await page.waitFor("document.querySelector('[data-flow-preview]') !== null");
  await page.sleep(500);
  check("the preview starts on the start page", (await q("document.querySelector('[data-preview-page]').dataset.previewPage")) === "main");
  await page.clickEl("document.querySelector('[data-preview-control=pageRight]')");
  await page.sleep(300);
  const said = await q("document.querySelector('[data-preview-step]').textContent");
  check("touching pageRight says what the display does and what the firmware makes of it", said.includes("Pressed: set its own picture to 3") && said.includes("PAGE_RIGHT") && said.includes("acts on it"), said);
  check("where the firmware decides, its possible answers are offered", (await q("[...document.querySelectorAll('[data-preview-choice]')].map((b) => b.dataset.previewChoice).join(' ')")) === "performance performance2 keybdA");
  await shot(page, "preview");
  await page.clickEl("document.querySelector('[data-preview-choice=performance]')");
  await page.sleep(300);
  check("choosing an answer goes there", (await q("document.querySelector('[data-preview-page]').dataset.previewPage")) === "performance");
  await page.clickEl("document.querySelector('[data-preview-swipe=right]')");
  await page.sleep(300);
  check("a swipe is followed at once", (await q("document.querySelector('[data-preview-page]').dataset.previewPage")) === "main");
  await page.key("Escape");
  await page.sleep(300);
  check("Escape closes the preview", await q("document.querySelector('[data-flow-preview]') === null"));

  // ---- nodes can be moved, and the place is remembered --------------------------------------
  const handle = await centre(page, "document.querySelector('[data-flow-page=keybdA] [data-flow-handle]')");
  const was = await page.rect("document.querySelector('[data-flow-page=keybdA]')");
  await page.drag(handle.x, handle.y, handle.x + 60, handle.y + 90);
  await page.sleep(300);
  const moved = await page.rect("document.querySelector('[data-flow-page=keybdA]')");
  check("dragging a page by its name moves it", moved.y - was.y > 20 && (await q("document.querySelector('[data-action=tidy]') !== null")), { was, moved });
  check("the place is kept in the browser, per project", (await q("Object.keys(localStorage).filter((k) => k.startsWith('displayEditor.flow.positions.')).map((k) => k + '=' + localStorage.getItem(k)).join(' ')")).includes("page/keybdA"));
  await page.clickEl("document.querySelector('[data-action=tidy]')");
  await page.sleep(300);
  const tidy = await page.rect("document.querySelector('[data-flow-page=keybdA]')");
  check("Tidy up puts it back", Math.abs(tidy.y - was.y) < 2 && Math.abs(tidy.x - was.x) < 2, { was, tidy });

  // ---- open in the page, open the code -------------------------------------------------------
  await page.clickEl(`document.querySelector('[data-flow-control="${source}"]')`);
  await page.waitFor("document.querySelector('[data-action=open-code]') !== null");
  await page.clickEl("document.querySelector('[data-panel-event=codesup]').closest('section').querySelector('[data-action=open-code]')");
  await page.waitFor("document.querySelector('[data-inspector] [data-event-section=codesup]') !== null");
  await page.sleep(600);
  check("“Code” leads to the page, the component and its event's code", (await q("document.querySelector('[data-inspector] [data-event-section=codesup]').dataset.eventMode")) === "code");
  await shot(page, "open-code");

  const errors = page.logs.filter((l) => /EXCEPTION|Warning:|Error:/.test(l));
  check("no console errors", errors.length === 0, errors.slice(0, 5));
} catch (error) {
  failed++;
  console.log("FAIL " + error.message);
  if (shots) await page.shot(`${shots}/failed.png`);
  console.log(page.logs.slice(-10).join("\n"));
} finally {
  await page.close();
}
console.log(failed === 0 ? "ok   flow in the pane" : `FAIL flow in the pane: ${failed} failed`);
process.exit(failed === 0 ? 0 : 1);
