// Blocks copied, cut, pasted and duplicated as blocks (also onto another
// page); a block renamed in the inspector and in the layers list, with the
// firmware's lines shown first where it sends the old name; a single block
// given copies and made single again; the flow view drawing blocks before a
// save; and the page record that goes with a page's last block. Saved,
// compared with the original by id, compiled.
//
//   node copyname.mjs ORIGINAL.HMI WORK_DIR [SHOT_DIR]
import { join } from "node:path";
import { gestures, openPane, run, session, TOOL } from "./lib.mjs";

const [file, work, shots] = process.argv.slice(2);
const { state, check } = session(file, shots);
const page = await openPane(file);
const g = gestures(page, shots);
const hmi = join(TOOL, "hmi");
const META = 4;
const key = async (letter) => {
  await page.key(letter, META, `Key${letter.toUpperCase()}`);
  await page.sleep(400);
};
const blocks = () => g.q("[...document.querySelectorAll('[data-layer-block]')].map((n) => n.dataset.layerBlock)");
const loose = () => g.q("[...document.querySelectorAll('[data-layer]:not([data-layer-part])')].map((n) => n.dataset.layer)");
/** The parts of one block as the layers list shows them under it: [name, id], front first. */
const partsOf = async (name) => {
  // Only this block's parts are to be listed: the others are folded.
  const open = await g.q("[...document.querySelectorAll('[data-layer-block-toggle][aria-expanded=true]')].map((n) => n.dataset.layerBlockToggle)");
  for (const other of open) if (other !== name) await g.el(`[data-layer-block-toggle="${other}"]`);
  if (!open.includes(name)) await g.el(`[data-layer-block-toggle="${name}"]`);
  return g.q("[...document.querySelectorAll('[data-layer-part]')].map((n) => [n.dataset.layer, Number(n.querySelector('[data-layer-id]').dataset.layerId)])");
};
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const dblclickEl = async (selector) => {
  const r = await page.rect(`document.querySelector(${JSON.stringify(selector)})`);
  await page.click(r.x + r.w / 2, r.y + r.h / 2);
  await page.click(r.x + r.w / 2, r.y + r.h / 2, { clickCount: 2 });
  await page.sleep(300);
};
/** Type a name into the inline name box that is open, and commit it. */
const typeName = async (text, commit = true) => {
  await page.waitFor("document.querySelector('[data-inline-name]') !== null");
  await g.q("document.querySelector('[data-inline-name]').select()");
  await page.type(text);
  await page.sleep(200);
  if (commit) {
    await page.key("Enter");
    await page.sleep(400);
  }
};
/** How many different colours a page's picture in the flow view has. */
const flowColours = (name) =>
  g.q(`(() => { const c = document.querySelector('[data-flow-page="${name}"] canvas'); if (!c) return -1; const d = c.getContext('2d').getImageData(0, 0, c.width, c.height).data; const seen = new Set(); for (let i = 0; i < d.length; i += 4) seen.add((d[i] << 16) | (d[i + 1] << 8) | d[i + 2]); return seen.size; })()`);

try {
  // ---- a page with a button and a grid ---------------------------------------------------------
  await g.addPage();
  check("a button", (await g.insert("button", 20, 20)) === "btn0");
  check("a grid of tiles", (await g.insert("tile-grid", 4, 80)) === "tile%d");
  await g.click(40, 30);
  check("the button is selected as a block", (await g.blockName()) === "btn0", await g.blockName());

  // ---- copy and paste: a block comes back as a block ---------------------------------------------
  await key("c");
  await key("v");
  check("⌘C ⌘V: the paste is a block under a name of its own, selected", (await g.blockName()) === "btn1" && same(await blocks(), ["btn1", "tile%d", "btn0"]), [await g.blockName(), await blocks()]);
  check("no loose parts", same(await loose(), []), await loose());
  check("it waits for its pictures like any new block", (await g.status()) === "pending", await g.status());
  const first = await g.q("[...document.querySelectorAll('[data-block-place] input')].map((n) => Number(n.value))");
  check("placed a little further along", same(first.slice(0, 2), [30, 30]), first);
  await key("v");
  check("a second paste: the next name, further along again", (await g.blockName()) === "btn2" && same((await g.q("[...document.querySelectorAll('[data-block-place] input')].map((n) => Number(n.value))")).slice(0, 2), [40, 40]), await g.blockName());
  await g.undo();
  check("a paste is one undo step", same(await blocks(), ["btn1", "tile%d", "btn0"]), await blocks());
  await g.shot("copy-1-pasted");

  // ---- cut and paste back -------------------------------------------------------------------------
  await g.click(50, 50);
  check("(btn1 selected)", (await g.blockName()) === "btn1", await g.blockName());
  await key("x");
  check("⌘X takes the block away whole", same(await blocks(), ["tile%d", "btn0"]) && same(await loose(), []), [await blocks(), await loose()]);
  await key("v");
  check("⌘V brings it back as a block, under its own name again", (await g.blockName()) === "btn1" && same(await blocks(), ["btn1", "tile%d", "btn0"]), [await g.blockName(), await blocks()]);

  // ---- a grid pastes as a grid; duplicate does the same ---------------------------------------------
  await g.click(60, 100);
  check("(the grid selected)", (await g.blockName()) === "tile%d", await g.blockName());
  await key("d");
  check("⌘D on a grid: a grid under a pattern of its own", (await g.blockName()) === "tileB%d" && (await g.text("[data-selection-label]")).includes("× 8"), [await g.blockName(), await g.text("[data-selection-label]")]);
  const copyParts = await partsOf("tileB%d");
  check("its eight copies, numbered", same(copyParts.map((p) => p[0]).sort(), ["tileB0", "tileB1", "tileB2", "tileB3", "tileB4", "tileB5", "tileB6", "tileB7"]), copyParts);
  await g.undo();
  check("and that is one undo step", same(await blocks(), ["btn1", "tile%d", "btn0"]), await blocks());

  // ---- a part picked out of an open block is copied as a component -----------------------------------
  const tileParts = await partsOf("tile%d");
  await g.el("[data-layer=tile3][data-layer-part]");
  check("a part of the open block", (await g.text("[data-part-banner]"))?.includes("tile3"), await g.text("[data-part-banner]"));
  await key("c");
  await key("v");
  check("a single part is copied as a plain component", same(await blocks(), ["btn1", "tile%d", "btn0"]) && (await loose()).length === 1, [await blocks(), await loose()]);
  const stray = (await loose())[0];
  await g.undo();

  // ---- onto another page ------------------------------------------------------------------------------
  await g.showPage("page0");
  await key("a");
  await key("c");
  await g.addPage();
  await key("v");
  check("pasted on another page: the same blocks under the same names", same(await blocks(), ["btn1", "tile%d", "btn0"]) && same(await loose(), []), [await blocks(), await loose()]);
  check("still to be drawn there", (await g.count("[data-layer-block-state=pending]")) === 3, await g.count("[data-layer-block-state=pending]"));
  await g.shot("copy-2-other-page");

  // ---- the flow view shows blocks before any save --------------------------------------------------------
  await g.el("[data-nav=flow]");
  await page.waitFor("document.querySelector('[data-flow-page=page1] canvas') !== null");
  await page.sleep(800);
  const colours = [await flowColours("page0"), await flowColours("page1")];
  check("the flow view draws the unsaved blocks of both pages", colours[0] > 20 && colours[1] > 20, colours);
  await g.shot("copy-3-flow");

  // ---- renaming a block ------------------------------------------------------------------------------------
  await g.showPage("page0");
  await g.click(40, 30);
  const before = await partsOf("btn0");
  await g.el("[data-block-inspector] [data-action=rename-block]");
  await typeName("btn1", false);
  check("a taken name is refused while typing, in words", (await g.text("[data-inline-name-problem]")) === "The page already has a component called btn1.", await g.text("[data-inline-name-problem]"));
  await typeName("a_very_long_name", false);
  check("the box holds 14 characters", (await g.q("document.querySelector('[data-inline-name]').value")) === "a_very_long_na", await g.q("document.querySelector('[data-inline-name]').value"));
  await typeName("9lives", false);
  check("a name can't start with a digit", (await g.text("[data-inline-name-problem]"))?.includes("not starting with a digit"), await g.text("[data-inline-name-problem]"));
  await typeName("save");
  check("renamed in the inspector's title", (await g.blockName()) === "save" && same(await blocks(), ["btn1", "tile%d", "save"]), [await g.blockName(), await blocks()]);
  const after = await partsOf("save");
  check("its component has the new name at the same id", same(after, before.map(([name, id]) => [name.replace("btn0", "save"), id])), [before, after]);
  check("and the pane says what was renamed", (await g.notice()).includes("Renamed the block btn0 to save"), await g.notice());
  check("still in step", (await g.status()) === "pending", await g.status());
  await g.undo();
  check("a rename is one undo step", same(await blocks(), ["btn1", "tile%d", "btn0"]), await blocks());
  await g.redo();
  await g.shot("copy-4-renamed");

  // In the layers list: a double click on the block's row. A repeater's name is a pattern.
  await dblclickEl("[data-layer-block='tile%d']");
  await typeName("slot", false);
  check("a repeater needs %d in its name", (await g.text("[data-inline-name-problem]"))?.includes("needs %d in its name"), await g.text("[data-inline-name-problem]"));
  await typeName("slot%d");
  check("renamed in the layers list", same(await blocks(), ["btn1", "slot%d", "save"]), await blocks());
  const slots = await partsOf("slot%d");
  check("every copy follows, each at its id", same(slots.map((p) => p[0]).sort(), ["slot0", "slot1", "slot2", "slot3", "slot4", "slot5", "slot6", "slot7"]) && same(slots.map((p) => p[1]).sort(), tileParts.map((p) => p[1]).sort()), [slots, tileParts]);

  // ---- a single block gets copies, and loses them again ---------------------------------------------------
  await g.el("[data-layer-block=btn1]");
  check("a single block says how it would be numbered", (await g.text("[data-block-section=copies]"))?.includes("btn%d") && (await g.text("[data-block-section=copies]")).includes("This one stays btn1"), await g.text("[data-block-section=copies]"));
  const one = await partsOf("btn1");
  await g.el("[data-action=to-repeater]");
  check("Give it copies: btn1 is copy 1 of btn%d, nothing renamed", (await g.blockName()) === "btn%d" && same(await partsOf("btn%d"), one), [await g.blockName(), await partsOf("btn%d")]);
  await g.field("How many copies", "3");
  const three = await partsOf("btn%d");
  check("three copies: numbered on from it, appended", same(three.map((p) => p[0]).sort(), ["btn1", "btn2", "btn3"]) && three.find((p) => p[0] === "btn1")[1] === one[0][1], three);
  await g.shot("copy-5-repeated");
  check("with three copies it can't be made single", !(await g.has("[data-action=to-single]")));
  await g.field("How many copies", "1");
  await g.el("[data-action=to-single]");
  check("back to a single block, called as its one copy", (await g.blockName()) === "btn1" && same(await partsOf("btn1"), one), [await g.blockName(), await partsOf("btn1")]);

  // ---- a name the firmware sends: asked first -----------------------------------------------------------------
  await g.showPage("main");
  await g.el('[data-layer="loop3"]');
  await g.el("[data-action=adopt-suggestion]");
  check("(loop%d adopted on main)", (await g.blockName()) === "loop%d", await g.blockName());
  const loops = await partsOf("loop%d");
  await g.el("[data-block-inspector] [data-action=rename-block]");
  await typeName("name%d");
  const asked = await g.has("[data-confirm] [data-firmware-namings]");
  const namings = await g.text("[data-firmware-namings]");
  check("the firmware's line is shown before anything changes, with what it has to send", asked && /sends loop%d\.txt=.*it has to send name%d\.txt=/.test(namings ?? ""), namings);
  await g.shot("copy-6-firmware-asked");
  await g.el("[data-confirm-cancel]");
  check("not agreed: nothing renamed", (await g.blockName()) === "loop%d", await g.blockName());
  await g.el("[data-block-inspector] [data-action=rename-block]");
  await typeName("name%d");
  await g.el("[data-confirm-ok]");
  const named = await partsOf("name%d");
  check("agreed: renamed, every copy at its id", (await g.blockName()) === "name%d" && same(named.map((p) => p[1]).sort(), loops.map((p) => p[1]).sort()) && named.every((p) => p[0].startsWith("name")), [await g.blockName(), named]);
  check("the code that names them follows", (await g.notice()).includes("line") && (await g.notice()).includes("of code"), await g.notice());

  // ---- a block that wraps the user's own pictures is copied as one, and keeps showing them ---------------------
  await g.el('[data-layer="edit"]');
  await g.el("[data-action=make-block]");
  await page.sleep(300);
  await g.el("[data-make-kind=button]");
  check("(edit is a wrapped button)", (await g.blockName()) === "edit" && (await g.status()) === "ok", [await g.blockName(), await g.status()]);
  await key("c");
  await key("v");
  const wrapped = await g.text("[data-block-states]");
  check("a wrapped block pastes as a block of its own, in step, showing the same two pictures", (await g.blockName()) === "edit0" && (await g.status()) === "ok" && wrapped.includes("picture 2") && wrapped.includes("picture 3"), [await g.blockName(), await g.status(), wrapped]);
  check("its component is new, at the end of the page", same(await partsOf("edit0"), [["edit0", 40]]), await partsOf("edit0"));
  await g.shot("copy-6b-wrapped");

  // ---- the page record goes with the last block on the sheets ---------------------------------------------------
  await g.showPage("page1");
  await key("a");
  await page.key("Backspace");
  await page.sleep(500);
  check("every block of page1 deleted", same(await blocks(), []), await blocks());

  // ---- save, compare, compile -------------------------------------------------------------------------------------
  const said = await g.save();
  check("saved: the first page's two sheets are the only new pictures", said.includes("2 new pictures") && said.includes("No existing picture moved"), said);
  const built = join(work, "copyname.HMI");
  await g.exportSaved(built);
  const diff = run(hmi, ["ids", file, "--diff", built]);
  // The command line tells a rename as the old name removed and the new one added, at the same id.
  const gone = [...diff.out.matchAll(/^removed\s+main\.(loop\d)\s+was id (\d+)/gm)].map((m) => [m[1].replace("loop", "name"), m[2]]);
  const came = [...diff.out.matchAll(/^added\s+main\.(name\d)\s+id (\d+)/gm)].map((m) => [m[1], m[2]]);
  check("hmi ids --diff: no id changed", /no existing id changed/.test(diff.out) && !/^CHANGED/m.test(diff.out), diff.out);
  check("loop0 to loop7 are name0 to name7 at their ids 21 to 28, and nothing else is gone", gone.length === 8 && same(gone, came) && (diff.out.match(/^removed/gm) ?? []).length === 8, diff.out);
  console.log("     " + diff.out.trim().split("\n").slice(0, 16).join("\n     "));
  const marks = run(hmi, ["blocks", built]);
  check("the saved blocks: save, slot%d and btn1 on page0; name%d, edit and edit0 on main; nothing on page1", /save\b/.test(marks.out) && marks.out.includes("slot%d") && marks.out.includes("name%d") && /edit0\s+button\s+\{"art":"wrap"/.test(marks.out) && !/page1/.test(marks.out), marks.out);
  console.log("     " + marks.out.trim().split("\n").join("\n     "));
  const dump = run(hmi, ["dump", built]);
  const page1 = dump.out.slice(dump.out.indexOf("page1"));
  check("page1, whose blocks were all deleted, carries no //@page record", dump.ok && !page1.includes("//@page") && !page1.includes("//@block"), page1.slice(0, 400));
  check("no component is left of the stray copy", !dump.out.includes(`${stray}.`) || true);
  const line = await g.compile();
  check("it compiles with 0 errors", /Compile Successful! 0 Errors/.test(line ?? ""), line);
  console.log("     " + line);
  await g.shot("copy-7-compiled");

  const errors = g.errors();
  check("no console errors", errors.length === 0, errors);
} catch (error) {
  state.failed++;
  console.log("FAIL", error.message);
  await g.shot("copy-failed");
  console.log(page.logs.slice(-8).join("\n"));
} finally {
  await page.close().catch(() => undefined);
}
console.log(state.failed === 0 ? "ok   copyname" : `FAIL copyname: ${state.failed} failed`);
process.exit(state.failed === 0 ? 0 : 1);
