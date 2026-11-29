// What the first real project built through the pane showed to be wrong, each
// reached the way its user reached it: a caption on a tile and a banner's
// live label (the text must stay on top of its art; on a saved block the pane
// asks first), a banner's second text, a settings row and a text field that
// can be touched, a stepper that reports nothing and repeats while held,
// copies with texts of their own, the "on" example of a One-of-several, the
// font of a live text (which, why, a font made to match), Esc in a list inside
// a dialog, sendme and a page by its number as actions, Actions/Code per
// component, the Edited count, a keyboard page in the theme's colours, the
// flow view's line switches. Saved and compiled twice.
//
//   node fixes.mjs ORIGINAL.HMI WORK_DIR [SHOT_DIR]
import { join } from "node:path";
import { gestures, openPane, run, session, TOOL } from "./lib.mjs";

const [file, work, shots] = process.argv.slice(2);
const { state, check } = session(file, shots);
const page = await openPane(file);
const g = gestures(page, shots);
const q = g.q;
const J = JSON.stringify;

const tab = async (name) => g.el(`[data-block-tab=${name}]`);
const parts = async () => {
  await tab("firmware");
  return q(`[...document.querySelectorAll('[data-block-part]')].map((n) => n.dataset.blockPart)`);
};
const text = (selector) => q(`document.querySelector(${J(selector)})?.innerText ?? ""`);
/** Type into a row of the block inspector's Look tab. */
const typeInto = async (selector, value, enter = true) => {
  await g.el(selector);
  await q(`document.querySelector(${J(selector)}).select()`);
  await page.type(value);
  if (enter) await page.key("Enter");
  else await q("document.activeElement.blur(), true");
  await page.sleep(300);
};
const lookText = async (key, value) => {
  await tab("look");
  await typeInto(`[data-block-inspector] [data-field="${key}"] input`, value);
};
const lookSwitch = async (key) => {
  await tab("look");
  await g.el(`[data-block-inspector] [data-field="${key}"] [role=switch]`);
};
const bodyPointer = () => q("document.body.style.pointerEvents");

try {
  await g.addPage();

  // ---- 1. a caption on a tile ----------------------------------------------------------
  const tile = await g.insert("tile", 8, 8);
  await lookText("caption", "BPM");
  let made = await parts();
  check("a tile with a caption: its art lies under its text, the touch area on top", J(made) === J([`${tile}A`, tile, `${tile}H`]), made);
  check("which is what the block describes", (await g.status()) === "pending", await g.status());
  check("nothing was asked: the block was never saved", (await g.notice()) === "", await g.notice());
  await g.shot("fixes-1-caption");

  // ---- 1b, 9. a banner's label that can change, and its second text ------------------------
  const note = await g.insert("banner", 8, 56);
  await lookSwitch("labelLive");
  made = await parts();
  check("a banner whose label can change: art first, then the text", J(made) === J([`${note}A`, note]), made);
  await lookSwitch("detailLive");
  made = await parts();
  check("its second text that can change is a text component too", J(made) === J([`${note}A`, note, `${note}D`]) && (await g.status()) === "pending", made);

  // ---- 2. a settings row is touched --------------------------------------------------------
  const row = await g.insert("list", 0, 96);
  await tab("touch");
  check("a settings row can be touched: it reports on request and has actions", (await g.has("[aria-label='Tell the firmware']")) && (await g.has("[data-block-inspector] [data-event-section=codesup]")), await text("[data-block-section=touch]"));
  // 10. "sendme" and a page by its number, as actions.
  await g.el("[data-block-inspector] [data-event-section=codesup] [data-action=add-action]");
  await page.waitFor("document.querySelector('[data-add-action-menu]') !== null");
  await page.sleep(300);
  await g.el("[data-add-action=sendme]");
  await page.sleep(300);
  if (await g.has("[data-block-inspector] [aria-label=Done]")) await g.el("[data-block-inspector] [aria-label=Done]");
  check("\"Tell the firmware which page this is\" is an action to pick", (await text("[data-block-inspector] [data-event-section=codesup]")).includes("Tell the firmware which page is showing"), await text("[data-block-inspector] [data-event-section=codesup]"));
  await g.el("[data-block-inspector] [data-event-section=codesup] [data-action=add-action]");
  await page.waitFor("document.querySelector('[data-add-action-menu]') !== null");
  await page.sleep(300);
  await g.el("[data-add-action=page]");
  await page.waitFor("document.querySelector('[data-block-inspector] [data-action-editor] [aria-label=Page]') !== null");
  await g.el("[data-block-inspector] [data-action-editor] [aria-label=Page]");
  await page.waitFor("[...document.querySelectorAll('[role=option]')].some((o) => o.textContent.includes('a page by its number'))");
  await page.clickEl("[...document.querySelectorAll('[role=option]')].find((o) => o.textContent.includes('a page by its number'))");
  await page.sleep(400);
  check("a page can be given by a variable that holds its number", (await q("document.querySelector('[data-block-inspector] [aria-label=\"Where the page\\'s number is\"]')?.value")) === "sys0", await text("[data-block-inspector] [data-event-section=codesup]"));
  if (await g.has("[data-block-inspector] [aria-label=Done]")) await g.el("[data-block-inspector] [aria-label=Done]");
  check("which reads \"the page whose number is in sys0\"", (await text("[data-block-inspector] [data-event-section=codesup]")).includes("Go to the page whose number is in sys0"), await text("[data-block-inspector] [data-event-section=codesup]"));
  await g.shot("fixes-2-row");

  // ---- 3, 7. a stepper that tells the firmware nothing, and repeats while held ---------------
  const stepper = await g.insert("stepper", 8, 150);
  await tab("touch");
  await g.el("[aria-label='Tell the firmware'] [data-choice=none]");
  check("a stepper that never reports keeps its Touch tab: both pieces, with their actions", (await g.count("[data-block-section=touch] [aria-label='Which piece']")) === 1 && (await g.has("[data-block-inspector] [data-event-section=codesdown]")), await text("[data-block-section=touch]"));
  check("and can be told to report again", (await g.has("[aria-label='Tell the firmware'] [data-choice=both]")));
  check("it has \"Repeats while held\" and no long press", (await g.has("[data-field=repeat] [role=switch]")) && !(await g.has("[data-field=longPress]")), await text("[data-block-section=behaviours]"));
  await g.el("[data-field=repeat] [role=switch]");
  made = await parts();
  check("repeating adds one timer", J(made) === J([stepper, `${stepper}M`, `${stepper}P`, `${stepper}T`, `${stepper}R`]) && (await g.status()) === "pending", made);
  // 10. Actions or Code is chosen per event of one component, not for every block.
  await tab("touch");
  const release = "[data-block-inspector] [data-event-section=codesup]";
  await page.clickEl(`document.querySelector(${J(release + " [data-event-mode=code]")})`);
  await page.sleep(300);
  const here = await q(`document.querySelector(${J(release)}).dataset.eventMode`);
  await g.click(100, 110); // the settings row
  await tab("touch");
  const there = await q(`document.querySelector(${J(release)}).dataset.eventMode`);
  check("showing one event as code does not switch the same event of another block", here === "code" && there === "actions", [here, there]);

  // ---- 3. a text field reports its touch ------------------------------------------------------
  const field = await g.insert("field", 180, 150);
  await tab("touch");
  check("a text field: touching it opens the keyboard, and it can report and act", (await text("[data-touch-keyboard]")).includes("keybdA") && (await g.has("[aria-label='Tell the firmware']")), await text("[data-block-section=touch]"));
  await g.el("[aria-label='Tell the firmware'] [data-choice=release]");
  check("reporting is on its text, which is what is touched", (await g.status()) === "pending" && (await text("[data-block-section=touch]")).includes("As id"), await text("[data-block-section=touch]"));

  // ---- 6. copies with texts of their own --------------------------------------------------------
  const before = await g.canvasSum();
  const grid = await g.insert("toggle-row", 8, 200);
  await tab("look");
  const same = await g.canvasSum();
  await g.el("[data-field=copyTexts] [data-choice=pattern]");
  check("numbered texts for the copies", (await text("[data-field=textPattern]")).includes("Shows FX1, FX2, FX3"), await text("[data-field=textPattern]"));
  check("drawn on the page", (await g.canvasSum()) !== same && same !== before);
  await g.el("[data-field=copyTexts] [data-choice=list]");
  check("or a list, started from what they show", (await q("document.querySelector('[data-field=texts] textarea').value")) === "FX1\nFX2\nFX3\nFX4\nFX5", await q("document.querySelector('[data-field=texts] textarea').value"));
  await typeInto("[data-field=texts] textarea", "Dly\nRev\nMod\nCmp\nDrv", false);
  check("the grid is still in step", (await g.status()) === "pending" && (await g.blockName()) === grid, await g.status());
  await g.shot("fixes-3-copies");

  // ---- 8. the "on" example of a One-of-several --------------------------------------------------
  await g.addPage();
  const seg = await g.insert("segmented", 8, 8);
  await tab("firmware");
  check("the firmware tab says how a segment is lit", (await text("[data-firmware-line=state]")).includes("One segment is lit at a time"), await text("[data-block-section=firmware]"));
  await tab("look");
  const dark = await g.canvasSum();
  await g.el("[data-block-states] [data-state=on]");
  await page.sleep(400);
  const lit = await g.canvasSum();
  // The strip's own drawing of "on": some of it lit, not all of it (one segment of three).
  const share = await q(`(() => {
    const on = document.querySelector('[data-block-states] [data-state=on] canvas');
    const off = document.querySelector('[data-block-states] [data-state=normal] canvas');
    const a = on.getContext('2d').getImageData(0, 0, on.width, on.height).data;
    const b = off.getContext('2d').getImageData(0, 0, off.width, off.height).data;
    const third = Math.floor(on.width / 3);
    const differs = [0, 0, 0];
    for (let y = 0; y < on.height; y++) for (let x = 0; x < third * 3; x++) {
      const i = (y * on.width + x) * 4;
      if (a[i] !== b[i] || a[i + 1] !== b[i + 1] || a[i + 2] !== b[i + 2]) differs[Math.floor(x / third)]++;
    }
    return differs;
  })()`);
  check("\"On\" is shown as one chosen segment, in the inspector as on the page", lit !== dark && share[0] > 50 && share[1] < share[0] / 4 && share[2] < share[0] / 4, share);
  await g.el("[data-block-states] [data-state=normal]");
  await g.shot("fixes-4-segments");

  // ---- 4. the font of a live text -----------------------------------------------------------------
  const head = await g.insert("header", 0, 60);
  await tab("look");
  check("a status header's fields have a font row", (await g.has("[data-block-inspector] [data-field=font]")) && (await g.has("[data-block-inspector] [data-field=samples]")), await text("[data-block-section=look]"));
  const dialog = await g.insert("dialog", 90, 104);
  await lookSwitch("labelLive");
  await lookSwitch("detailLive");
  check("a dialog's message has a font of its own to choose", (await g.has("[data-block-inspector] [data-field=font]")) && (await g.has("[data-block-inspector] [data-field=font-detail]")), await text("[data-block-section=look]"));
  await g.el("[data-block-inspector] [data-field=font-detail] button[aria-label]");
  await page.sleep(300);
  const fontNames = await q("[...document.querySelectorAll('[role=dialog] button')].map((b) => b.textContent)");
  await page.clickEl("[...document.querySelectorAll('[role=dialog] button')].at(-1)");
  await page.sleep(400);
  check("giving the message another font leaves the block in step", (await g.status()) === "pending" && fontNames.length > 1, [await g.status(), fontNames.length]);
  check("a font taller than its text's box is said to be cut off", (await g.count("[data-font-tall]")) >= 1 || !/\b(6[4-9]|[7-9]\d|1\d\d) px/.test(fontNames.at(-1)), fontNames.at(-1));

  await g.showPage("page0");
  await g.click(20, 30);
  check("the tile is picked again", (await g.blockName()) === tile, await g.blockName());
  await tab("look");
  const why = await text("[data-block-inspector] [data-font-why=label]");
  check("the font row says which font was chosen and why", /Chosen for you/.test(why) && /lettering is \d+ px/.test(why) && /box \d+ px high/.test(why), why);
  await g.el("[data-action=make-matching-font]");
  await page.waitFor("document.querySelector('[data-make-font] [data-font-facts]') !== null", 30000);
  check("\"Make a font that matches\" opens the generator set for that label", /letters as large as the art's/.test(await text("[data-font-match]")), await text("[data-font-match]"));
  // 5. Esc with a list open inside the dialog closes the list and nothing else.
  await g.el("[data-make-font] [data-control=family]");
  await page.waitFor("document.querySelector('[role=option]') !== null");
  await page.key("Escape");
  await page.sleep(700);
  check("Esc in the Typeface list closes the list and leaves the dialog", (await g.has("[data-make-font]")) && (await g.count("[role=option]")) === 0, [await g.has("[data-make-font]"), await g.count("[role=option]")]);
  await g.el("[data-make-font] [data-control=weight]");
  await page.waitFor("document.querySelector('[role=option]') !== null");
  await page.key("Escape");
  await page.sleep(700);
  check("the same for the Weight list", (await g.has("[data-make-font]")) && (await g.count("[role=option]")) === 0);
  await g.shot("fixes-5-match-font");
  await g.el("[data-make-font] [data-action=add-generated-font]");
  await page.waitFor("document.querySelector('[data-make-font]') === null", 30000);
  await page.sleep(600);
  check("after the dialog the page takes the mouse again", (await bodyPointer()) === "", await bodyPointer());
  const fontNow = await text("[data-block-inspector] [data-field=font]");
  check("the new font is the label's font, and the block is in step", !/Chosen for you/.test(fontNow) && /best fit/.test(fontNow) && (await g.status()) === "pending", fontNow);
  // The freeze as it was reported: the list open, Esc, Esc. Nothing may be left dead.
  await g.el("[data-nav=assets]");
  await g.el("[data-action=make-font]");
  await page.waitFor("document.querySelector('[data-make-font] [data-font-facts]') !== null", 30000);
  await g.el("[data-make-font] [data-control=family]");
  await page.waitFor("document.querySelector('[role=option]') !== null");
  await page.key("Escape");
  await page.sleep(500);
  await page.key("Escape");
  await page.sleep(900);
  check("Make a font, list open, Esc, Esc: the dialog is closed and the pane responds", !(await g.has("[data-make-font]")) && (await bodyPointer()) === "", await bodyPointer());
  await g.showPage("page0");

  // ---- the Edited count --------------------------------------------------------------------------
  const count = Number(/(\d+) change/.exec(await g.changes())?.[1] ?? 0);
  check("the Edited count grew with the blocks (two pages and nine blocks at least)", count >= 11, await g.changes());

  // A second tile, saved as one text, for the question a saved block asks.
  const later = await g.insert("tile", 330, 8);
  let said = await g.save();
  check("saved", /Saved/.test(said), said);
  const first = join(work, "fixes-1.HMI");
  await g.exportSaved(first);
  let diff = run(join(TOOL, "hmi"), ["ids", file, "--diff", first]);
  check("hmi ids --diff: only additions", diff.ok && /no existing id changed/.test(diff.out) && !/^(removed|CHANGED|renamed)/m.test(diff.out), diff.out);
  let line = await g.compile();
  check("it compiles with 0 errors", /Compile Successful! 0 Errors/.test(line ?? ""), line);
  console.log("     " + line);
  for (const name of ["page0", "page1"]) {
    await g.showPage(name);
    check(`${name}: every block is in step after the save`, (await g.count("[data-layer-block]")) > 0 && (await g.count("[data-layer-block-state]")) === 0, await q("[...document.querySelectorAll('[data-layer-block-state]')].map((n) => n.closest('[data-layer-block]').dataset.layerBlock + ':' + n.dataset.layerBlockState)"));
  }

  // ---- 1c. the same caption on a block that is in the file: asked first ---------------------------
  await g.showPage("page0");
  await g.click(340, 30);
  check("the saved tile is picked", (await g.blockName()) === later, await g.blockName());
  const savedParts = await parts();
  await lookText("caption", "Key");
  said = await g.notice();
  check("a saved tile is not rebuilt unasked: the pane says what the firmware would see", /in the saved file/.test(said) && new RegExp(`${later} would get id \\d+ instead of id \\d+`).test(said) && J(await parts()) === J(savedParts), said);
  await g.shot("fixes-6-asked");
  await g.el("[data-action=notice-action]");
  await page.sleep(500);
  made = await parts();
  check("once agreed: art, text, touch area, in that order, and in step", J(made) === J([`${later}A`, later, `${later}H`]) && (await g.status()) === "ok", [made, await g.status()]);

  // ---- 10. a keyboard page in the theme's colours ---------------------------------------------------
  await g.el("[data-nav=theme]");
  await page.sleep(600);
  check("the theme view offers the keyboard page", (await g.count("[data-theme-keyboard]")) === 1 && (await g.has("[data-action=theme-keyboard]")), await text("[data-theme-keyboards]"));
  await g.el("[data-action=theme-keyboard]");
  await page.sleep(500);
  check("it is restyled in one step", await g.has("[data-keyboard-themed]"), await text("[data-theme-keyboards]"));

  // ---- 10. the flow view's lines can be taken off -----------------------------------------------------
  await g.el("[data-nav=flow]");
  await page.sleep(1200);
  const all = await g.count("[data-flow-link]");
  const reports = await g.count("[data-flow-link][data-link-kind=report]");
  await g.el("[data-legend=report]");
  await page.sleep(400);
  check("a kind of line is taken off the map with its legend entry, and put back", reports > 0 && (await g.count("[data-flow-link]")) === all - reports && (await q("document.querySelector('[data-legend=report]').getAttribute('aria-pressed')")) === "false", [all, reports, await g.count("[data-flow-link]")]);
  await g.el("[data-legend=report]");
  await page.sleep(300);
  check("all lines are back", (await g.count("[data-flow-link]")) === all, await g.count("[data-flow-link]"));
  await g.shot("fixes-7-flow");

  said = await g.save();
  check("saved again", /Saved|saved/.test(said) || said === "", said);
  const second = join(work, "fixes-2.HMI");
  await g.exportSaved(second);
  diff = run(join(TOOL, "hmi"), ["ids", first, "--diff", second]);
  // The one move is the one the user agreed to: the saved tile's text, under its name, to a later id.
  const moved = diff.out.split("\n").filter((l) => /^CHANGED/.test(l));
  check("hmi ids --diff: nothing moved but what was agreed to", moved.every((l) => l.includes(later)), diff.out);
  console.log("     " + diff.out.trim().split("\n").slice(0, 8).join("\n     "));
  line = await g.compile();
  check("it compiles with 0 errors", /Compile Successful! 0 Errors/.test(line ?? ""), line);
  console.log("     " + line);
  const errors = g.errors();
  check("no console errors", errors.length === 0, errors);
} catch (error) {
  state.failed++;
  console.log("FAIL", error.message);
  await g.shot("fixes-failed");
  console.log(page.logs.slice(-8).join("\n"));
} finally {
  await page.close();
}
console.log(state.failed === 0 ? "\nfixes: all good" : `\nfixes: ${state.failed} FAILED`);
process.exit(state.failed ? 1 : 0);
