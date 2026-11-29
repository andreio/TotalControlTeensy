// Adopting the real project: its components become blocks without changing,
// the hand-written blink code is recognised, and what the firmware uses of
// each block comes out in the firmware's terms.
import { docOf } from "@pane/document";
import { componentName, withEventCode, withValues } from "@pane/model";
import {
  adoptBlock,
  adoptPage,
  assertIdsStable,
  blinkCode,
  blockOfComponent,
  checkBlock,
  checkPage,
  deleteBlock,
  pageInterface,
  parseBlink,
  readPageBlocks,
  regenerateBlink,
  setPictureIds,
  suggestBlocks,
  updateBlock,
  wrapSpec,
  writePageBlocks,
} from "@pane/blocks";
import type { Doc } from "@pane/document";
import { check, context, done, equal, FIRMWARE, group, realProject, throws } from "./harness";

const project = realProject();
const doc = docOf(project);
const ctx = context(project);
const main = doc.pages[0];

const edit = (d: Doc, page: number, name: string, change: (c: Doc["pages"][0]["components"][0]) => Doc["pages"][0]["components"][0]): Doc => ({
  ...d,
  pages: d.pages.map((p, i) => (i === page ? { ...p, components: p.components.map((c) => (componentName(c) === name ? change(c) : c)) } : p)),
});

group("suggestions for main", () => {
  const found = suggestBlocks(doc, 0, FIRMWARE);
  const by = new Map(found.blocks.map((s) => [s.spec.name, s]));
  equal("which blocks", found.blocks.map((s) => `${s.spec.name}:${s.spec.kind}`), [
    "edit:button", "copy:button", "paste:button", "bankUp:button", "bankDown:button", "pageLeft:button", "pageRight:button",
    "q7:button", "r%d:toggle", "q13:button", "loop%d:tile", "pInf%d:tile", "m0:button",
  ]);
  check("all wrap", found.blocks.every((s) => s.spec.art === "wrap"));
  equal("edit", by.get("edit")!.spec, {
    name: "edit", kind: "button", art: "wrap", parts: { touch: "edit", state: "edit" }, pictures: { normal: 2, pressed: 3 }, report: "both",
  });
  equal("r0 … r8 is one toggle the firmware lights", by.get("r%d")!.spec, {
    name: "r%d", kind: "toggle", art: "wrap", parts: { touch: "r%d", state: "r%d" }, repeat: { count: 9 },
    pictures: { normal: 2, on: 3 }, report: "both", stateBy: "firmware", firmware: ["state"],
  });
  equal("its components", by.get("r%d")!.components, ["r0", "r1", "r2", "r3", "r4", "r5", "r6", "r7", "r8"]);
  equal("loop0 … loop7 is one tile with live text that blinks", by.get("loop%d")!.spec, {
    name: "loop%d", kind: "tile", art: "wrap", parts: { label: "loop%d", touch: "loop%d" }, repeat: { count: 8 },
    look: { labelLive: true }, report: "both", firmware: ["label", "blink"], textLength: 8, behaviours: { blink: { bit: 0 } },
  });
  check("the blink code is recognised as what the editor generates", found.blink?.equivalent === true);
  equal("the blink's names", found.blink?.engine, {
    timer: "blink_timer", mask: "blink", level: "aphV", test: "comp", rising: "rising", step: 13, low: 30, high: 127, rest: 127, tim: 50,
  });
  // Without the firmware's sources the lit picture comes from the page's own buttons.
  equal("the same without firmware sources", suggestBlocks(doc, 0).blocks.find((s) => s.spec.name === "r%d")!.spec.pictures, { normal: 2, on: 3 });
});

group("the blink code", () => {
  const timer = main.components.find((c) => componentName(c) === "blink_timer")!;
  const code = timer.events[0].code;
  const parsed = parseBlink(code)!;
  equal("generating it again gives the user's 90 lines", blinkCode({ ...parsed.engine, timer: "blink_timer", tim: 50 }, parsed.targets).join("\n"), code.split("\n").map((l) => l.trim()).join("\n").replace(/^(aphV|rising|loop\d)/gm, "  $1"));
  equal("line count", code.split("\n").length, 79);
  check("code that is nearly it is not", parseBlink(code.replace("loop3.aph=127", "loop3.aph=100")) === null);
  check("nor is other code", parseBlink("tap.val=1\ntap_timer_off.en=1") === null);
});

const adopted = adoptPage(doc, 0, suggestBlocks(doc, 0, FIRMWARE));

group("adopting main", () => {
  assertIdsStable(doc, adopted);
  check("ids-never-move helper passes", true);
  check("only the page's own first event changed", adopted.pages[0].components.every((c, i) => i === 0 || c === main.components[i]));
  equal("the page's attributes are the same", adopted.pages[0].components[0].attributes, main.components[0].attributes);
  check("other pages untouched", adopted.pages.every((p, i) => i === 0 || p === doc.pages[i]));
  check("startup script untouched", adopted.program === doc.program);
  const blocks = readPageBlocks(adopted.pages[0]);
  equal("13 blocks and a blink", [blocks.blocks.length, blocks.record.blink?.timer], [13, "blink_timer"]);
  equal("no problems", blocks.problems, []);
  equal("every block is what its components are", checkPage(adopted, 0, ctx).map((s) => s.state), Array(14).fill("ok"));
  check("adopting again is refused", (() => { try { adoptBlock(adopted, 0, blocks.blocks[0]); return false; } catch { return true; } })());
  equal("r3 belongs to the toggle", blockOfComponent(adopted.pages[0], "r3")?.instance.name, "r3");
  equal("as copy 3", blockOfComponent(adopted.pages[0], "r3")?.instance.index, 3);
  check("va0 belongs to nobody", blockOfComponent(adopted.pages[0], "va0") === null);
});

group("this is a toggle", () => {
  const spec = wrapSpec(main, "r0", "toggle", 3);
  equal("r0 as a toggle", spec, { name: "r0", kind: "toggle", art: "wrap", parts: { touch: "r0", state: "r0" }, pictures: { normal: 2, on: 3 }, report: "both", stateBy: "firmware", firmware: ["state"] });
  const one = adoptBlock(doc, 0, spec);
  assertIdsStable(doc, one);
  equal("r0 is still id 11", componentName(one.pages[0].components[11]), "r0");
  check("and unchanged", one.pages[0].components[11] === main.components[11]);
  equal("ok", checkBlock(one, 0, "r0", ctx)?.state, "ok");
  equal("loop0 as a tile", wrapSpec(main, "loop0", "tile").parts, { label: "loop0", touch: "loop0" });
  throws("a part that isn't there", () => adoptBlock(doc, 0, { ...spec, name: "nope", parts: { touch: "nope" } }), /no component called nope/);
  throws("a part of another block", () => adoptBlock(one, 0, { ...spec, name: "r0x", parts: { touch: "r0x", state: "r0" } }), /no component|already belongs/);
});

group("detached", () => {
  const lit = edit(adopted, 0, "r4", (c) => withValues(c, { picc: 7 }));
  const status = checkBlock(lit, 0, "r%d", ctx)!;
  equal("a toggle showing a picture that is neither state", [status.state, status.differences.length, status.differences[0].part], ["detached", 1, "r4"]);
  check("it says so in words", /r4\.picc is 7/.test(status.differences[0].text), status.differences[0].text);
  equal("a toggle the firmware has lit is fine", checkBlock(edit(adopted, 0, "r4", (c) => withValues(c, { picc: 3 })), 0, "r%d", ctx)?.state, "ok");

  const recoded = edit(adopted, 0, "edit", (c) => withEventCode(c, "codesdown", "edit.picc=1"));
  const s2 = checkBlock(recoded, 0, "edit", ctx)!;
  equal("a button whose press code changed", [s2.state, s2.differences[0].what, s2.differences[0].expected], ["detached", "code", "edit.picc=3"]);
  equal("extra code around it is fine", checkBlock(edit(adopted, 0, "edit", (c) => withEventCode(c, "codesup", "edit.picc=2 //back\npage 1")), 0, "edit", ctx)?.state, "ok");

  const gone: Doc = { ...adopted, pages: adopted.pages.map((p, i) => (i === 0 ? { ...p, components: p.components.filter((c) => componentName(c) !== "va0" && componentName(c) !== "tap_timer_off") } : p)) };
  equal("unrelated components gone: still ok", checkBlock(gone, 0, "loop%d", ctx)?.state, "ok");
  const renamed = edit(adopted, 0, "loop3", (c) => withValues(c, { objname: "preset3" }));
  const s3 = checkBlock(renamed, 0, "loop%d", ctx)!;
  equal("a part renamed elsewhere", [s3.state, s3.differences[0].text], ["broken", "loop3 no longer exists"]);

  const blinkEdited = edit(adopted, 0, "blink_timer", (c) => withEventCode(c, "codestimer", c.events[0].code.replace("aphV.val+=13", "aphV.val+=20")));
  const all = checkPage(blinkEdited, 0, ctx);
  equal("blink code changed by hand", all[all.length - 1].state, "detached");
  // Changing a block never rewrites code that is the user's now.
  const updated = updateBlock(blinkEdited, 0, "pInf%d", { behaviours: { blink: { bit: 8 } } }, ctx);
  check("and is not overwritten by a block change", updated.pages[0].components[1] === blinkEdited.pages[0].components[1]);
  assertIdsStable(blinkEdited, updated);
  const forced = regenerateBlink(updated, 0, ctx);
  equal("until asked", checkPage(forced, 0, ctx).map((s) => s.state).filter((s) => s !== "ok"), []);
  check("then it sits between //@gen lines", forced.pages[0].components[1].events[0].code.startsWith("//@gen blink\n"));
  assertIdsStable(updated, forced);
});

group("blink follows the blocks while it is the editor's", () => {
  // pInf0 … pInf2 join the blink as bits 8 to 10: the timer's code grows, between markers now.
  const more = updateBlock(adopted, 0, "pInf%d", { behaviours: { blink: { bit: 8 } } }, ctx);
  assertIdsStable(adopted, more);
  const code = more.pages[0].components[1].events[0].code;
  check("pInf2 fades with bit 10", code.includes("comp.val=blink.val&1024") && code.includes("  pInf2.aph=aphV.val"));
  equal("all ok", checkPage(more, 0, ctx).map((s) => s.state).filter((s) => s !== "ok"), []);
  check("no component was added", more.pages[0].components.length === main.components.length);
});

group("deleting an adopted block", () => {
  const kept = deleteBlock(adopted, 0, "edit", ctx);
  assertIdsStable(adopted, kept);
  check("the components stay by default", kept.pages[0].components[3] === main.components[3]);
  equal("12 blocks left", readPageBlocks(kept.pages[0]).blocks.length, 12);
  const removed = deleteBlock(adopted, 0, "r%d", ctx, { keepParts: false });
  assertIdsStable(adopted, removed, { deleted: ["r0", "r1", "r2", "r3", "r4", "r5", "r6", "r7", "r8"].map((n) => `main.${n}`) });
  equal("their ids are kept free", [11, 12, 13, 14, 15, 17, 18, 19, 20].map((i) => componentName(removed.pages[0].components[i])), [11, 12, 13, 14, 15, 17, 18, 19, 20].map((i) => `_free${i}`));
  equal("q13 is still id 16, loop0 still 21", [componentName(removed.pages[0].components[16]), componentName(removed.pages[0].components[21])], ["q13", "loop0"]);
  throws("the helper notices an unannounced delete", () => assertIdsStable(adopted, removed), /main\.r0 \(id 11\) is gone/);
});

group("the firmware interface", () => {
  const face = pageInterface(adopted, 0, FIRMWARE)!;
  const of = (part: string, what: string) => face.lines.find((l) => l.part === part && l.what === what);
  equal("page id", [face.page, face.pageId], ["main", 0]);
  equal("r3 reports as id 14, which the firmware calls L3", [of("r3", "touch")?.id, of("r3", "touch")?.firmwareName], [14, "L3"]);
  equal("r3 is lit with r3.picc=3", [of("r3", "state")?.command, of("r3", "state")?.pattern, of("r3", "state")?.used], ["r3.picc=3", "r%d.picc=%d", true]);
  check("in words", of("r3", "state")?.text === "lights up when the firmware sends r3.picc=3, goes dark with r3.picc=2", of("r3", "state")?.text);
  equal("loop2 takes text", [of("loop2", "label")?.command, of("loop2", "label")?.pattern, of("loop2", "label")?.id], ['loop2.txt="…"', 'loop%d.txt="%s"', 23]);
  check("up to 8 characters", /up to 8 characters/.test(of("loop2", "label")?.text ?? ""));
  const blink = face.lines.find((l) => l.instance === "loop5" && l.what === "blink");
  equal("loop5 blinks with bit 5", [blink?.command, blink?.part, blink?.id, blink?.used], ["blink.val=32", "blink", 2, true]);
  equal("edit reports as id 3 (EDIT)", [of("edit", "touch")?.id, of("edit", "touch")?.firmwareName, of("edit", "touch")?.text], [3, "EDIT", "reports its touch as id 3, when pressed and when released"]);
  equal("a firmware id nobody reports", face.unmatched, [{ name: "NOBODY", value: 39, component: "va0" }]);
  equal("buttons have no state for the firmware", face.lines.filter((l) => l.part === "edit").map((l) => l.what), ["touch"]);
});

group("an adopted block redrawn by the editor", () => {
  // edit and the toggles get the editor's art; they stay at their ids under their names.
  let redrawn = updateBlock(adopted, 0, "edit", { art: "sheet", look: { label: "Edit" } }, ctx);
  redrawn = updateBlock(redrawn, 0, "r%d", { art: "sheet" }, ctx);
  assertIdsStable(adopted, redrawn);
  const editNow = redrawn.pages[0].components[3];
  equal("edit is still id 3, a crop", [componentName(editNow), editNow.type], ["edit", 113]);
  equal("its own two lines became generated ones", editNow.events.map((e) => e.code), ["//@gen edit\nedit.picc=65535\n//@/gen", "//@gen edit\nedit.picc=65535\n//@/gen"]);
  equal("it shows what it showed until the pictures are made", editNow.attributes.find((a) => a.name === "picc")?.value, 2);
  equal("the page keeps its own art under the new sheets", readPageBlocks(redrawn.pages[0]).record.backdrop, { normal: 2, lit: 3 });
  equal("pending", [checkBlock(redrawn, 0, "edit", ctx)?.state, checkBlock(redrawn, 0, "r%d", ctx)?.state], ["pending", "pending"]);
  equal("no component was added", redrawn.pages[0].components.length, main.components.length);
  equal("copy, still wrapped, is untouched", redrawn.pages[0].components[4], main.components[4]);
  // Once the sheets exist (say pictures 4 and 5) the firmware's literal 3 no longer lights r3.
  const made = setPictureIds(redrawn, 0, { sheets: { normal: 4, lit: 5 } }, ctx);
  assertIdsStable(redrawn, made);
  const line = pageInterface(made, 0, FIRMWARE)!.lines.find((l) => l.part === "r3" && l.what === "state")!;
  equal("r3 is lit with the new sheet now", [line.command, line.on, line.off], ["r3.picc=5", 5, 4]);
  equal("and the firmware line that has to change is named", line.problem, "rack.cpp:8 sends r%d.picc=%d with 3 or 2; this block is lit with 5 and dark with 4");
  check("while it was wrapped there was no such problem", pageInterface(adopted, 0, FIRMWARE)!.lines.every((l) => l.problem === undefined));
});

group("saving twice changes nothing", () => {
  const blocks = readPageBlocks(adopted.pages[0]);
  check("same page object", writePageBlocks(adopted.pages[0], blocks) === adopted.pages[0]);
});

done("adopt");
