// The real project's main page becomes blocks, through the pane: "Find blocks
// on this page", accept, save. Nothing may move, and the compiled file must
// be the original's.
//
//   node adopt.mjs ORIGINAL.HMI WORK_DIR [SHOT_DIR]
import { createHash } from "node:crypto";
import { readFileSync } from "node:fs";
import { join } from "node:path";
import { gestures, openPane, run, session, TOOL } from "./lib.mjs";

const [file, work, shots] = process.argv.slice(2);
const { state, check } = session(file, shots);
const page = await openPane(file);
const g = gestures(page, shots);
const sha = (path) => createHash("sha1").update(readFileSync(path)).digest("hex");

try {
  // ---- the page says what it found ------------------------------------------------------
  check("the page's card offers to find blocks", (await g.text("[data-blocks-findable]"))?.includes("already work like 13 blocks"), await g.text("[data-blocks-findable]"));
  await g.shot("adopt-1-page");
  await g.el("[data-action=find-blocks]");
  await page.sleep(500);
  const found = await g.q("[...document.querySelectorAll('[data-suggestion]')].map((n) => n.dataset.suggestion + ':' + n.dataset.kind)");
  const want = ["edit:button", "copy:button", "paste:button", "bankUp:button", "bankDown:button", "pageLeft:button", "pageRight:button", "r%d:toggle", "loop%d:tile", "pInf%d:tile"];
  check("it finds the buttons, the r%d toggles, the loop%d and pInf%d tiles", want.every((entry) => found.includes(entry)), found);
  check("the toggles are nine, the tiles eight and three", (await g.text("[data-suggestion='r%d']")).includes("× 9") && (await g.text("[data-suggestion='loop%d']")).includes("× 8") && (await g.text("[data-suggestion='pInf%d']")).includes("× 3"));
  check("and the blink code, recognised as what the editor would write", (await g.text("[data-suggestion-blink]"))?.includes("line for line"), await g.text("[data-suggestion-blink]"));
  check("it says that accepting changes nothing", (await g.text("[data-find-blocks]")).includes("Accepting changes nothing on the page"));
  check("each has a picture of itself, normal and lit", (await g.count("[data-suggestion] canvas")) === found.length * 2, await g.count("[data-suggestion] canvas"));
  await g.shot("adopt-2-found");

  // ---- accept ---------------------------------------------------------------------------
  await g.el("[data-action=accept-blocks]");
  check("accepted: it says how many and that nothing changed", (await g.text("[data-find-done]"))?.includes(`${found.length} blocks recorded, and the page's blink`) && (await g.text("[data-find-done]")).includes("Nothing on the page changed"), await g.text("[data-find-done]"));
  check("to save: one change per block that was recorded", (await g.changes()).includes(`${found.length} changes`), await g.changes());
  await g.shot("adopt-3-accepted");
  await g.el("[data-find-done] button");
  check("the layers list groups them", (await g.count("[data-layer-block]")) === found.length, await g.count("[data-layer-block]"));
  check("the page's card: all in step, with the blink", (await g.text("[data-blocks-summary]"))?.includes("All in step") && (await g.text("[data-page-blink]"))?.includes("blink_timer"), await g.text("[data-page-blocks]"));

  // ---- a toggle, in the firmware's terms --------------------------------------------------
  await g.click(306, 135); // r2
  check("a click on a toggle selects the block", (await g.blockName()) === "r%d" && (await g.status()) === "ok", [await g.blockName(), await g.status()]);
  await g.tab("firmware");
  const fw = await g.text("[data-block-section=firmware]");
  check("For the firmware: touch ids with the firmware's names", (await g.text("[data-firmware-touch='14']"))?.includes("r3") && (await g.text("[data-firmware-touch='14']")).includes("L3"), await g.text("[data-firmware-touch='14']"));
  check("and what lights it, with where the firmware does that", fw.includes("r%d.picc=3") && fw.includes("r%d.picc=2") && /rack\.cpp:\d+/.test(fw), fw);
  await g.shot("adopt-4-toggle-firmware");
  await g.tab("look");
  check("its two looks are shown from the project's own pictures", (await g.count("[data-block-states] canvas")) === 2 && (await g.text("[data-block-states]")).includes("picture 3"));
  check("before the editor draws it, the firmware line that would change is named", /rack\.cpp:\d+ sends r%d\.picc=%d/.test(await g.text("[data-block-redraw]")), await g.text("[data-block-redraw]"));
  await g.shot("adopt-5-toggle-look");
  // Lit on the canvas: the block shows its other picture.
  const before = await g.canvasSum();
  await g.el("[data-block-states] [data-state=lit]");
  const lit = await g.canvasSum();
  check("clicking its lit state shows it lit on the page", before !== lit);
  await g.shot("adopt-6-lit");
  await g.el("[data-block-states] [data-state=normal]");

  // ---- undo, redo ---------------------------------------------------------------------------
  await g.undo();
  check("one undo takes all the blocks back", (await g.count("[data-layer-block]")) === 0 && (await g.changes()).includes("no changes"), await g.changes());
  await g.redo();
  check("redo brings them back", (await g.count("[data-layer-block]")) === found.length);

  // ---- save -----------------------------------------------------------------------------------
  const said = await g.save();
  check("saved, with nothing to say", said === "" && (await g.changes()).includes("no changes"), said);
  const result = join(work, "adopted.HMI");
  await g.exportSaved(result);
  const diff = run(join(TOOL, "hmi"), ["ids", file, "--diff", result]);
  check("hmi ids --diff: nothing added, removed, moved or renamed", diff.ok && /no page, component or picture was added, removed or moved/.test(diff.out) && !/^(added|removed|CHANGED|renamed|replaced)/m.test(diff.out), diff.out);
  console.log("     " + diff.out.trim().split("\n").join("\n     "));
  check("after the save the blocks are still there and in step", (await g.count("[data-layer-block]")) === found.length && (await g.count("[data-layer-block-state]")) === 0);

  // Saving twice changes nothing.
  const first = await g.q(`(async () => { const f = await window.__paneHandle.getFile(); const h = await crypto.subtle.digest("SHA-1", await f.arrayBuffer()); return [...new Uint8Array(h)].map((b) => b.toString(16).padStart(2, "0")).join(""); })()`);
  await page.key("s", 4, "KeyS");
  await page.sleep(1200);
  const second = await g.q(`(async () => { const f = await window.__paneHandle.getFile(); const h = await crypto.subtle.digest("SHA-1", await f.arrayBuffer()); return [...new Uint8Array(h)].map((b) => b.toString(16).padStart(2, "0")).join(""); })()`);
  check("saving again changes nothing", first === second && (await g.changes()).includes("no changes"));

  // ---- the compiler --------------------------------------------------------------------------
  const line = await g.compile();
  check("it compiles with 0 errors", /Compile Successful! 0 Errors/.test(line ?? ""), line);
  console.log("     " + line);
  await g.shot("adopt-7-compiled");
  const a = run(join(TOOL, "nextion-compile"), [file, join(work, "original.tft")]);
  const b = run(join(TOOL, "nextion-compile"), [result, join(work, "adopted.tft")]);
  check("both compile on the command line", a.ok && b.ok, a.out + b.out);
  if (a.ok && b.ok) {
    check("the .tft is the original's, byte for byte", sha(join(work, "original.tft")) === sha(join(work, "adopted.tft")), [sha(join(work, "original.tft")), sha(join(work, "adopted.tft"))]);
  }
  const errors = g.errors();
  check("no console errors", errors.length === 0, errors);
} catch (error) {
  state.failed++;
  console.log("FAIL", error.message);
  await g.shot("adopt-failed");
  console.log(page.logs.slice(-8).join("\n"));
} finally {
  await page.close();
}
console.log(state.failed === 0 ? "\nadopt: all good" : `\nadopt: ${state.failed} FAILED`);
process.exit(state.failed ? 1 : 0);
