// "Make this a toggle": a selected component becomes a block, and a block
// that wraps the user's own pictures is redrawn by the editor in place. The
// components keep their ids and names; the firmware line that then has to
// change is named.
//
//   node convert.mjs ORIGINAL.HMI WORK_DIR [SHOT_DIR]
import { join } from "node:path";
import { gestures, openPane, run, session, TOOL } from "./lib.mjs";

const [file, work, shots] = process.argv.slice(2);
const { state, check } = session(file, shots);
const page = await openPane(file);
const g = gestures(page, shots);
const pick = async (name) => g.el(`[data-layer="${name}"]`);

try {
  // ---- a selected component: the editor says what it looks like ----------------------------
  await pick("r3");
  const offer = await g.text("[data-block-offer]");
  check("r3 selected: it is one of 9 that work like a toggle", offer?.includes("One of 9 that work like a toggle") && offer.includes("r0 … r8"), offer);
  await g.shot("convert-1-offer");
  await g.el("[data-action=adopt-suggestion]");
  check("one click makes r%d a block; nothing else changes", (await g.blockName()) === "r%d" && (await g.changes()).includes("1 change"), [await g.blockName(), await g.changes()]);

  // ---- saying it yourself: "Make it a… Button" ------------------------------------------------
  await g.el("[data-layer-block-toggle='r%d']");
  await pick("edit");
  await g.el("[data-action=make-block]");
  await page.sleep(300);
  check("the menu says that it keeps its id, name, pictures and code", (await g.text("[role=menu]"))?.includes("It keeps its id, its name, its pictures and its code"), await g.text("[role=menu]"));
  await g.shot("convert-2-make-it-a");
  await g.el("[data-make-kind=button]");
  check("edit is a button block now, in step", (await g.blockName()) === "edit" && (await g.status()) === "ok", [await g.blockName(), await g.status()]);
  check("its two looks come from the project's pictures 2 and 3", (await g.text("[data-block-states]")).includes("picture 2") && (await g.text("[data-block-states]")).includes("picture 3"), await g.text("[data-block-states]"));

  // ---- the editor draws them instead, in place -------------------------------------------------
  const hand = await g.canvasSum();
  await g.el("[data-action=draw-block]");
  check("drawn by the editor: waiting for its pictures, the page shows it at once", (await g.status()) === "pending" && (await g.canvasSum()) !== hand, await g.status());
  await g.field("Label", "");
  await g.el("[data-field=icon] [data-icon-choice]");
  await g.el('[data-icon="edit"]');
  await g.el("[data-field=variant] [data-choice=ghost]");
  await g.shot("convert-3-edit-drawn");
  await g.el("[data-layer-block='r%d']");
  await g.el("[data-action=draw-block]");
  await g.field("Label", "FX");
  await g.tab("firmware");
  const pending = await g.text("[data-firmware-pending]");
  check("before the save: the firmware line that will have to change is named", /rack\.cpp:\d+ sends r%d\.picc=%d with 3 or 2/.test(pending ?? ""), pending);
  await g.shot("convert-4-toggles-drawn");

  // ---- save: two sheets added, nothing moved --------------------------------------------------
  const said = await g.save();
  check("saved: two new pictures (the page's sheets), no existing one moved", said.includes("2 new pictures") && said.includes("No existing picture moved"), said);
  const result = join(work, "converted.HMI");
  await g.exportSaved(result);
  const diff = run(join(TOOL, "hmi"), ["ids", file, "--diff", result]);
  check("hmi ids --diff: two pictures added, no id moved, no name changed", diff.ok && /no existing id changed/.test(diff.out) && !/^(removed|CHANGED|renamed|replaced)/m.test(diff.out) && (diff.out.match(/^added/gm) ?? []).length === 2, diff.out);
  console.log("     " + diff.out.trim().split("\n").join("\n     "));
  const ids = run(join(TOOL, "hmi"), ["ids", result]);
  check("edit is still id 3 and r0 still id 11", /\b3\s+edit\b/.test(ids.out) && /\b11\s+r0\b/.test(ids.out), ids.out.split("\n").slice(0, 16).join("\n"));
  await g.el("[data-layer-block='r%d']");
  await g.tab("firmware");
  const problem = await g.text("[data-firmware-problem]");
  check("after the save: exactly which line, and which numbers", /rack\.cpp:\d+ sends r%d\.picc=%d with 3 or 2; this block is lit with 5 and dark with 4/.test(problem ?? ""), problem);
  await g.shot("convert-5-firmware-problem");
  const line = await g.compile();
  check("it compiles with 0 errors", /Compile Successful! 0 Errors/.test(line ?? ""), line);
  console.log("     " + line);
  await g.shot("convert-6-compiled");
  const errors = g.errors();
  check("no console errors", errors.length === 0, errors);
} catch (error) {
  state.failed++;
  console.log("FAIL", error.message);
  await g.shot("convert-failed");
  console.log(page.logs.slice(-8).join("\n"));
} finally {
  await page.close();
}
console.log(state.failed === 0 ? "\nconvert: all good" : `\nconvert: ${state.failed} FAILED`);
process.exit(state.failed ? 1 : 0);
