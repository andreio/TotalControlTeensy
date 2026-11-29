// The action list in the inspector's Events section, in headless Chrome.
//
//   node inspector.mjs COPY.HMI [SHOT_DIR]
import { mkdirSync } from "node:fs";
import { openPane } from "./pane.mjs";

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
const section = (name) => `document.querySelector('[data-inspector] [data-event-section=${name}]')`;
const rows = (name) => q(`[...${section(name)}.querySelectorAll('[data-fact-row], [data-action-row], [data-code-row]')].map((n) => n.textContent.replace(/\\s+/g, " ").trim())`);
const select = async (layer) => {
  await q(`document.querySelector('[data-layer="${layer}"]').scrollIntoView({ block: "center" })`);
  await page.sleep(150);
  await page.clickEl(`document.querySelector('[data-layer="${layer}"]')`);
  await page.waitFor("document.querySelector('[data-inspector]') !== null");
  await q("(() => { const tab = [...document.querySelectorAll('[data-inspector] [role=tab]')].find((t) => t.textContent.includes('Behaviour')); if (tab) tab.click(); return true; })()");
  await page.sleep(300);
};
const changes = () => q("document.querySelector('[data-step=edit]').textContent");
const clickText = (selector, text) =>
  q(`(() => { const el = [...document.querySelectorAll(${JSON.stringify(selector)})].find((n) => n.textContent.includes(${JSON.stringify(text)})); if (!el) return false; el.dispatchEvent(new PointerEvent("pointerdown", { bubbles: true, button: 0 })); el.dispatchEvent(new PointerEvent("pointerup", { bubbles: true, button: 0 })); el.click(); return true; })()`);

try {
  await page.waitFor("document.querySelector('[data-layer]') !== null");
  // The firmware answer is asked for once; wait for it so the rows can name the touch.
  await select("edit");
  await page.waitFor(`${section("codesup")} !== null`);
  await page.sleep(600);
  check("an event with little code opens as actions", (await q(`${section("codesup")}.dataset.eventMode`)) === "actions");
  let now = await rows("codesup");
  check("the touch report is a row, with the firmware's name", now[0]?.startsWith("Tell the firmware (touch id 3, EDIT)"), now);
  check("the statement is a row in words", now[1] === "Set its own picture to 2", now);
  check("press reads the same way", (await rows("codesdown"))[1] === "Set its own picture to 3", await rows("codesdown"));
  await shot("events");

  // ---- add, change, remove ------------------------------------------------------------
  await page.clickEl(`${section("codesup")}.querySelector('[data-action=add-action]')`);
  await page.waitFor("document.querySelector('[data-add-action-menu]') !== null");
  // The menu opens, and closes, with a short fade. Without waiting it out a
  // click lands on the menu that is still there (a screenshot used to be the wait).
  await page.sleep(400);
  await shot("add-menu");
  check("every kind of action is offered, and telling the firmware which page this is (sendme)", (await q("document.querySelectorAll('[data-add-action]').length")) === 9 && (await q("document.querySelector('[data-add-action=sendme]')?.textContent ?? ''")).includes("Tell the firmware which page this is"));
  await page.clickEl("document.querySelector('[data-add-action=page]')");
  await page.waitFor(`${section("codesup")}.querySelector('[data-action-editor]') !== null`);
  await page.sleep(500);
  now = await rows("codesup");
  check("“Go to a page” adds a row and opens it for change", now.length === 3 && now[2].startsWith("Go to"), now);
  check("one change", (await changes()).includes("1 change"), await changes());
  await shot("added");
  await page.clickEl(`${section("codesup")}.querySelector('[data-action-editor] [aria-label=Page]')`);
  await page.waitFor("document.querySelector('[role=option]') !== null");
  await page.sleep(300);
  check("the page is picked from a list", await clickText("[role=option]", "performance2"));
  await page.sleep(300);
  await page.clickEl(`${section("codesup")}.querySelector('[aria-label=Done]')`);
  await page.sleep(200);
  now = await rows("codesup");
  check("the row follows the pick", now[2] === "Go to page performance2", now);

  // The code is the truth: the code view shows the statement.
  await page.clickEl(`${section("codesup")}.querySelector('button[data-event-mode=code]')`);
  await page.sleep(500);
  check("Code shows the code", (await q(`${section("codesup")}.dataset.eventMode`)) === "code" && (await q(`${section("codesup")}.textContent`)).includes("page performance2"));
  check("with the report still said above it", (await rows("codesup"))[0]?.startsWith("Tell the firmware"));
  await shot("code");
  await page.clickEl(`${section("codesup")}.querySelector('button[data-event-mode=actions]')`);
  await page.sleep(300);

  // Something after the page change: warned about, softly.
  await page.clickEl(`${section("codesup")}.querySelector('[data-action=add-action]')`);
  await page.waitFor("document.querySelector('[data-add-action-menu]') !== null");
  await page.sleep(400);
  await page.clickEl("document.querySelector('[data-add-action=show]')");
  await page.sleep(500);
  now = await rows("codesup");
  check("a new action goes before the page change, not after it", now.length === 4 && now[3] === "Go to page performance2" && !now[2].startsWith("Go to"), now);
  check("so nothing stands after the page change", (await q(`${section("codesup")}.querySelector('[data-after-page]') === null`)));

  await q(`${section("codesup")}.querySelector('[data-action-kind=page] [data-action-remove]').click()`);
  await page.sleep(300);
  await q(`${section("codesup")}.querySelector('[data-action-kind=show] [data-action-remove]').click()`);
  await page.sleep(300);
  now = await rows("codesup");
  check("removing rows leaves what was there", now.length === 2 && now[1] === "Set its own picture to 2", now);
  // Each of those was one step: four undos (add, pick, add, remove, remove = five; back to the start).
  for (let i = 0; i < 5; i++) await page.clickEl("document.querySelector('[data-action=undo]')");
  await page.sleep(300);
  check("every edit was one undo step", (await changes()).includes("no changes") && (await q("document.querySelector('[data-action=undo]').disabled")), await changes());

  // ---- an event with only what the touch does without code ---------------------------------
  await select("r0");
  await page.waitFor(`${section("codesup")} !== null`);
  now = await rows("codesup");
  check("an event without code still says what the touch does", now.length === 1 && now[0].startsWith("Tell the firmware (touch id 11, L0)"), now);
  check("and is open as actions, not shown as empty", await q(`${section("codesup")}.getAttribute('data-event-mode') === 'actions' && ${section("codesup")}.querySelector('[data-action=add-code]') === null && ${section("codesup")}.querySelector('button[data-event-mode=code]') !== null`));
  await shot("empty");
  await page.clickEl(`${section("codesup")}.querySelector('button[data-event-mode=code]')`);
  await page.sleep(500);
  check("Code shows its (empty) code box", (await q(`${section("codesup")}.getAttribute('data-event-mode')`)) === "code");
  await page.clickEl(`${section("codesup")}.querySelector('.cm-content, textarea, [role=textbox]')`);
  await page.sleep(700);
  await page.type("r0.picc=3");
  await page.sleep(400);
  check("typing lands in the event", (await changes()).includes("1 change"), await changes());
  await page.clickEl("document.querySelector('[data-action=undo]')");
  await page.sleep(300);
  await page.clickEl(`${section("codesup")}.querySelector('button[data-event-mode=actions]')`);
  await page.sleep(500);
  now = await rows("codesup");
  check("Actions leads back from the empty code box", (await q(`${section("codesup")}.getAttribute('data-event-mode')`)) === "actions" && now.length === 1, now);

  // ---- Add code keeps working, on an event with nothing at all ---------------------------------
  await select("pInf0");
  await page.waitFor(`${section("codesup")} !== null`);
  check("an empty event offers an action and code", await q(`${section("codesup")}.querySelector('[data-action=add-action]') !== null && ${section("codesup")}.querySelector('[data-action=add-code]') !== null`));
  await page.clickEl(`${section("codesup")}.querySelector('[data-action=add-code]')`);
  await page.sleep(900);
  check("Add code opens the box and it stays open with the cursor in it", await q(`${section("codesup")}.contains(document.activeElement) && ${section("codesup")}.getAttribute('data-event-mode') === 'code'`));
  await page.clickEl(`${section("codesup")}.querySelector('button[data-event-mode=actions]')`);
  await page.sleep(500);
  check("Actions leads back from Add code: the empty event closes", await q(`${section("codesup")}.getAttribute('data-event-mode') === null && ${section("codesup")}.querySelector('[data-action=add-action]') !== null`));
  // Left empty, it closes again.
  await page.clickEl(`${section("codesdown")}.querySelector('[data-action=add-code]')`);
  await page.sleep(900);
  check("another Add code opens", await q(`${section("codesdown")}.contains(document.activeElement)`));
  await page.clickEl("document.querySelector('[data-inspector] [aria-label=\"Find a property\"]')");
  await page.sleep(700);
  check("left empty, it closes", (await q(`${section("codesdown")}.getAttribute('data-event-mode')`)) === null);

  // ---- a long event opens as code -------------------------------------------------------------
  await select("blink_timer");
  await page.waitFor(`${section("codestimer")} !== null`);
  check("a long event opens as code", (await q(`${section("codestimer")}.dataset.eventMode`)) === "code");
  await page.clickEl(`${section("codestimer")}.querySelector('button[data-event-mode=actions]')`);
  await page.sleep(400);
  now = await rows("codestimer");
  check("as actions it reads in words, with its conditions", now[0] === "Add 13 to aphV valueif rising.val==1" && now[1] === "Subtract 13 from aphV valueotherwise", now.slice(0, 3));
  check("conditions are set apart as chips", (await q(`${section("codestimer")}.querySelectorAll('[data-condition]').length`)) > 10);
  await shot("long");
  await page.clickEl(`${section("codestimer")}.querySelector('button[data-event-mode=code]')`);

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
console.log(failed === 0 ? "ok   actions in the inspector" : `FAIL actions in the inspector: ${failed} failed`);
process.exit(failed === 0 ? 0 : 1);
