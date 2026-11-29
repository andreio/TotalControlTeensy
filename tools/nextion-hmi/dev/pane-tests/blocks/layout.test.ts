// Shared page layout: the three performance pages of the real project hold
// the same components at the same ids. Finding that, keeping it when a shared
// component is edited, added or deleted, and never moving an id to do so.
import { Doc, docOf, newComponent } from "@pane/document";
import { componentName, intAttr, withEventCode, withValues } from "@pane/model";
import {
  addShared,
  addSharedBlock,
  adoptPage,
  assertIdsStable,
  layoutOfPage,
  layoutStatus,
  layoutsOf,
  propagateLayouts,
  readPageBlocks,
  removeShared,
  setLayout,
  suggestLayouts,
  syncLayout,
} from "@pane/blocks";
import { check, context, done, equal, group, realProject, throws } from "./harness";

const project = realProject();
const doc = docOf(project);
const ctx = context(project);
const edit = (d: Doc, page: string, name: string, change: (c: Doc["pages"][0]["components"][0]) => Doc["pages"][0]["components"][0]): Doc => ({
  ...d,
  pages: d.pages.map((p) => (p.name === page ? { ...p, components: p.components.map((c) => (componentName(c) === name ? change(c) : c)) } : p)),
});
const at = (d: Doc, page: string, name: string) => d.pages.find((p) => p.name === page)!.components.findIndex((c) => componentName(c) === name);
const get = (d: Doc, page: string, name: string) => d.pages.find((p) => p.name === page)!.components.find((c) => componentName(c) === name)!;

const [found] = suggestLayouts(doc);

group("finding the shared layout", () => {
  equal("one group of three pages", suggestLayouts(doc).map((l) => l.pages), [["main", "performance", "performance2"]]);
  equal("29 components at the same ids", found.shared.length, 29);
  check("the buttons, tiles and blink are in it", ["edit", "pageRight", "loop0", "loop7", "pInf2", "blink_timer", "blink", "m0"].every((n) => found.shared.includes(n)));
  check("the toggles of main are not (the other pages have spares there)", !found.shared.includes("r0"));
  equal("what differs today is recorded as allowed", found.vary, { blink: ["vscope"], q13: ["x", "y"], loop0: ["txt"], loop1: ["txt"], loop2: ["txt"], pInf0: ["txt", "txt_maxl", "w"], pInf1: ["txt"], m0: ["x", "y"] });
  const status = layoutStatus(doc, found);
  check("so it is in order as it stands", status.ok, status.slots.filter((s) => s.state !== "same"));
  equal("ids are from the first page", status.slots.find((s) => s.name === "loop0")?.id, 21);
});

const laid = setLayout(doc, found.name, found);

group("recording it", () => {
  check("only the startup script changed", laid.pages === doc.pages && laid.program !== doc.program);
  check("its own lines are kept", laid.program.endsWith(doc.program));
  equal("read back", layoutsOf(laid), [found]);
  equal("found by page", layoutOfPage(laid, "performance2")?.name, "shared");
  equal("nothing more to suggest", suggestLayouts(laid), []);
  equal("removing it restores the script", setLayout(laid, found.name, null).program, doc.program);
});

group("an edit of a shared component reaches the other pages", () => {
  const moved = edit(laid, "main", "edit", (c) => withValues(c, { x: 4, w: 56 }));
  equal("first it differs", layoutStatus(moved, found).slots.find((s) => s.name === "edit")?.state, "differs");
  const carried = propagateLayouts(laid, moved);
  assertIdsStable(laid, carried);
  equal("then all three have it", ["main", "performance", "performance2"].map((p) => [intAttr(get(carried, p, "edit"), "x"), intAttr(get(carried, p, "edit"), "w")]), [[4, 56], [4, 56], [4, 56]]);
  check("in order again", layoutStatus(carried, found).ok);
  const coded = propagateLayouts(laid, edit(laid, "performance", "copy", (c) => withEventCode(c, "codesup", "copy.picc=2\nsys0=1")));
  equal("code too, from any page", ["main", "performance2"].map((p) => get(coded, p, "copy").events[1].code), ["copy.picc=2\nsys0=1", "copy.picc=2\nsys0=1"]);
  const text = propagateLayouts(laid, edit(laid, "main", "loop0", (c) => withValues(c, { txt: "ABC" })));
  equal("what may vary stays each page's own", get(text, "performance", "loop0").attributes.find((a) => a.name === "txt")?.value, get(laid, "performance", "loop0").attributes.find((a) => a.name === "txt")?.value);
  const own = propagateLayouts(laid, edit(laid, "main", "r0", (c) => withValues(c, { x: 1 })));
  check("a component that is not shared is nobody else's business", own.pages[1] === laid.pages[1]);

  // Copies that already differ are never overwritten by an edit of one of them.
  const split = edit(laid, "performance", "paste", (c) => withValues(c, { x: 99 }));
  const later = propagateLayouts(split, edit(split, "main", "paste", (c) => withValues(c, { y: 7 })));
  equal("differing copies are left alone", [intAttr(get(later, "performance", "paste"), "x"), intAttr(get(later, "performance", "paste"), "y")], [99, -1]);
  const chosen = syncLayout(later, found.name, "main", ["paste"]);
  equal("until one page is chosen", [intAttr(get(chosen, "performance", "paste"), "x"), intAttr(get(chosen, "performance2", "paste"), "y")], [125, 7]);
  assertIdsStable(later, chosen);
});

group("adding to the shared part", () => {
  const entry = ctx.catalog.components.find((c) => c.typeName === "hotspot")!;
  const added = addShared(laid, found.name, newComponent(entry, "help", { x: 440, y: 230, w: 40, h: 40 }), ctx);
  assertIdsStable(laid, added);
  equal("the same new id on all three pages", ["main", "performance", "performance2"].map((p) => at(added, p, "help")), [40, 40, 40]);
  equal("the shorter pages got a free id first", ["performance", "performance2"].map((p) => componentName(added.pages.find((x) => x.name === p)!.components[39])), ["_free39", "_free39"]);
  check("and it belongs to the layout", layoutsOf(added)[0].shared.includes("help") && layoutStatus(added, layoutsOf(added)[0]).ok);
  throws("a name one page has already", () => addShared(laid, found.name, newComponent(entry, "r0"), ctx), /main already has a component called r0/);

  const block = addSharedBlock(laid, found.name, { name: "undo", kind: "button", art: "sheet", parts: {}, look: { label: "Undo" } }, { x: 300, y: 230, w: 60, h: 30 }, ctx);
  assertIdsStable(laid, block);
  equal("a block: same id everywhere", ["main", "performance", "performance2"].map((p) => at(block, p, "undo")), [40, 40, 40]);
  equal("and recorded on each page", ["main", "performance", "performance2"].map((p) => readPageBlocks(block.pages.find((x) => x.name === p)!).blocks.map((b) => b.name)), [["undo"], ["undo"], ["undo"]]);
  check("shared", layoutsOf(block)[0].shared.includes("undo"));
});

group("deleting from the shared part", () => {
  const removed = removeShared(laid, found.name, "q13", ctx);
  assertIdsStable(laid, removed, { deleted: ["main.q13", "performance.q13", "performance2.q13"] });
  equal("a free id on every page", ["main", "performance", "performance2"].map((p) => componentName(removed.pages.find((x) => x.name === p)!.components[16])), ["_free16", "_free16", "_free16"]);
  equal("loop0 is still id 21 everywhere", ["main", "performance", "performance2"].map((p) => at(removed, p, "loop0")), [21, 21, 21]);
  check("no longer in the layout", !layoutsOf(removed)[0].shared.includes("q13") && layoutStatus(removed, layoutsOf(removed)[0]).ok);
});

group("a page that fell out of line", () => {
  const broken: Doc = { ...laid, pages: laid.pages.map((p) => (p.name === "performance" ? { ...p, components: p.components.filter((c) => componentName(c) !== "copy") } : p)) };
  const status = layoutStatus(broken, found);
  check("is reported", !status.ok);
  equal("what is missing", status.slots.find((s) => s.name === "copy")?.state, "missing");
  equal("and what slid to another id", [status.slots.find((s) => s.name === "paste")?.state, status.slots.find((s) => s.name === "paste")?.differences], ["misplaced", ["paste is id 5 on main and id 4 on performance"]]);
  check("syncing does not move anything", syncLayout(broken, found.name, "main").pages[1].components.length === 38);
});

group("blocks of shared parts travel with the layout", () => {
  const adopted = adoptPage(laid, 0);
  const synced = syncLayout(adopted, found.name, "main");
  assertIdsStable(adopted, synced);
  equal("the other pages get the blocks made only of shared parts", readPageBlocks(synced.pages[1]).blocks.map((b) => b.name), ["edit", "copy", "paste", "bankUp", "bankDown", "pageLeft", "pageRight", "q7", "q13", "loop%d", "pInf%d", "m0"]);
  check("not the toggles, which only main has", !readPageBlocks(synced.pages[1]).blocks.some((b) => b.name === "r%d"));
  check("their components were not changed by it", synced.pages[1].components.every((c, i) => i === 0 || c === adopted.pages[1].components[i]));
});

done("layout");
