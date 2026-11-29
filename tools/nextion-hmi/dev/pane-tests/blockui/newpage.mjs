// A page built in the pane from blocks only: a status header, toolbar buttons,
// a 4 x 2 grid of tiles that blink, a row of toggles and a button that goes
// to another page. Saved, compiled, compared with the official editor's own
// rendering; then the theme is changed, a part is changed by hand and put
// right again, and all of it is undone.
//
//   node newpage.mjs ORIGINAL.HMI WORK_DIR [SHOT_DIR]
import { join } from "node:path";
import { gestures, here, openPane, run, session, TOOL } from "./lib.mjs";

const [file, work, shots] = process.argv.slice(2);
const { state, check } = session(file, shots);
const page = await openPane(file);
const g = gestures(page, shots);
const hmi = join(TOOL, "hmi");

try {
  // ---- build ------------------------------------------------------------------------------
  await g.addPage();
  check("a page with nothing on it teaches what a block is", (await g.text("[data-blocks-teach]"))?.includes("A block is a finished control"), await g.text("[data-page-blocks]"));
  await g.el("[data-action=insert]");
  check("the insert palette shows the blocks as they will look", (await g.count("[data-insert-block] canvas")) >= 14 && (await g.text("[data-blocks-intro]")).includes("Finished controls"), await g.count("[data-insert-block] canvas"));
  await g.shot("new-1-palette");
  await page.key("Escape");
  await page.sleep(300);

  const names = [];
  names.push(await g.insert("header", 10, 0));
  names.push(await g.insert("icon-button", 4, 46));
  names.push(await g.insert("icon-button", 62, 46));
  names.push(await g.insert("icon-button", 120, 46));
  names.push(await g.insert("tile-grid", 4, 100));
  names.push(await g.insert("toggle-row", 4, 196));
  names.push(await g.insert("button", 384, 198));
  check("seven blocks placed, each named by the editor", JSON.stringify(names) === JSON.stringify(["head0", "btn0", "btn1", "btn2", "tile%d", "sw%d", "btn3"]), names);
  check("a new block waits for its pictures", (await g.status()) === "pending", await g.status());
  check("the layers list has the blocks, not their parts", (await g.count("[data-layer-block]")) === 7 && (await g.count("[data-layer]")) === 0, [await g.count("[data-layer-block]"), await g.count("[data-layer]")]);

  // The toolbar buttons get icons, the last button a label typed on the canvas.
  const icons = ["edit", "copy", "save"];
  for (let i = 0; i < 3; i++) {
    await g.click(20 + 58 * i, 60);
    await g.el("[data-field=icon] [data-icon-choice]");
    await g.el(`[data-icon="${icons[i]}"]`);
  }
  await g.dblclick(430, 220);
  check("a double click on a block opens its label for typing", await g.has("[data-text-editor] textarea"));
  await page.type("Main");
  await page.key("Enter");
  await page.sleep(300);
  await g.click(430, 220);
  check("the label typed on the canvas is the block's label", (await g.q("document.querySelector('[data-field=label] input, [data-field=label] textarea')?.value")) === "Main", await g.q("document.querySelector('[data-field=label] input, [data-field=label] textarea')?.value"));

  // ---- the button goes to another page: an action on its release -------------------------------
  await g.tab("touch");
  const released = "[data-block-inspector] [data-event-section=codesup]";
  await g.el(`${released} [data-action=add-action]`);
  await page.waitFor("document.querySelector('[data-add-action-menu]') !== null");
  await page.sleep(400);
  await g.el("[data-add-action=page]");
  await page.waitFor(`document.querySelector(${JSON.stringify(released + " [data-action-editor]")}) !== null`);
  await page.sleep(500);
  await g.el(`${released} [data-action-editor] [aria-label=Page]`);
  await page.waitFor("document.querySelector('[role=option]') !== null");
  await page.sleep(300);
  const option = await page.rect("[...document.querySelectorAll('[role=option]')].find((n) => n.textContent.trim().startsWith('performance2'))");
  await page.click(option.x + option.w / 2, option.y + option.h / 2);
  await page.sleep(300);
  await g.el(`${released} [aria-label=Done]`);
  const rows = await g.q(`[...document.querySelectorAll(${JSON.stringify(released + " [data-action-row]")})].map((n) => n.textContent.trim())`);
  check("the button's release reads: its own picture, then go to the page", rows.some((row) => row.startsWith("Go to page performance2")) && rows.some((row) => row.includes("written by the block")), rows);
  await g.shot("new-2-button-touch");

  // ---- the tiles blink --------------------------------------------------------------------------
  await g.click(60, 120);
  check("a click on a tile selects the whole grid", (await g.blockName()) === "tile%d" && (await g.text("[data-selection-label]")).includes("× 8"), await g.text("[data-selection-label]"));
  await g.tab("touch");
  await g.el("[data-field=blink] [role=switch]");
  check("blink: the page gets its timer, the grid its bits", (await g.text("[data-field=blink]")).includes("blink.val") && (await g.count("[data-offscreen=blink_timer]")) === 1, await g.text("[data-field=blink]"));
  await g.tab("firmware");
  const fw = await g.text("[data-block-section=firmware]");
  check("For the firmware: the texts and the blink, as one line each", fw.includes('tile%d.txt="%s"') && fw.includes("blink.val=%d") && fw.includes("bits 0 to 7"), fw);
  await g.shot("new-3-grid-firmware");
  await g.tab("look");
  check("the grid says how its copies are named and reached", (await g.text("[data-block-pattern]")).includes("tile0") && (await g.text("[data-block-pattern]")).includes("tile7"), await g.text("[data-block-pattern]"));

  // Moved as one thing: drag one tile, the grid follows.
  const place = () => g.q("[...document.querySelectorAll('[data-block-place] input')].map((n) => Number(n.value))");
  const was = await place();
  await g.drag(60, 120, 60, 114);
  const now = await place();
  check("dragging a tile moves the grid (and nothing else)", now[0] === was[0] && now[1] === was[1] - 6 && now[2] === was[2], [was, now]);
  await g.undo();
  check("and that drag is one undo step", JSON.stringify(await place()) === JSON.stringify(was), await place());
  // A grid lays itself out: five per row.
  await g.field("Copies per row", "5");
  check("five per row: the grid lays itself out again", (await g.text("[data-selection-label]")).includes("× 8"), await g.text("[data-selection-label]"));
  await g.undo();

  // ---- a block is one thing: copied, sized and deleted as one ------------------------------------
  await g.click(140, 60);
  await page.key("d", 4, "KeyD");
  await page.sleep(400);
  check("⌘D copies a block as a block, under a name of its own", (await g.blockName()) === "btn4" && (await g.count("[data-layer-block]")) === 8, await g.blockName());
  const sized = await place();
  const handle = await page.rect("document.querySelector('[data-handle=se]')");
  await page.drag(handle.x + handle.w / 2, handle.y + handle.h / 2, handle.x + handle.w / 2 + 24, handle.y + handle.h / 2 + 12);
  await page.sleep(300);
  const resized = await place();
  check("dragging a handle sizes the block", resized[2] > sized[2] && resized[3] > sized[3] && (await g.status()) === "pending", [sized, resized]);
  await page.key("Backspace");
  await page.sleep(400);
  check("⌫ deletes the block with its components", (await g.count("[data-layer-block]")) === 7 && !(await g.has("[data-layer-block=btn4]")), await g.count("[data-layer-block]"));
  // A live label of a grid is typed once for all copies.
  await g.dblclick(60, 120);
  await page.type("Patch");
  await page.key("Enter");
  await page.sleep(300);
  await g.click(60, 120);
  check("a text typed on one tile is the label of the grid", (await g.q("document.querySelector('[data-field=label] input, [data-field=label] textarea')?.value")) === "Patch" && (await g.status()) === "pending", await g.status());
  await g.undo();

  // ---- states, as they will look ------------------------------------------------------------------
  await g.click(470, 268);
  await page.sleep(400);
  const normal = await g.canvasSum();
  await g.el("[data-action=show-lit]");
  const lit = await g.canvasSum();
  await g.shot("new-4-lit");
  await g.el("[data-action=show-display]");
  const display = await g.canvasSum();
  check("Lit shows every block in its other state", lit !== normal);
  check("As on the display shows the display's colours", display !== lit);
  await g.shot("new-5-display");
  await g.el("[data-action=show-lit]");
  await g.el("[data-action=show-display]");
  check("and both go back", (await g.canvasSum()) === normal);
  await g.shot("new-6-built");

  // ---- save, compile ---------------------------------------------------------------------------------
  const said = await g.save();
  check("saved: two new pictures, no existing one moved", said.includes("2 new pictures") && said.includes("No existing picture moved"), said);
  const built = join(work, "newpage.HMI");
  await g.exportSaved(built);
  let diff = run(hmi, ["ids", file, "--diff", built]);
  check("hmi ids --diff: a page and two pictures added, nothing else", diff.ok && /no existing id changed/.test(diff.out) && !/^(removed|CHANGED|renamed|replaced)/m.test(diff.out) && (diff.out.match(/^added/gm) ?? []).length === 3, diff.out);
  console.log("     " + diff.out.trim().split("\n").join("\n     "));
  await g.showPage("page0");
  check("after the save every block is in step", (await g.count("[data-layer-block]")) === 7 && (await g.count("[data-layer-block-state]")) === 0, await g.count("[data-layer-block-state]"));
  let line = await g.compile();
  check("it compiles with 0 errors and 0 warnings", /Compile Successful! 0 Errors, 0 Warnings/.test(line ?? ""), line);
  console.log("     " + line);
  await g.showPage("page0");
  await g.click(470, 268);
  await g.el("[data-action=show-display]");
  await page.sleep(300);
  await g.canvasPng(join(work, "canvas.png"));
  await g.el("[data-action=show-display]");
  await g.shot("new-7-compiled");

  // ---- another theme: everything is drawn again, under the same ids ------------------------------------
  const stage = await g.canvasSum();
  await g.el("[data-nav=theme]");
  await page.sleep(500);
  await g.shot("new-8-theme");
  // Another theme than the project has now (the real project may have chosen one already).
  const other = (await g.q("document.querySelector('[data-theme=Daylight]').getAttribute('aria-pressed')")) === "true" ? "Valve" : "Daylight";
  await g.el(`[data-theme=${other}]`);
  await page.sleep(500);
  check("the theme view shows the real page in the new theme", (await g.count("[data-theme-page=page0]")) === 1 && (await g.text("[data-theme-count]")).includes("7 blocks on 1 page"), await g.text("[data-theme-count]"));
  await g.shot("new-9-theme-other");
  await g.undo();
  check("a theme change is one undo step", (await g.changes()).includes("no changes"), await g.changes());
  await g.redo();
  await g.showPage("page0");
  await g.click(470, 268);
  const valve = await g.canvasSum();
  check("the page is drawn again in the new theme", valve !== stage);
  check("and its blocks are still in step (not changed by hand)", (await g.count("[data-layer-block-state=detached]")) === 0, await g.count("[data-layer-block-state=detached]"));
  await g.shot("new-10-page-other");
  const themed = await g.save();
  check("saved: the pictures are replaced where they are, none is added", !themed.includes("new picture"), themed);
  const again = join(work, "newpage-themed.HMI");
  await g.exportSaved(again);
  diff = run(hmi, ["ids", built, "--diff", again]);
  check("hmi ids --diff: no id changed, the two sheets replaced in place", diff.ok && /no existing id changed|no page, component or picture was added, removed or moved/.test(diff.out) && !/^(added|removed|CHANGED|renamed)/m.test(diff.out), diff.out);
  console.log("     " + diff.out.trim().split("\n").join("\n     "));
  line = await g.compile();
  check("it compiles with 0 errors and 0 warnings in the new theme", /Compile Successful! 0 Errors, 0 Warnings/.test(line ?? ""), line);

  // ---- a part changed by hand: detached, in words; regenerate puts it right -----------------------------
  await g.showPage("page0");
  await g.el("[data-layer-block-toggle='tile%d']");
  await g.el("[data-layer=tile3][data-layer-part]");
  check("a part is reachable: its own properties, and the way back", (await g.text("[data-part-banner]"))?.includes("tile3") && (await g.text("[data-part-banner]")).includes("Back to the tile"), await g.text("[data-part-banner]"));
  await g.field("X", "300");
  await g.shot("new-11-part-moved");
  await g.el("[data-action=back-to-block]");
  check("the block is shown as changed by hand", (await g.status()) === "detached", await g.status());
  const words = await g.text("[data-block-differences]");
  check("with what differs, in words", /tile3\.x is 300, the block puts it at \d+/.test(words ?? ""), words);
  check("the layers list marks it", (await g.count("[data-layer-block='tile%d'] [data-layer-block-state=detached]")) === 1);
  await g.shot("new-12-detached");
  await g.el("[data-action=regenerate-block]");
  check("Regenerate puts it back", (await g.status()) === "ok" && !(await g.has("[data-block-differences]")), await g.status());
  await g.undo();
  check("undo: changed by hand again", (await g.status()) === "detached", await g.status());
  await g.undo();
  check("undo again: in step, nothing to save", (await g.changes()).includes("no changes"), await g.changes());
  await g.shot("new-13-undone");

  const errors = g.errors();
  check("no console errors", errors.length === 0, errors);
  await page.close();

  // ---- the official editor's own rendering of the page, beside the canvas ---------------------------
  const rendered = run("python3", [join(here, "editor_page.py"), built, "page0", join(work, "editor-page0.png")], 300000);
  check("Nextion Editor opens the saved file and draws the page", rendered.ok, rendered.out);
  if (rendered.ok) {
    const compared = run("python3", [join(here, "compare_png.py"), join(work, "canvas.png"), join(work, "editor-page0.png"), join(work, "diff-page0.png")]);
    console.log("     the canvas (as on the display) against the editor's rendering:\n     " + compared.out.trim().split("\n").join("\n     "));
    const far = Number(/(\d+) further apart/.exec(compared.out)?.[1] ?? NaN);
    check("no pixel of the canvas is more than one display colour step from the editor's", far === 0, compared.out);
  }
} catch (error) {
  state.failed++;
  console.log("FAIL", error.message);
  await g.shot("new-failed");
  console.log(page.logs.slice(-8).join("\n"));
} finally {
  await page.close();
}
console.log(state.failed === 0 ? "\nnew page: all good" : `\nnew page: ${state.failed} FAILED`);
process.exit(state.failed ? 1 : 0);
