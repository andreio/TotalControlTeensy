// Copying, cutting and pasting blocks; renaming a block and turning it into a
// repeater and back; picture ids that move under the blocks ("Close the
// gaps"); and the page record that goes when the last block on a page's
// sheets goes. Every operation is followed by the ids-never-move check.
import type { DisplayComponent, Picture } from "@pane/api";
import { copyOfPage, Doc, docOf, newPage } from "@pane/document";
import { componentName, intAttr, rectOf, textAttr, withEventCode, withValues } from "@pane/model";
import {
  addBlock,
  adoptPage,
  assertIdsStable,
  BlockSpec,
  blockRenameProblem,
  checkBlink,
  checkBlock,
  checkPage,
  clipCount,
  clipOf,
  DEFAULT_BLINK,
  deleteBlock,
  firmwareNamings,
  genBody,
  genRegions,
  layoutsOf,
  layoutStatus,
  materialise,
  pasteClip,
  planPictures,
  readPageBlocks,
  renameBlock,
  renumberPictures,
  repeaterName,
  setBlink,
  setLayout,
  settleRecords,
  suggestLayouts,
  toRepeater,
  toSingle,
  updateBlock,
} from "@pane/blocks";
import { check, context, done, equal, fakeStore, FIRMWARE, group, groupAsync, realProject, throws } from "./harness";

const project = realProject();
const real = docOf(project);
const ctx = context(project);
// Two new empty pages at the end of the real project: page indexes 4 and 5.
const one: Doc = { ...real, pages: [...real.pages, newPage(real, ctx.catalog, "blank")] };
const base: Doc = { ...one, pages: [...one.pages, newPage(one, ctx.catalog, "blank")] };
const P = 4;
const Q = 5;

const comp = (doc: Doc, name: string, page = P): DisplayComponent | undefined =>
  doc.pages[page].components.find((c, i) => i > 0 && componentName(c) === name);
const at = (doc: Doc, name: string, page = P) => doc.pages[page].components.findIndex((c, i) => i > 0 && componentName(c) === name);
const code = (doc: Doc, name: string, section: string, page = P) => comp(doc, name, page)?.events.find((e) => e.section === section)?.code ?? "";
const names = (doc: Doc, page = P) => doc.pages[page].components.slice(1).map(componentName);
const blocks = (doc: Doc, page = P) => readPageBlocks(doc.pages[page]).blocks;
const block = (doc: Doc, name: string, page = P) => blocks(doc, page).find((b) => b.name === name);
const withCode = (doc: Doc, name: string, section: string, text: string, page = P): Doc => ({
  ...doc,
  pages: doc.pages.map((p, i) => (i === page ? { ...p, components: p.components.map((c, k) => (k > 0 && componentName(c) === name ? withEventCode(c, section, text) : c)) } : p)),
});
const button = (name: string, extra: Partial<BlockSpec> = {}): BlockSpec => ({ name, kind: "button", art: "sheet", parts: {}, ...extra });
const indexesOf = (doc: Doc, page: number, wanted: string[]) => wanted.map((name) => at(doc, name, page));

// A button with a live label beside an icon (three parts), a long press and code of the user's own.
function threePart(): Doc {
  let doc = addBlock(base, P, button("save", { look: { label: "Save", labelLive: true, icon: "check", layout: "inline" }, behaviours: { longPress: { timer: "saveL", ms: 700 } } }), { x: 10, y: 20, w: 120, h: 40 }, ctx);
  // What the user wrote: between the block's two regions (the short press), and in the timer (the long press).
  const up = code(doc, "save", "codesup").split("\n");
  const end = up.findIndex((line) => line.trim() === "//@gen save.end");
  doc = withCode(doc, "save", "codesup", [...up.slice(0, end), "  saveT.txt=\"done\"", "  click save,0", ...up.slice(end)].join("\n"));
  doc = withCode(doc, "saveL", "codestimer", `${code(doc, "saveL", "codestimer")}\npage 0`);
  return doc;
}

group("pasting a drawn block on its own page", () => {
  const doc = threePart();
  equal("made of", names(doc), ["saveA", "saveT", "save", "saveL"]);
  const clip = clipOf(doc, P, indexesOf(doc, P, ["save"]), ctx);
  equal("the copy holds the block whole, by any of its parts", [clip.blocks.map((b) => [b.spec.name, b.components.map(componentName), b.state]), clip.loose.length, clipCount(clip)], [[["save", ["saveA", "saveT", "save", "saveL"], "pending"]], 0, 4]);
  const pasted = pasteClip(doc, P, clip, { x: 10, y: 60 }, ctx);
  assertIdsStable(doc, pasted.doc);
  equal("a block under a name of its own", [pasted.blocks, blocks(pasted.doc).map((b) => b.name)], [["save0"], ["save", "save0"]]);
  equal("its parts appended, named after it", names(pasted.doc), ["saveA", "saveT", "save", "saveL", "save0A", "save0T", "save0", "save0L"]);
  equal("what is selected: its parts on screen", pasted.selection, [5, 6, 7]);
  equal("its description", [block(pasted.doc, "save0")?.parts, block(pasted.doc, "save0")?.behaviours], [{ art: "save0A", state: "save0A", label: "save0T", touch: "save0" }, { longPress: { timer: "save0L", ms: 700 } }]);
  equal("moved by the offset", [rectOf(comp(pasted.doc, "save0A")!), rectOf(comp(pasted.doc, "saveA")!)], [{ x: 20, y: 80, w: 120, h: 40 }, { x: 10, y: 20, w: 120, h: 40 }]);
  equal("the regions are the copy's", genRegions(code(pasted.doc, "save0", "codesup")).map((r) => r.name), ["save0", "save0.end"]);
  check("the user's code came along, naming the copy's parts", code(pasted.doc, "save0", "codesup").includes('  save0T.txt="done"\n  click save0,0'), code(pasted.doc, "save0", "codesup"));
  equal("the long press as well", code(pasted.doc, "save0L", "codestimer"), "//@gen save0\nsave0L.en=0\n//@/gen\npage 0");
  equal("the generated code names the copy", genBody(code(pasted.doc, "save0", "codesdown"), "save0"), ["save0A.picc=65535", "save0T.picc=65535", "save0L.en=1"]);
  equal("the original is as it was", [code(pasted.doc, "save", "codesup"), code(pasted.doc, "saveL", "codestimer")], [code(doc, "save", "codesup"), code(doc, "saveL", "codestimer")]);
  equal("both are what their blocks describe", checkPage(pasted.doc, P, ctx).map((s) => [s.name, s.state]), [["save", "pending"], ["save0", "pending"]]);
  const again = pasteClip(pasted.doc, P, clip, { x: 20, y: 120 }, ctx);
  equal("a second paste takes the next number", again.blocks, ["save1"]);
});

group("pasting on another page", () => {
  const doc = threePart();
  const clip = clipOf(doc, P, indexesOf(doc, P, ["saveT"]), ctx);
  const there = pasteClip(doc, Q, clip, { x: 0, y: 0 }, ctx);
  assertIdsStable(doc, there.doc);
  equal("the same name where it is free", [there.blocks, names(there.doc, Q)], [["save"], ["saveA", "saveT", "save", "saveL"]]);
  equal("in step there", checkPage(there.doc, Q, ctx).map((s) => s.state), ["pending"]);
  // Onto the real main page, which shows the user's own picture and has blocks that light up with picture 3.
  const adopted = adoptPage(doc, 0);
  const main = pasteClip(adopted, 0, clip, { x: 0, y: 0 }, ctx);
  assertIdsStable(adopted, main.doc);
  equal("appended after the page's 39 components", [at(main.doc, "saveA", 0), at(main.doc, "saveL", 0)], [40, 43]);
  equal("the page's own art goes under its sheets", readPageBlocks(main.doc.pages[0]).record.backdrop, { normal: 2, lit: 3 });
  equal("its pictures are still to come", [intAttr(comp(main.doc, "saveA", 0)!, "picc"), checkBlock(main.doc, 0, "save", ctx)?.state], [65535, "pending"]);
  equal("the page it came from is untouched", main.doc.pages[P], doc.pages[P]);
});

async function pastedPictures() {
  // A saved page: its sheets are pictures 4 and 5, a toggle's own pictures 6 and 7.
  let doc = addBlock(base, P, button("save", { look: { label: "Save" } }), { x: 10, y: 20, w: 100, h: 40 }, ctx);
  doc = addBlock(doc, P, { name: "led", kind: "toggle", art: "own", parts: {}, stateBy: "firmware" }, { x: 200, y: 20, w: 30, h: 30 }, ctx);
  const store = fakeStore(project.pictures);
  const saved = (await materialise(doc, ctx, store.io)).doc;
  const now = () => context(project, store.pictures());
  const asSaved = store.pictures();
  const clip = clipOf(saved, P, indexesOf(saved, P, ["save", "led"]), now());
  equal("both blocks, in step", clip.blocks.map((b) => [b.spec.name, b.state]), [["save", "ok"], ["led", "ok"]]);
  const same = pasteClip(saved, P, clip, { x: 0, y: 60 }, now());
  assertIdsStable(saved, same.doc);
  equal("on its own page the copy crops the page's sheets at once", [intAttr(comp(same.doc, "save0")!, "picc"), genBody(code(same.doc, "save0", "codesdown"), "save0")], [4, ["save0.picc=5"]]);
  equal("a copy with pictures of its own waits for them", [block(same.doc, "led0")?.pictures, intAttr(comp(same.doc, "led0")!, "pic"), checkBlock(same.doc, P, "led0", now())?.state], [undefined, 65535, "pending"]);
  const after = await materialise(same.doc, now(), store.io);
  assertIdsStable(same.doc, after.doc);
  equal("the save draws the sheets again in place and the copy's own pictures as new ones", after.put.map((p) => [p.key, p.id, p.replaced]), [["page0/sheet/normal", 4, true], ["page0/sheet/lit", 5, true], ["page0/led0/normal", 8, false], ["page0/led0/on", 9, false]]);
  equal("the original keeps its pictures", [block(after.doc, "led")?.pictures, block(after.doc, "led0")?.pictures], [{ normal: 6, on: 7 }, { normal: 8, on: 9 }]);
  equal("all in step", checkPage(after.doc, P, now()).map((s) => s.state), ["ok", "ok", "ok", "ok"]);

  // On another page the copy must not point at this page's sheets.
  const store2 = fakeStore(asSaved);
  const other = pasteClip(saved, Q, clip, { x: 0, y: 0 }, context(project, asSaved));
  equal("on another page nothing points at the first page's pictures", [intAttr(comp(other.doc, "save", Q)!, "picc"), genBody(code(other.doc, "save", "codesdown", Q), "save"), intAttr(comp(other.doc, "led", Q)!, "pic"), block(other.doc, "led", Q)?.pictures], [65535, ["save.picc=65535"], 65535, undefined]);
  const there = await materialise(other.doc, context(project, asSaved), store2.io);
  equal("that page gets sheets and pictures of its own", there.put.map((p) => [p.key, p.replaced]), [["page1/sheet/normal", false], ["page1/sheet/lit", false], ["page1/led/normal", false], ["page1/led/on", false]]);
  equal("and the first page's are not touched", [readPageBlocks(there.doc.pages[P]).record.sheets, block(there.doc, "led")?.pictures], [{ normal: 4, lit: 5 }, { normal: 6, on: 7 }]);
}

group("a grid pastes as a grid", () => {
  let doc = setBlink(base, P, DEFAULT_BLINK, ctx);
  doc = addBlock(doc, P, { name: "slot%d", kind: "tile", art: "sheet", parts: {}, look: { labelLive: true }, repeat: { count: 4, cols: 2, gapX: 4, gapY: 4 }, behaviours: { blink: { bit: 0 } } }, { x: 8, y: 60, w: 100, h: 40 }, ctx);
  doc = withCode(doc, "slot2", "codesup", "slot2.txt=\"x\"");
  const clip = clipOf(doc, P, [at(doc, "slot1")], ctx);
  equal("one copy stands for the grid", clip.blocks.map((b) => [b.spec.name, b.components.length]), [["slot%d", 4]]);
  const pasted = pasteClip(doc, P, clip, { x: 220, y: 0 }, ctx);
  assertIdsStable(doc, pasted.doc);
  const copy = block(pasted.doc, "slotB%d");
  equal("under a pattern of its own", [pasted.blocks, copy?.repeat, names(pasted.doc).slice(-4)], [["slotB%d"], { count: 4, cols: 2, gapX: 4, gapY: 4 }, ["slotB0", "slotB1", "slotB2", "slotB3"]]);
  equal("laid out from its first copy", ["slotB0", "slotB1", "slotB2", "slotB3"].map((n) => rectOf(comp(pasted.doc, n)!)), [{ x: 228, y: 60, w: 100, h: 40 }, { x: 332, y: 60, w: 100, h: 40 }, { x: 228, y: 104, w: 100, h: 40 }, { x: 332, y: 104, w: 100, h: 40 }]);
  equal("each copy's own code along", code(pasted.doc, "slotB2", "codesup"), 'slotB2.txt="x"');
  equal("it blinks on bits of its own", [copy?.behaviours?.blink, checkBlink(pasted.doc, P)?.state], [{ bit: 4 }, "ok"]);
  // On a page with no blink it does not blink: pasting adds no timer there.
  const there = pasteClip(doc, Q, clip, { x: 0, y: 0 }, ctx);
  equal("on a page without a blink it comes without", [block(there.doc, "slot%d", Q)?.behaviours, names(there.doc, Q)], [undefined, ["slot0", "slot1", "slot2", "slot3"]]);
});

group("wrapped blocks", () => {
  const doc = adoptPage(base, 0);
  const edit = at(doc, "edit", 0);
  const clip = clipOf(doc, 0, [edit], ctx);
  equal("a wrapped button is copied as a block", clip.blocks.map((b) => [b.spec.name, b.spec.art, b.state]), [["edit", "wrap", "ok"]]);
  const pasted = pasteClip(doc, 0, clip, { x: 0, y: 40 }, ctx);
  assertIdsStable(doc, pasted.doc);
  const copy = block(pasted.doc, "edit0", 0);
  equal("the copy points at the same pictures", [copy?.pictures, copy?.parts, intAttr(comp(pasted.doc, "edit0", 0)!, "picc")], [{ normal: 2, pressed: 3 }, { touch: "edit0", state: "edit0" }, 2]);
  equal("its own code switches itself", [code(pasted.doc, "edit0", "codesdown", 0), code(pasted.doc, "edit0", "codesup", 0)], ["edit0.picc=3", "edit0.picc=2"]);
  equal("it does what its block says", checkBlock(pasted.doc, 0, "edit0", ctx)?.state, "ok");
  equal("no record of sheets for it", readPageBlocks(pasted.doc.pages[0]).record.sheets, undefined);

  // Copies that were placed one by one: one of them is a component, all of them the block.
  const r = [0, 1, 2, 3, 4, 5, 6, 7, 8].map((n) => at(doc, `r${n}`, 0));
  const single = clipOf(doc, 0, [r[3]], ctx);
  equal("one copy of r%d is a plain component", [single.blocks.length, single.loose.map(componentName)], [0, ["r3"]]);
  const all = clipOf(doc, 0, r, ctx);
  equal("all of them are the block", all.blocks.map((b) => b.spec.name), ["r%d"]);
  const there = pasteClip(doc, P, all, { x: 0, y: 0 }, ctx);
  assertIdsStable(doc, there.doc);
  equal("pasted on another page under the same names, lit with the same picture", [names(there.doc), block(there.doc, "r%d")?.pictures, checkBlock(there.doc, P, "r%d", ctx)?.state], [["r0", "r1", "r2", "r3", "r4", "r5", "r6", "r7", "r8"], { normal: 2, on: 3 }, "ok"]);
  const twice = pasteClip(there.doc, P, all, { x: 0, y: 50 }, ctx);
  equal("a second time under a pattern of its own", [twice.blocks, names(twice.doc).slice(9, 11)], [["rB%d"], ["rB0", "rB1"]]);

  // A part picked out of the open block, and components that are no block.
  const part = clipOf(doc, 0, [edit], ctx, "edit");
  equal("a part of the open block is a plain component", [part.blocks.length, part.loose.map(componentName)], [0, ["edit"]]);
  const mixed = clipOf(doc, 0, [edit, at(doc, "blink", 0)], ctx);
  const both = pasteClip(doc, P, mixed, { x: 0, y: 0 }, ctx);
  equal("a block and a loose component together", [both.blocks, names(both.doc), both.selection], [["edit"], ["edit", "blink"], [1]]);
  equal("without blocks (no catalog) everything is a component", clipOf(doc, 0, [edit], null).loose.map(componentName), ["edit"]);
});

group("cut and paste back", () => {
  const doc = threePart();
  const clip = clipOf(doc, P, indexesOf(doc, P, ["save"]), ctx);
  const cut = deleteBlock(doc, P, "save", ctx, { keepParts: false });
  equal("cut leaves the page empty of it", [names(cut), blocks(cut)], [[], []]);
  const back = pasteClip(cut, P, clip, { x: 0, y: 0 }, ctx);
  equal("pasted back under its own names, code and all", [names(back.doc), code(back.doc, "save", "codesup")], [["saveA", "saveT", "save", "saveL"], code(doc, "save", "codesup")]);
  equal("in step", checkBlock(back.doc, P, "save", ctx)?.state, "pending");
});

group("a block that was changed by hand is copied as it is", () => {
  const doc = threePart();
  const hand: Doc = { ...doc, pages: doc.pages.map((p, i) => (i === P ? { ...p, components: p.components.map((c) => (componentName(c) === "saveT" ? withValues(c, { pco: 31 }) : c)) } : p)) };
  equal("detached", checkBlock(hand, P, "save", ctx)?.state, "detached");
  const pasted = pasteClip(hand, P, clipOf(hand, P, [at(hand, "save")], ctx), { x: 0, y: 60 }, ctx);
  equal("the copy keeps the change and says so", [intAttr(comp(pasted.doc, "save0T")!, "pco"), checkBlock(pasted.doc, P, "save0", ctx)?.state], [31, "detached"]);
});

group("renaming a block", () => {
  let doc = threePart();
  // Code elsewhere that names its parts: another component of the page, another page, a macro.
  doc = addBlock(doc, P, button("other"), { x: 200, y: 200, w: 60, h: 30 }, ctx);
  doc = withCode(doc, "other", "codesup", `${code(doc, "other", "codesup")}\nsaveT.txt="x"\nclick save,1\nvis saveA,0//hide save`);
  doc = withCode(doc, "edit", "codesup", 'page0.saveT.txt="y"\nsave.x=1', 0);
  const ids = ["saveA", "saveT", "save", "saveL"].map((n) => at(doc, n));
  equal("the name can be judged while typing", [
    blockRenameProblem(doc, P, "save", "store"),
    blockRenameProblem(doc, P, "save", "other"),
    blockRenameProblem(doc, P, "save", "a_very_long_nam"),
    blockRenameProblem(doc, P, "save", "store_and_more"),
    blockRenameProblem(doc, P, "save", "3save"),
    blockRenameProblem(doc, P, "save", "store%d"),
    blockRenameProblem(doc, P, "save", "page"),
    blockRenameProblem(doc, P, "save", ""),
    blockRenameProblem(doc, P, "save", "saveA"),
  ], [
    null,
    "The page already has a component called other.",
    "a_very_long_namA is longer than 14 characters.",
    "store_and_moreA is longer than 14 characters.",
    "Letters, digits and _ only, not starting with a digit.",
    "Only a repeated block has %d in its name.",
    "page is a word of the language.",
    "A name is needed.",
    "saveA is the name another part of this block has now. Choose a name that isn't one of its parts'.",
  ]);
  throws("a name that can't be used is refused", () => renameBlock(doc, P, "save", "other", ctx), /already has a component called other/);
  const result = renameBlock(doc, P, "save", "store", ctx);
  assertIdsStable(doc, result.doc, { renamed: { "page0.save": "store", "page0.saveA": "storeA", "page0.saveT": "storeT", "page0.saveL": "storeL" } });
  equal("every part at its id under the new name", ["storeA", "storeT", "store", "storeL"].map((n) => at(result.doc, n)), ids);
  equal("what was renamed", result.renamed.map((r) => `${r.page}.${r.from}>${r.to}`).sort(), ["page0.save>store", "page0.saveA>storeA", "page0.saveL>storeL", "page0.saveT>storeT"]);
  equal("the marker", [blocks(result.doc).map((b) => b.name), block(result.doc, "store")?.parts, block(result.doc, "store")?.behaviours], [["store", "other"], { art: "storeA", state: "storeA", label: "storeT", touch: "store" }, { longPress: { timer: "storeL", ms: 700 } }]);
  equal("the regions", [genRegions(code(result.doc, "store", "codesup")).map((r) => r.name), genRegions(code(result.doc, "storeL", "codestimer")).map((r) => r.name)], [["store", "store.end"], ["store"]]);
  equal("the generated code", genBody(code(result.doc, "store", "codesdown"), "store"), ["storeA.picc=65535", "storeT.picc=65535", "storeL.en=1"]);
  check("the user's code inside the block", code(result.doc, "store", "codesup").includes('  storeT.txt="done"\n  click store,0'), code(result.doc, "store", "codesup"));
  equal("code elsewhere on the page; comments stay", code(result.doc, "other", "codesup").split("\n").slice(-3), ['storeT.txt="x"', "click store,1", "vis storeA,0//hide save"]);
  equal("code on another page: only what names this page", code(result.doc, "edit", "codesup", 0), 'page0.storeT.txt="y"\nsave.x=1');
  equal("still what the block describes", checkPage(result.doc, P, ctx).map((s) => [s.name, s.state]), [["store", "pending"], ["other", "pending"]]);
  equal("nothing left to regenerate", updateBlock(result.doc, P, "store", (s) => s, ctx, { force: true }), result.doc);
  equal("the same name changes nothing", renameBlock(doc, P, "save", "save", ctx).doc, doc);
});

async function renamedPictures() {
  let doc = addBlock(base, P, { name: "led", kind: "toggle", art: "own", parts: {}, stateBy: "firmware" }, { x: 200, y: 20, w: 30, h: 30 }, ctx);
  doc = addBlock(doc, P, button("save"), { x: 10, y: 20, w: 100, h: 40 }, ctx);
  const store = fakeStore(project.pictures);
  const saved = (await materialise(doc, ctx, store.io)).doc;
  const now = () => context(project, store.pictures());
  equal("as saved", [block(saved, "led")?.pictures, readPageBlocks(saved.pages[P]).record.sheets], [{ normal: 6, on: 7 }, { normal: 4, lit: 5 }]);
  const renamed = renameBlock(saved, P, "led", "mute", now()).doc;
  equal("it remembers the same pictures", [block(renamed, "mute")?.pictures, intAttr(comp(renamed, "mute")!, "pic"), checkBlock(renamed, P, "mute", now())?.state], [{ normal: 6, on: 7 }, 6, "ok"]);
  const after = await materialise(renamed, now(), store.io);
  equal("the save puts them under the new name at the same ids", after.put.map((p) => [p.key, p.id, p.replaced]), [["page0/mute/normal", 6, true], ["page0/mute/on", 7, true]]);
  equal("no picture was added", store.pictures().length, 8);
  // A new block that takes the old name gets pictures of its own.
  const again = addBlock(after.doc, P, { name: "led", kind: "toggle", art: "own", parts: {}, stateBy: "firmware" }, { x: 300, y: 20, w: 30, h: 30 }, now());
  const third = await materialise(again, now(), store.io);
  equal("and a new block of the old name gets new ones", third.put.map((p) => [p.key, p.id, p.replaced]), [["page0/led/normal", 8, false], ["page0/led/on", 9, false]]);
}

group("renaming a repeater", () => {
  let doc = setBlink(base, P, DEFAULT_BLINK, ctx);
  doc = addBlock(doc, P, { name: "slot%d", kind: "tile", art: "sheet", parts: {}, look: { labelLive: true, icon: "check", layout: "inline" }, repeat: { count: 3, cols: 3, gapX: 4, gapY: 4 }, behaviours: { blink: { bit: 0 } } }, { x: 8, y: 60, w: 120, h: 40 }, ctx);
  equal("made of", names(doc).slice(5, 8), ["slot0A", "slot0", "slot0H"]);
  equal("a pattern is asked for", [blockRenameProblem(doc, P, "slot%d", "preset"), blockRenameProblem(doc, P, "slot%d", "preset%d"), blockRenameProblem(doc, P, "slot%d", "a_longer_name%d")], ["A repeated block needs %d in its name: loop%d.", null, "a_longer_name0A is longer than 14 characters."]);
  const result = renameBlock(doc, P, "slot%d", "preset%d", ctx);
  const renamed: Record<string, string> = {};
  for (const r of result.renamed) renamed[`${r.page}.${r.from}`] = r.to;
  assertIdsStable(doc, result.doc, { renamed });
  equal("every copy and every part", names(result.doc).slice(5), ["preset0A", "preset0", "preset0H", "preset1A", "preset1", "preset1H", "preset2A", "preset2", "preset2H"]);
  equal("the blink fades the renamed parts and is still the blocks' own", [checkBlink(result.doc, P)?.state, code(result.doc, "blink_timer", "codestimer").includes("preset2.aph"), code(result.doc, "blink_timer", "codestimer").includes("slot")], ["ok", true, false]);
  equal("in step", checkBlock(result.doc, P, "preset%d", ctx)?.state, "pending");
});

group("renaming where the firmware and other pages know the name", () => {
  let doc = adoptPage(base, 0);
  const [layout] = suggestLayouts(doc);
  doc = setLayout(doc, layout.name, layout);
  equal("the firmware lines that name loop%d", firmwareNamings(doc, 0, "loop%d", "name%d", FIRMWARE), [{ at: "ui.cpp:27", sends: 'loop%d.txt="%s"', becomes: 'name%d.txt="%s"' }]);
  equal("a single copy named by the firmware", firmwareNamings(doc, 0, "pInf%d", "info%d", FIRMWARE), [{ at: "ui.cpp:29", sends: 'pInf0.txt="Bank %d"', becomes: 'info0.txt="Bank %d"' }]);
  equal("touches are by id: nothing to say for a button", firmwareNamings(doc, 0, "edit", "change", FIRMWARE), []);
  equal("and nothing without the sources", firmwareNamings(doc, 0, "loop%d", "name%d", undefined), []);
  const result = renameBlock(doc, 0, "loop%d", "name%d", ctx);
  const renamed: Record<string, string> = {};
  for (const r of result.renamed) renamed[`${r.page}.${r.from}`] = r.to;
  assertIdsStable(doc, result.doc, { renamed });
  equal("the pages that share the components follow", [0, 1, 2].map((p) => [at(result.doc, "name0", p), at(result.doc, "name7", p), at(result.doc, "loop0", p)]), [0, 1, 2].map((p) => [at(doc, "loop0", p), at(doc, "loop7", p), -1]));
  equal("24 components renamed", result.renamed.length, 24);
  const now = layoutsOf(result.doc)[0];
  equal("the layout lists the new names and still holds", [now.shared.includes("name3"), now.shared.includes("loop3"), now.vary?.name0, layoutStatus(result.doc, now).slots.filter((s) => s.state !== "same").map((s) => s.name)], [true, false, layout.vary?.loop0, layoutStatus(doc, layout).slots.filter((s) => s.state !== "same").map((s) => s.name)]);
  equal("the blink code of each page follows", [0, 1, 2].map((p) => [code(result.doc, "blink_timer", "codestimer", p).includes("name0.aph"), code(result.doc, "blink_timer", "codestimer", p).includes("loop")]), [[true, false], [true, false], [true, false]]);
  equal("main's blocks are as they were", checkPage(result.doc, 0, ctx).map((s) => s.state), checkPage(doc, 0, ctx).map((s) => s.state));
});

group("a single block becomes a repeater and back", () => {
  equal("the pattern a name gives", [repeaterName("btn3"), repeaterName("save"), repeaterName("btn03"), repeaterName("r10")], [{ pattern: "btn%d", start: 3 }, { pattern: "save%d", start: 0 }, { pattern: "btn03%d", start: 0 }, { pattern: "r%d", start: 10 }]);
  let doc = addBlock(base, P, button("btn3", { look: { label: "Go", labelLive: true, icon: "check", layout: "inline" } }), { x: 10, y: 20, w: 100, h: 40 }, ctx);
  doc = withCode(doc, "btn3", "codesup", `${code(doc, "btn3", "codesup")}\npage 1`);
  const made = toRepeater(doc, P, "btn3", ctx);
  assertIdsStable(doc, made.doc);
  equal("nothing is renamed: btn3 is copy 3 of btn%d", [made.name, made.renamed, names(made.doc), block(made.doc, "btn%d")?.repeat, block(made.doc, "btn%d")?.parts], ["btn%d", [], ["btn3A", "btn3T", "btn3"], { count: 1, cols: 4, gapX: 4, gapY: 4, start: 3 }, { art: "btn%dA", state: "btn%dA", label: "btn%dT", touch: "btn%d" }]);
  equal("the components and their code are untouched", made.doc.pages[P].components.slice(1), doc.pages[P].components.slice(1));
  equal("in step", checkBlock(made.doc, P, "btn%d", ctx)?.state, "pending");
  const more = updateBlock(made.doc, P, "btn%d", (s) => ({ ...s, repeat: { ...s.repeat!, count: 3 } }), ctx);
  assertIdsStable(made.doc, more);
  equal("more copies are numbered on and laid out", [names(more), rectOf(comp(more, "btn4A")!), rectOf(comp(more, "btn5A")!)], [["btn3A", "btn3T", "btn3", "btn4A", "btn4T", "btn4", "btn5A", "btn5T", "btn5"], { x: 114, y: 20, w: 100, h: 40 }, { x: 218, y: 20, w: 100, h: 40 }]);
  throws("back only from one copy", () => toSingle(more, P, "btn%d", ctx), /set the number of copies to 1 first/);
  const back = toSingle(made.doc, P, "btn%d", ctx);
  equal("and back: the block as it was", [back.name, back.renamed, back.doc.pages[P]], ["btn3", [], doc.pages[P]]);
  // A name without a number: the component is renamed, as copy 0.
  const save = addBlock(base, P, button("save"), { x: 10, y: 20, w: 100, h: 40 }, ctx);
  const numbered = toRepeater(save, P, "save", ctx);
  assertIdsStable(save, numbered.doc, { renamed: { "page0.save": "save0" } });
  equal("save becomes copy 0 of save%d", [numbered.name, numbered.renamed.map((r) => `${r.from}>${r.to}`), genBody(code(numbered.doc, "save0", "codesdown"), "save0")], ["save%d", ["save>save0"], ["save0.picc=65535"]]);
  throws("a wrapped block is not repeated this way", () => toRepeater(adoptPage(base, 0), 0, "edit", ctx), /only a block the editor draws/);
  throws("a repeater is one already", () => toRepeater(made.doc, P, "btn%d", ctx), /repeated already/);
});

// ---- picture ids that move under the blocks ----------------------------------------

/** What the server's "close the gaps" does: the free ids go, every picture after one moves down, attributes follow. */
function compacted(doc: Doc, pictures: Picture[]): { doc: Doc; pictures: Picture[]; moves: { from: number; to: number }[]; gone: number[] } {
  const kept = pictures.filter((p) => !p.free);
  const moves = kept.map((p, to) => ({ from: p.id, to })).filter((m) => m.from !== m.to);
  const target = new Map(moves.map((m) => [m.from, m.to]));
  const pages = doc.pages.map((page) => ({
    ...page,
    components: page.components.map((c) => ({
      ...c,
      attributes: c.attributes.map((a) => (a.kind === "int" && /^(b?pic|ppic|picc)\d*$/.test(a.name) && target.has(a.value) ? { ...a, value: target.get(a.value)! } : a)),
    })),
  }));
  return { doc: { ...doc, pages }, pictures: kept.map((p, id) => ({ ...p, id })), moves, gone: pictures.filter((p) => p.free).map((p) => p.id) };
}

async function closingGaps() {
  let doc = addBlock(base, P, button("save", { look: { label: "Save" } }), { x: 10, y: 20, w: 100, h: 40 }, ctx);
  doc = addBlock(doc, P, { name: "mute", kind: "toggle", art: "sheet", parts: {}, stateBy: "touch" }, { x: 120, y: 20, w: 60, h: 40 }, ctx);
  doc = addBlock(doc, P, { name: "led", kind: "toggle", art: "own", parts: {}, stateBy: "firmware" }, { x: 200, y: 20, w: 30, h: 30 }, ctx);
  doc = addBlock(doc, Q, button("go"), { x: 10, y: 20, w: 100, h: 40 }, ctx);
  doc = adoptPage(doc, 0);
  const store = fakeStore(project.pictures);
  const saved = (await materialise(doc, ctx, store.io)).doc;
  equal("as saved: pictures 4 to 9", [readPageBlocks(saved.pages[P]).record.sheets, block(saved, "led")?.pictures, readPageBlocks(saved.pages[Q]).record.sheets], [{ normal: 4, lit: 5 }, { normal: 6, on: 7 }, { normal: 8, lit: 9 }]);
  // Picture 1 (the user's) was deleted: its id is free. Closing the gap moves 2 → 1 … 9 → 8.
  const withGap = store.pictures().map((p) => (p.id === 1 ? { ...p, free: true, fileName: "_free.png", width: 1, height: 1 } : p));
  const after = compacted(saved, withGap);
  equal("what moves", [after.moves.length, after.moves[0], after.gone], [8, { from: 2, to: 1 }, [1]]);
  const there = context(project, after.pictures);

  // Without following: no block may draw over a picture that is another's by now.
  const blind = planPictures(after.doc, there);
  const owner = (fileName: string | undefined) => fileName?.replace(/[^.]+\.png$/, "");
  check("unfollowed, no remembered id is trusted: a block replaces nothing but a picture that carries its own name", blind.jobs.every((j) => j.replaceId === null || owner(after.pictures[j.replaceId].fileName) === owner(j.fileName)), blind.jobs.map((j) => [j.fileName, j.replaceId]));
  check("most are added anew", blind.jobs.filter((j) => j.replaceId === null).length >= 5, blind.jobs.map((j) => j.replaceId));
  check("and the user is told why", blind.notes.length === 6 && blind.notes.every((n) => /is the picture of something else by now|no longer exists/.test(n)), blind.notes);

  const followed = renumberPictures(after.doc, after.moves, after.gone);
  assertIdsStable(after.doc, followed);
  equal("the page records follow", [readPageBlocks(followed.pages[P]).record.sheets, block(followed, "led")?.pictures, readPageBlocks(followed.pages[Q]).record.sheets], [{ normal: 3, lit: 4 }, { normal: 5, on: 6 }, { normal: 7, lit: 8 }]);
  equal("the generated code follows", [genBody(code(followed, "save", "codesdown"), "save"), genBody(code(followed, "mute", "codesdown"), "mute")], [["save.picc=4"], ["if(mute.picc==3)", "{", "  mute.picc=4", "}else", "{", "  mute.picc=3", "}"]]);
  equal("wrapped blocks follow their pictures too", [block(followed, "edit", 0)?.pictures, block(followed, "r%d", 0)?.pictures], [{ normal: 1, pressed: 2 }, { normal: 1, on: 2 }]);
  equal("code the user wrote is not rewritten", [code(followed, "edit", "codesdown", 0), checkBlock(followed, 0, "edit", there)?.state], ["edit.picc=3", "detached"]);
  equal("the drawn blocks are in step", [...checkPage(followed, P, there), ...checkPage(followed, Q, there)].map((s) => s.state), ["ok", "ok", "ok", "ok"]);
  const plan = planPictures(followed, there);
  equal("and the next save draws nothing", plan.jobs.map((j) => [j.replaceId, j.upToDate]), [[3, true], [4, true], [5, true], [6, true], [7, true], [8, true]]);
  const store2 = fakeStore(after.pictures);
  const again = await materialise(followed, there, store2.io);
  check("nothing is uploaded and nothing changes", again.put.length === 0 && again.doc === followed, again.put);
  equal("moves that touch nothing change nothing", renumberPictures(base, after.moves, after.gone), base);

  // A block that remembered an id that was free forgets it rather than taking what has that number now.
  const lost: Doc = { ...saved, pages: saved.pages.map((p, i) => (i === P ? { ...p, components: p.components.map((c, k) => (k === 0 ? withEventCode(c, c.events[0].section, c.events[0].code.replace('"normal":6', '"normal":1')) : c)) } : p)) };
  equal("(a block that remembers the free id 1)", block(lost, "led")?.pictures, { normal: 1, on: 7 });
  equal("an id that was free is forgotten, not followed", block(renumberPictures(compacted(lost, withGap).doc, after.moves, after.gone), "led")?.pictures, { on: 6 });
}

async function notAnothersPicture() {
  let doc = addBlock(base, P, button("save"), { x: 10, y: 20, w: 100, h: 40 }, ctx);
  const store = fakeStore(project.pictures);
  doc = (await materialise(doc, ctx, store.io)).doc;
  // A copy of the page remembers the first page's sheets, as its marker lines were copied with it.
  const copied: Doc = { ...doc, pages: [...doc.pages, copyOfPage(doc, doc.pages[P])] };
  const C = copied.pages.length - 1;
  equal("the copy's record names the first page's sheets", readPageBlocks(copied.pages[C]).record.sheets, { normal: 4, lit: 5 });
  const relooked = updateBlock(copied, C, "save", { look: { label: "Other" } }, context(project, store.pictures()));
  const plan = planPictures(relooked, context(project, store.pictures()));
  equal("the copy's sheets are new pictures; the first page's are its own", plan.jobs.map((j) => [j.key, j.replaceId, j.upToDate]), [["page0/sheet/normal", 4, true], ["page0/sheet/lit", 5, true], [`${copied.pages[C].name}/sheet/normal`, null, false], [`${copied.pages[C].name}/sheet/lit`, null, false]]);
  const made = await materialise(relooked, context(project, store.pictures()), store.io);
  equal("so the copy gets 6 and 7 and the first page keeps 4 and 5", [readPageBlocks(made.doc.pages[P]).record.sheets, readPageBlocks(made.doc.pages[C]).record.sheets, intAttr(comp(made.doc, "save", C)!, "picc")], [{ normal: 4, lit: 5 }, { normal: 6, lit: 7 }, 6]);
  // Two records of one page that name the same id: one picture is replaced once.
  const twice: Doc = { ...doc, pages: doc.pages.map((p, i) => (i === P ? { ...p, components: p.components.map((c, k) => (k === 0 ? withEventCode(c, c.events[0].section, c.events[0].code.replace('"lit":5', '"lit":4')) : c)) } : p)) };
  const both = planPictures(updateBlock(twice, P, "save", { look: { label: "X" } }, context(project, store.pictures())), context(project, store.pictures()));
  // The second claim on picture 4 gets a new picture (its own old one, 5, is still named by the block's code).
  equal("no picture is replaced twice", both.jobs.slice(0, 2).map((j) => j.replaceId), [4, null]);
}

// ---- the page record ----------------------------------------------------------------

const pageCode = (doc: Doc, page: number) => doc.pages[page].components[0].events[0].code;

async function pageRecords() {
  // The real main page shows the user's picture 2. A block on its sheets makes the page remember that.
  const added = addBlock(base, 0, button("extra", { look: { label: "New" } }), { x: 200, y: 230, w: 80, h: 30 }, ctx);
  equal("a block on the sheets: the page remembers its own art", pageCode(added, 0).split("\n")[0], '//@page {"backdrop":{"lit":2,"normal":2}}');
  const gone = deleteBlock(added, 0, "extra", ctx);
  assertIdsStable(added, gone, { deleted: ["main.extra"] });
  equal("deleting the last one takes the record away: the page's code is what it was", [pageCode(gone, 0), gone.pages[0].components[0]], [pageCode(base, 0), base.pages[0].components[0]]);
  const kept = deleteBlock(added, 0, "extra", ctx, { keepParts: true });
  equal("also when its components are kept", [pageCode(kept, 0), names(kept, 0).includes("extra")], [pageCode(base, 0), true]);
  // Another block still on the sheets: the record stays.
  const two = addBlock(added, 0, button("more"), { x: 300, y: 230, w: 80, h: 30 }, ctx);
  equal("while a block is on the sheets the record stays", readPageBlocks(deleteBlock(two, 0, "extra", ctx).pages[0]).record, { backdrop: { normal: 2, lit: 2 } });
  equal("a block with pictures of its own never wrote one", pageCode(addBlock(base, 0, button("own", { art: "own" }), { x: 200, y: 230, w: 80, h: 30 }, ctx), 0).split("\n")[0].startsWith("//@block own"), true);
  equal("wrapped blocks need none", readPageBlocks(adoptPage(base, 0).pages[0]).record.backdrop, undefined);
  equal("moving the last one to pictures of its own drops it too", readPageBlocks(updateBlock(added, 0, "extra", { art: "own" }, ctx).pages[0]).record, {});

  // After a save the page shows its normal sheet; when the last block goes it shows the user's picture again.
  const store = fakeStore(project.pictures);
  const saved = (await materialise(added, ctx, store.io)).doc;
  const now = () => context(project, store.pictures());
  equal("saved: the page shows sheet 4 over picture 2", [intAttr(saved.pages[0].components[0], "pic"), readPageBlocks(saved.pages[0]).record], [4, { backdrop: { normal: 2, lit: 2 }, sheets: { normal: 4, lit: 5 } }]);
  const after = deleteBlock(saved, 0, "extra", now());
  equal("the last block deleted: the user's picture again, no record", [intAttr(after.pages[0].components[0], "pic"), intAttr(after.pages[0].components[0], "sta"), pageCode(after, 0)], [2, 2, pageCode(base, 0)]);
  equal("its sheets are nobody's now", planPictures(after, now()).unused, [4, 5]);
  // Kept as components, its crop still shows the sheet, so the page stays as it looks.
  const loose = deleteBlock(saved, 0, "extra", now(), { keepParts: true });
  equal("dropped but kept: the page keeps showing the sheet its component crops", [intAttr(loose.pages[0].components[0], "pic"), intAttr(comp(loose, "extra", 0)!, "picc"), pageCode(loose, 0)], [4, 4, pageCode(base, 0)]);
  // A block added again takes the page's old sheets, so their ids stay what the firmware may know.
  const back = addBlock(after, 0, button("again"), { x: 200, y: 230, w: 80, h: 30 }, now());
  const made = await materialise(back, now(), store.io);
  equal("a block added later gets the same sheet ids", [made.put.map((p) => [p.id, p.replaced]), readPageBlocks(made.doc.pages[0]).record.sheets, store.pictures().length], [[[4, true], [5, true]], { normal: 4, lit: 5 }, 6]);
  // …but not while a component that is nobody's block still shows the old sheet.
  const beside = addBlock(loose, 0, button("again"), { x: 300, y: 230, w: 80, h: 30 }, now());
  const store3 = fakeStore(store.pictures());
  const apart = await materialise(beside, now(), store3.io);
  equal("a sheet a kept component still shows is left alone", apart.put.map((p) => [p.id, p.replaced]), [[6, false], [7, false]]);

  // Dropped but kept while another block stays on the sheets: the kept component's sheets are left to it.
  const pair = (await materialise(addBlock(addBlock(base, 0, button("extra"), { x: 200, y: 230, w: 80, h: 30 }, ctx), 0, button("more"), { x: 300, y: 230, w: 80, h: 30 }, ctx), ctx, fakeStore(project.pictures).io)).doc;
  const store4 = fakeStore([...project.pictures, ...planPictures(pair, ctx).jobs.map((j, n) => ({ id: 4 + n, entry: "x.i", width: j.width, height: j.height, available: true, fileName: j.fileName, free: false }))]);
  const then = () => context(project, store4.pictures());
  equal("(two buttons on main's sheets 4 and 5, in step)", [readPageBlocks(pair.pages[0]).record.sheets, checkBlock(pair, 0, "more", then())?.state, planPictures(pair, then()).jobs.map((j) => j.upToDate)], [{ normal: 4, lit: 5 }, "ok", [true, true]]);
  const split = deleteBlock(pair, 0, "extra", then(), { keepParts: true });
  assertIdsStable(pair, split);
  equal("one dropped but kept: the page forgets its sheets, and shows the user's picture until the save", [readPageBlocks(split.pages[0]).record, intAttr(split.pages[0].components[0], "pic"), intAttr(comp(split, "extra", 0)!, "picc"), checkBlock(split, 0, "more", then())?.state], [{ backdrop: { normal: 2, lit: 2 } }, 2, 4, "pending"]);
  const parted = await materialise(split, then(), store4.io);
  equal("the block that remains gets sheets of its own; the old ones stay what the kept component shows", [parted.put.map((p) => [p.id, p.replaced]), intAttr(comp(parted.doc, "more", 0)!, "picc"), intAttr(comp(parted.doc, "extra", 0)!, "picc"), intAttr(parted.doc.pages[0].components[0], "pic"), store4.pictures()[4].fileName === planPictures(pair, ctx).jobs[0].fileName], [[[6, false], [7, false]], 6, 4, 6, true]);
  equal("its press still lights it with the old lit sheet", code(parted.doc, "extra", "codesdown", 0), "extra.picc=5");

  // A new page had a plain colour: that comes back.
  const fresh = (await materialise(addBlock(base, P, button("save"), { x: 10, y: 20, w: 100, h: 40 }, ctx), ctx, fakeStore(project.pictures).io)).doc;
  const plain = deleteBlock(fresh, P, "save", ctx);
  equal("a page without art of its own goes back to its colour", [intAttr(fresh.pages[P].components[0], "sta"), intAttr(plain.pages[P].components[0], "sta"), intAttr(plain.pages[P].components[0], "pic"), pageCode(plain, P)], [2, 1, 65535, ""]);

  // A file from before: a record nothing needs is taken out by the save.
  const stale: Doc = { ...base, pages: base.pages.map((p, i) => (i === 1 ? { ...p, components: p.components.map((c, k) => (k === 0 ? withEventCode(c, c.events[0].section, `//@page {"backdrop":{"lit":3,"normal":2}}\n${c.events[0].code}`) : c)) } : p)) };
  equal("(a leftover record)", readPageBlocks(stale.pages[1]).record, { backdrop: { normal: 2, lit: 3 } });
  equal("settleRecords takes a leftover record out and touches nothing else", [pageCode(settleRecords(stale), 1), settleRecords(stale).pages[1].components.slice(1) === undefined, settleRecords(base)], [pageCode(base, 1), false, base]);
  const cleaned = await materialise(stale, ctx, fakeStore(project.pictures).io);
  equal("the save does it", [pageCode(cleaned.doc, 1), cleaned.put], [pageCode(base, 1), []]);
  // A blink is something the page still needs.
  const blinking = deleteBlock(addBlock(setBlink(base, P, DEFAULT_BLINK, ctx), P, button("save"), { x: 10, y: 20, w: 100, h: 40 }, ctx), P, "save", ctx);
  equal("a page's blink stays on record", Object.keys(readPageBlocks(blinking.pages[P]).record), ["blink"]);
}

async function saving() {
  await groupAsync("pictures of pasted blocks", pastedPictures);
  await groupAsync("pictures of a renamed block", renamedPictures);
  await groupAsync("picture ids that moved (close the gaps)", closingGaps);
  await groupAsync("never another's picture", notAnothersPicture);
  await groupAsync("the page record", pageRecords);
}

void textAttr;
void saving().then(() => done("copy"));
