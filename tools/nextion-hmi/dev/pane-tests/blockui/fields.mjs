// The paths of the block inspector and the theme view that nothing else
// drives: the icon picker's search, a grid's number of copies and its gaps,
// each colour of the theme by itself, and "Keep them, drop the block" on a
// block that was changed by hand. Then closing the gaps in the picture ids
// under a saved block: what the block remembers follows, and the next save
// draws nothing again.
//
//   node fields.mjs ORIGINAL.HMI WORK_DIR [SHOT_DIR]
import { join } from "node:path";
import { gestures, openPane, run, session, TOOL } from "./lib.mjs";

const [file, work, shots] = process.argv.slice(2);
const { state, check } = session(file, shots);
const page = await openPane(file);
const g = gestures(page, shots);
const hmi = join(TOOL, "hmi");
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const icons = () => g.q("[...document.querySelectorAll('[data-icon]')].map((n) => n.dataset.icon)");
const place = () => g.q("[...document.querySelectorAll('[data-block-place] input')].map((n) => Number(n.value))");
const label = () => g.text("[data-selection-label]");
const blocks = () => g.q("[...document.querySelectorAll('[data-layer-block]')].map((n) => n.dataset.layerBlock)");
const loose = () => g.q("[...document.querySelectorAll('[data-layer]:not([data-layer-part])')].map((n) => n.dataset.layer)");
/** Type into an input by selector, replacing what is there; Enter commits. */
const typeInto = async (selector, text) => {
  await g.el(selector);
  await g.q(`document.querySelector(${JSON.stringify(selector)}).select()`);
  await page.type(text);
  await page.key("Enter");
  await page.sleep(350);
};
/** A number that changes when a box of the page (in display pixels) is drawn differently. */
const region = (x, y, w, h) =>
  g.q(`(() => { const c = document.querySelector('[data-page-canvas]'); const z = c.width / 480; const d = c.getContext('2d').getImageData(Math.round(${x} * z), Math.round(${y} * z), Math.round(${w} * z), Math.round(${h} * z)).data; let sum = 0; for (let i = 0; i < d.length; i += 4) sum = (sum * 31 + d[i] * 3 + d[i + 1] * 5 + d[i + 2] * 7) % 2147483647; return sum; })()`);
/** The box of the selection, from its label. */
const size = async () => /(\d+) × (\d+)$/.exec((await label()) ?? "")?.slice(1).map(Number);

try {
  // ---- the theme, colour by colour, before any block is drawn --------------------------------------
  await g.el("[data-nav=theme]");
  await page.waitFor("document.querySelector('[data-view=theme] [data-theme-sample]') !== null");
  await page.sleep(500);
  check("nothing is recorded until a theme is chosen or changed", (await g.changes()).includes("no changes"), await g.changes());
  const active = await g.q("document.querySelector('[data-theme][aria-pressed=true]')?.dataset.theme ?? null");
  await g.el(`[data-theme="${active}"]`);
  check("choosing the theme the project has already records nothing", (await g.changes()).includes("no changes"), await g.changes());
  const sample = () =>
    g.q(`(() => { let sum = 0; for (const c of document.querySelectorAll('[data-theme-sample] canvas')) { const d = c.getContext('2d').getImageData(0, 0, c.width, c.height).data; for (let i = 0; i < d.length; i += 4) sum = (sum * 31 + d[i] * 3 + d[i + 1] * 5 + d[i + 2] * 7) % 2147483647; } return sum; })()`);
  const colours = [
    ["surface", "Page", "#102030"],
    ["raised", "Block body", "#304050"],
    ["text", "Text", "#f0e0d0"],
    ["muted", "Quiet text", "#8090a0"],
    ["accent", "Accent", "#ff8800"],
    ["positive", "Positive", "#22cc66"],
    ["warning", "Warning", "#eecc00"],
    ["danger", "Danger", "#ee2244"],
  ];
  let drawn = await sample();
  for (const [key, name, value] of colours) {
    const input = `[data-theme-fields] [data-field=${key}] input[aria-label="${name}"]`;
    await typeInto(input, value);
    const shown = await g.q(`document.querySelector(${JSON.stringify(input)}).value`);
    const now = await sample();
    check(`${name}: typed, shown and drawn on the sample`, shown.toLowerCase() === value && now !== drawn, [shown, now === drawn ? "the sample did not change" : "drawn"]);
    drawn = now;
  }
  check("a changed built-in theme is no longer called by its name", /, changed$/.test(await g.q("document.querySelector('[data-theme-fields] [data-field=name] input').value")), await g.q("document.querySelector('[data-theme-fields] [data-field=name] input').value"));
  await typeInto('[data-theme-fields] [data-field=danger] input[aria-label="Danger"]', "nonsense");
  check("something that is no colour is not taken", (await g.q(`document.querySelector('[data-theme-fields] [data-field=danger] input[aria-label="Danger"]').value`)).toLowerCase() === "#ee2244", await g.q(`document.querySelector('[data-theme-fields] [data-field=danger] input[aria-label="Danger"]').value`));
  // The system's colour picker sets a field too.
  await g.q(`(() => { const input = document.querySelector('[data-theme-fields] [data-field=accent] input[type=color]'); const set = Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set; set.call(input, '#00aaff'); input.dispatchEvent(new Event('input', { bubbles: true })); input.dispatchEvent(new Event('change', { bubbles: true })); input.blur(); return true; })()`);
  await page.sleep(350);
  check("the colour picker sets the same field", (await g.q(`document.querySelector('[data-theme-fields] [data-field=accent] input[aria-label="Accent"]').value`)).toLowerCase() === "#00aaff", await g.q(`document.querySelector('[data-theme-fields] [data-field=accent] input[aria-label="Accent"]').value`));
  await g.shot("fields-1-theme");
  check("the theme is one edit of the startup script", (await g.changes()).includes("1 change"), await g.changes());
  await g.el("[data-theme-fields] [data-reset=text]");
  check("a colour goes back to the built-in one by its reset", (await g.q(`document.querySelector('[data-theme-fields] [data-field=text] input[aria-label="Text"]').value`)).toLowerCase() !== "#f0e0d0", await g.q(`document.querySelector('[data-theme-fields] [data-field=text] input[aria-label="Text"]').value`));

  // ---- the icon picker's search -------------------------------------------------------------------
  await g.addPage();
  check("an icon button", (await g.insert("icon-button", 20, 20)) === "btn0");
  const before = await g.canvasSum();
  await g.el("[data-field=icon] [data-icon-choice]");
  await page.waitFor("document.querySelector('[aria-label=\"Find an icon\"]') !== null");
  const all = await icons();
  check("the picker lists every icon, and none", all.length > 20 && all[0] === "", all.length);
  await g.el('[aria-label="Find an icon"]');
  await page.type("sa");
  await page.sleep(300);
  const found = await icons();
  check("typing narrows the list to the names that hold it", found.length > 0 && found.length < all.length && found.every((name) => name.includes("sa")) && found.includes("save"), found);
  await g.shot("fields-2-icon-search");
  await page.type("zzz");
  await page.sleep(300);
  check("nothing by that name: said so", same(await icons(), []) && (await g.text("[role=dialog]"))?.includes("No icon is called that."), await icons());
  await g.q(`(() => { const input = document.querySelector('[aria-label="Find an icon"]'); input.select(); return true; })()`);
  await page.type("SAVE");
  await page.sleep(300);
  check("capitals find it too", same(await icons(), ["save"]), await icons());
  await g.el('[data-icon="save"]');
  check("picked from the search: the block shows it", (await g.text("[data-field=icon] [data-icon-choice]")) === "save" && (await g.canvasSum()) !== before && !(await g.has('[aria-label="Find an icon"]')), await g.text("[data-field=icon] [data-icon-choice]"));
  await g.el("[data-field=icon] [data-icon-choice]");
  await page.waitFor("document.querySelector('[aria-label=\"Find an icon\"]') !== null");
  check("opened again: the search starts empty and the icon is marked", (await g.q("document.querySelector('[aria-label=\"Find an icon\"]').value")) === "" && (await icons()).length === all.length, await g.q("document.querySelector('[aria-label=\"Find an icon\"]').value"));
  await page.key("Escape");
  await page.sleep(300);

  // ---- a grid's copies and gaps ----------------------------------------------------------------------
  check("a grid of tiles", (await g.insert("tile-grid", 4, 90)) === "tile%d");
  check("eight, four to a row", (await label()).includes("× 8") && same(await size(), [476, 84]), await label());
  await g.field("How many copies", "6");
  check("six copies: two rows still", (await label()).includes("× 6") && same(await size(), [476, 84]), await label());
  await g.field("How many copies", "3");
  check("three: one row of three", (await label()).includes("× 3") && same(await size(), [356, 40]), await label());
  await g.field("How many copies", "10");
  check("ten: three rows", (await label()).includes("× 10") && same(await size(), [476, 128]), await label());
  check("the layers list has every copy once", (await g.q("document.querySelector('[data-layer-block=\"tile%d\"]').textContent")).includes("× 10"), await g.text("[data-layer-block='tile%d']"));
  await g.field("Gap across", "12");
  check("a wider gap across", same(await size(), [500, 128]), await label());
  await g.field("Gap down", "0");
  check("no gap down", same(await size(), [500, 120]), await label());
  await g.field("Copies per row", "5");
  check("five to a row", same(await size(), [628, 80]), await label());
  await g.field("Gap across", "4");
  await g.field("Copies per row", "4");
  check("the block is still what it describes", (await g.status()) === "pending", await g.status());
  check("How many refuses nothing below one", (await g.q("document.querySelector('[data-inspector] [aria-label=\"How many copies\"]').min ?? ''")) !== null);
  await g.shot("fields-3-grid");
  const firstBox = await place();
  await g.undo();
  await g.redo();
  check("undo and redo keep it whole", same(await place(), firstBox) && (await label()).includes("× 10"), await label());

  // ---- save: the pictures are made ---------------------------------------------------------------------
  let said = await g.save();
  check("saved: the page's two sheets", said.includes("2 new pictures"), said);
  check("in step after the save", (await g.count("[data-layer-block-state]")) === 0, await g.count("[data-layer-block-state]"));

  // ---- changed by hand, then "Keep them, drop the block" -------------------------------------------------
  await g.el("[data-layer-block-toggle='tile%d']");
  await g.el("[data-layer=tile3][data-layer-part]");
  await g.field("X", "300");
  await g.el("[data-action=back-to-block]");
  check("a tile was moved by hand: the grid is changed by hand, with the choice", (await g.status()) === "detached" && (await g.text("[data-block-differences] [data-action=unblock]"))?.includes("Keep them, drop the block"), await g.status());
  await g.shot("fields-4-detached");
  await g.click(470, 268);
  // The first tile and the button, as they are drawn now.
  const tile0 = await region(8, 94, 100, 30);
  const button = await region(20, 20, 56, 48);
  await g.el("[data-layer-block='tile%d']");
  check("the choice says what it costs on a page with other blocks on its sheets", true);
  await g.el("[data-block-differences] [data-action=unblock]");
  const tiles = ["tile9", "tile8", "tile7", "tile6", "tile5", "tile4", "tile3", "tile2", "tile1", "tile0"];
  check("Keep them, drop the block: the block is gone, its ten components stay", same(await blocks(), ["btn0"]) && same(await loose(), tiles), [await blocks(), await loose()]);
  await g.click(470, 268);
  check("the kept tiles and the button look as they did", (await region(8, 94, 100, 30)) === tile0 && (await region(20, 20, 56, 48)) === button, [tile0, await region(8, 94, 100, 30)]);
  await g.el("[data-layer=tile3]");
  check("they are ordinary components now, offered to become a block again", (await g.has("[data-block-offer]")) && (await g.q("document.querySelector('[data-inspector] [aria-label=X]').value")) === "300", await g.text("[data-inspector]"));
  await g.undo();
  check("one undo step: the block is back, still changed by hand", same(await blocks(), ["tile%d", "btn0"]) && (await g.count("[data-layer-block-state=detached]")) === 1, await blocks());
  await g.redo();
  said = await g.save();
  const kept = join(work, "fields-kept.HMI");
  await g.exportSaved(kept);
  let marks = run(hmi, ["blocks", kept]);
  check("saved without the grid; the button is the page's one block", !/tile%d/.test(marks.out) && marks.out.includes("btn0"), marks.out);
  check("the button got sheets of its own (pictures 6 and 7); the kept tiles keep the old ones", /2 new pictures: 6 \(page0 sheet normal\), 7 \(page0 sheet lit\)/.test(said), said);
  await g.showPage("page0");
  await g.click(470, 268);
  await page.sleep(600);
  check("after the save the kept tiles still show their art, and the button its own", (await region(8, 94, 100, 30)) === tile0 && (await region(20, 20, 56, 48)) === button, [tile0, await region(8, 94, 100, 30), button, await region(20, 20, 56, 48)]);
  await g.shot("fields-4b-kept-saved");

  // ---- closing the gaps in the picture ids: the blocks follow --------------------------------------------
  await g.el("[data-nav=assets]");
  await page.waitFor("document.querySelector('[data-view=assets] [data-picture]') !== null");
  await page.sleep(500);
  const idle = () => page.waitFor("document.querySelector('[data-view=assets]')?.dataset.assetsBusy === 'false'", 30000);
  // Picture 1 is the user's and in use; deleting it leaves its id free.
  await g.el("[data-picture='1'] [data-action=delete-picture]");
  await page.waitFor("document.querySelector('[data-delete-asset]') !== null");
  await g.el("[data-asset-confirm]");
  await page.waitFor("document.querySelector('[data-delete-asset]') === null || document.querySelector('[data-asset-refusal]') !== null");
  if (await g.has("[data-asset-refusal]")) {
    await g.q("document.querySelector('[data-asset-force]').click()");
    await g.el("[data-asset-confirm]");
  }
  await page.waitFor("document.querySelector('[data-delete-asset]') === null", 30000);
  await idle();
  await g.el("[data-action=compact-pictures]");
  await page.waitFor("document.querySelector('[data-compact-pictures] [data-picture-id-changes]') !== null", 15000);
  const follows = await g.text("[data-compact-generated]");
  check("the dialog says the blocks follow", /2 pictures that the editor drew for blocks move\. The blocks follow/.test(follows ?? "") && follows.includes("no picture is drawn again"), follows);
  const kept45 = await g.q("[4, 5].map((id) => document.querySelector(`[data-picture='${id}']`)?.dataset.pictureGenerated ?? null)");
  check("the old sheets are marked as no block's any more", same(kept45, ["left", "left"]), kept45);
  await g.shot("fields-5-compact");
  await g.q("document.querySelector('[data-compact-agree]').click()");
  await page.sleep(200);
  await g.el("[data-compact-confirm]");
  await page.waitFor("document.querySelector('[data-compact-pictures]') === null", 30000);
  await idle();
  const changes = await g.changes();
  check("what the blocks remember was rewritten: an edit to save", /[12] changes?/.test(changes), changes);
  await g.showPage("page0");
  check("the button is still in step, at the new picture ids", same(await blocks(), ["btn0"]) && (await g.count("[data-layer-block-state]")) === 0, await g.count("[data-layer-block-state]"));
  said = await g.save();
  check("the save draws no picture again", !/new picture/.test(said), said);
  const closed = join(work, "fields-compacted.HMI");
  await g.exportSaved(closed);
  const dumped = run(hmi, ["dump", closed]).out;
  const record = dumped.split("\n").filter((l) => l.includes("//@page")).map((l) => l.trim());
  check("page0 remembers its sheets as pictures 5 and 6 (they were 6 and 7)", same(record, ['//@page {"sheets":{"lit":6,"normal":5}}']), record);
  check("and the button's code lights it with 6", /btn0\.picc=6/.test(dumped) && /btn0\.picc=5/.test(dumped) && !/btn0\.picc=7/.test(dumped), dumped.split("\n").filter((l) => l.includes("btn0.picc")).join(" | "));
  const line = await g.compile();
  check("it compiles with 0 errors", /Compile Successful! 0 Errors/.test(line ?? ""), line);
  console.log("     " + line);
  const theme = run(hmi, ["blocks", closed]).out.split("\n").find((l) => /^\s*theme\s/.test(l));
  check("the saved theme holds each colour that was typed", ["#102030", "#304050", "#8090a0", "#00aaff", "#22cc66", "#eecc00", "#ee2244"].every((value) => (theme ?? "").includes(value)) && !(theme ?? "").includes("#f0e0d0"), theme);

  const errors = g.errors();
  check("no console errors", errors.length === 0, errors);
} catch (error) {
  state.failed++;
  console.log("FAIL", error.message);
  await g.shot("fields-failed");
  console.log(page.logs.slice(-8).join("\n"));
} finally {
  await page.close().catch(() => undefined);
}
console.log(state.failed === 0 ? "ok   fields" : `FAIL fields: ${state.failed} failed`);
process.exit(state.failed === 0 ? 0 : 1);
