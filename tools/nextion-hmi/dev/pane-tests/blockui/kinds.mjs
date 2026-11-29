// Every other kind of block the palette offers, placed through the pane, with
// the behaviours the editor writes (long press, repeat while held) and a block
// with pictures of its own: saved and compiled.
//
//   node kinds.mjs ORIGINAL.HMI WORK_DIR [SHOT_DIR]
import { join } from "node:path";
import { gestures, openPane, run, session, TOOL } from "./lib.mjs";

const [file, work, shots] = process.argv.slice(2);
const { state, check } = session(file, shots);
const page = await openPane(file);
const g = gestures(page, shots);

try {
  await g.addPage();
  const first = [];
  first.push(await g.insert("stepper", 4, 4));
  first.push(await g.insert("segmented", 170, 4));
  first.push(await g.insert("meter", 4, 60));
  first.push(await g.insert("field", 170, 52));
  first.push(await g.insert("list", 10, 100));
  first.push(await g.insert("banner", 4, 152));
  first.push(await g.insert("tile", 250, 150));
  check("stepper, one of several, meter, text field, settings row, banner and tile are placed", JSON.stringify(first) === JSON.stringify(["step0", "seg0", "meter0", "field0", "row0", "note0", "tile0"]), first);
  check("no refusal was shown", (await g.notice()) === "", await g.notice());
  await g.click(60, 20);
  await g.tab("touch");
  check("a block made of pieces offers each piece's actions", (await g.count("[data-block-section=touch] [aria-label='Which piece']")) === 1, await g.text("[data-block-section=touch]"));
  await g.shot("kinds-1-pieces");

  await g.addPage();
  const second = [];
  second.push(await g.insert("dialog", 90, 40));
  second.push(await g.insert("button", 4, 4));
  // Long press and repeat while held: written by the editor.
  await g.tab("touch");
  await g.el("[data-field=longPress] [role=switch]");
  check("long press: a timer of its own, and a place for what holding does", (await g.text("[data-field=longPress]")).includes("Timer btn0L") && (await g.has("[data-block-events=btn0L]")), await g.text("[data-field=longPress]"));
  await g.el("[data-field=repeat] [role=switch]");
  check("repeat while held: a second timer", (await g.count("[data-offscreen=btn0R]")) === 1 && (await g.count("[data-offscreen=btn0L]")) === 1, await g.count("[data-offscreen]"));
  await g.shot("kinds-2-behaviours");
  second.push(await g.insert("toggle", 110, 4));
  await g.tab("look");
  await g.el("[data-field=art] [data-choice=own]");
  check("a toggle with pictures of its own", (await g.status()) === "pending" && (await g.q("document.querySelector('[data-field=art] [data-choice=own]').getAttribute('aria-checked')")) === "true", await g.status());
  check("dialog, button and toggle are placed", JSON.stringify(second) === JSON.stringify(["dlg0", "btn0", "sw0"]), second);
  await g.shot("kinds-3-second-page");

  const said = await g.save();
  check("saved, with the new pictures named", /new pictures/.test(said) && said.includes("No existing picture moved"), said);
  const result = join(work, "kinds.HMI");
  await g.exportSaved(result);
  const diff = run(join(TOOL, "hmi"), ["ids", file, "--diff", result]);
  check("hmi ids --diff: only additions", diff.ok && /no existing id changed/.test(diff.out) && !/^(removed|CHANGED|renamed|replaced)/m.test(diff.out), diff.out);
  console.log("     " + diff.out.trim().split("\n").join("\n     "));
  const line = await g.compile();
  check("it compiles with 0 errors and 0 warnings", /Compile Successful! 0 Errors, 0 Warnings/.test(line ?? ""), line);
  console.log("     " + line);
  for (const name of ["page0", "page1"]) {
    await g.showPage(name);
    check(`${name}: after the save every block is in step`, (await g.count("[data-layer-block]")) > 0 && (await g.count("[data-layer-block-state]")) === 0, await g.q("[...document.querySelectorAll('[data-layer-block-state]')].map((n) => n.closest('[data-layer-block]').dataset.layerBlock + ':' + n.dataset.layerBlockState)"));
  }
  await g.shot("kinds-4-saved");
  const errors = g.errors();
  check("no console errors", errors.length === 0, errors);
} catch (error) {
  state.failed++;
  console.log("FAIL", error.message);
  await g.shot("kinds-failed");
  console.log(page.logs.slice(-8).join("\n"));
} finally {
  await page.close();
}
console.log(state.failed === 0 ? "\nkinds: all good" : `\nkinds: ${state.failed} FAILED`);
process.exit(state.failed ? 1 : 0);
