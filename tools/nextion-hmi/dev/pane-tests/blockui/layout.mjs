// Pages kept alike: the three performance pages of the real project hold 29
// components at the same ids. Recording that changes nothing; an edit of a
// shared component on one page goes to the others; what drifted apart
// elsewhere is listed and can be made alike again.
//
//   node layout.mjs ORIGINAL.HMI WORK_DIR [SHOT_DIR]
import { rmSync } from "node:fs";
import { join } from "node:path";
import { gestures, openPane, run, session, TOOL } from "./lib.mjs";

const [file, work, shots] = process.argv.slice(2);
const { state, check } = session(file, shots);
const hmi = join(TOOL, "hmi");
let page = await openPane(file);
let g = gestures(page, shots);

try {
  await g.el("[data-nav=layouts]");
  const offer = await g.text("[data-layout-suggestion]");
  check("it sees that main, performance and performance2 hold 29 components alike", offer?.includes("main, performance and performance2") && offer.includes("29 components"), offer);
  check("and says that recording it changes nothing on the pages", offer.includes("Nothing on the pages changes"));
  await g.shot("layout-1-suggested");
  await g.el("[data-action=keep-alike]");
  check("kept alike: 29 components, all alike", (await g.text("[data-layout-state=ok]"))?.includes("29 components alike"), await g.text("[data-layout]"));
  check("what may differ per page is shown (the texts of the tiles)", (await g.text("[data-layout-slot=loop0]")).includes("each page's own") && (await g.text("[data-layout-slot=loop0]")).includes("txt"), await g.text("[data-layout-slot=loop0]"));
  check("one change: a line in the startup script", (await g.changes()).includes("1 change"), await g.changes());
  await g.shot("layout-2-kept");

  // An edit of a shared component on one page goes to the others, in the same step.
  await g.showPage("main");
  check("the page says which pages it is kept alike with", (await g.text("[data-page-layout]"))?.includes("performance and performance2"), await g.text("[data-page-layout]"));
  await g.el('[data-layer="copy"]');
  const wasY = await g.q("document.querySelector('[data-inspector] [aria-label=Y]').value");
  await g.field("Y", "3");
  await g.showPage("performance2");
  await g.el('[data-layer="copy"]');
  check("moving copy on main moved it on performance2 too", (await g.q("document.querySelector('[data-inspector] [aria-label=Y]').value")) === "3", await g.q("document.querySelector('[data-inspector] [aria-label=Y]').value"));
  await g.el("[data-nav=layouts]");
  check("and the pages are still alike", await g.has("[data-layout-state=ok]"));
  await g.undo();
  await g.showPage("performance2");
  await g.el('[data-layer="copy"]');
  check("one undo takes it back on every page", (await g.q("document.querySelector('[data-inspector] [aria-label=Y]').value")) === wasY, await g.q("document.querySelector('[data-inspector] [aria-label=Y]').value"));

  const said = await g.save();
  check("saved", said === "" || !said.includes("Not saved"), said);
  const kept = join(work, "layout.HMI");
  await g.exportSaved(kept);
  const diff = run(hmi, ["ids", file, "--diff", kept]);
  check("hmi ids --diff: nothing added, removed or moved", diff.ok && /no page, component or picture was added, removed or moved/.test(diff.out), diff.out);
  await page.close();

  // ---- changed elsewhere (as Nextion Editor would): the view says what differs -----------------
  const drifted = join(work, "layout-drifted.HMI");
  rmSync(drifted, { force: true });
  const set = run(hmi, ["set", kept, "-o", drifted, "performance.copy.x=77"]);
  check("(a copy of the file with performance.copy moved outside the pane)", set.ok, set.out);
  page = await openPane(drifted);
  g = gestures(page, shots);
  await g.el("[data-nav=layouts]");
  check("it says that 1 of 29 differs", (await g.text("[data-layout-state=differs]"))?.includes("1 of 29 differ"), await g.text("[data-layout]"));
  const slot = await g.text("[data-layout-slot=copy]");
  check("and what: performance.copy differs from main.copy in x", slot.includes("performance.copy differs from main.copy in x"), slot);
  await g.shot("layout-3-differs");
  await g.el("[data-action=sync-layout]");
  check("Make alike, taken from main: all alike again", await g.has("[data-layout-state=ok]"), await g.text("[data-layout]"));
  await g.undo();
  check("and that is one undo step", await g.has("[data-layout-state=differs]"));
  const errors = g.errors();
  check("no console errors", errors.length === 0, errors);
} catch (error) {
  state.failed++;
  console.log("FAIL", error.message);
  await g.shot("layout-failed");
  console.log(page.logs.slice(-8).join("\n"));
} finally {
  await page.close();
}
console.log(state.failed === 0 ? "\nlayout: all good" : `\nlayout: ${state.failed} FAILED`);
process.exit(state.failed ? 1 : 0);
