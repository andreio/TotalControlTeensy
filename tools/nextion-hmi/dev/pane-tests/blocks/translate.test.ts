// Translation: what each kind of drawn block becomes, behaviours, detached
// blocks, deleting, and making pictures at save time (with a fake renderer
// and a fake picture store). Every operation is followed by the
// ids-never-move check.
import type { DisplayComponent } from "@pane/api";
import { Doc, docOf, newPage } from "@pane/document";
import { componentName, intAttr, rectOf, textAttr, TYPE, withValues } from "@pane/model";
import {
  addBlock,
  adoptPage,
  assertIdsStable,
  BlockSpec,
  blinkCode,
  blinkTargets,
  checkBlock,
  checkPage,
  DEFAULT_BLINK,
  deleteBlock,
  genBody,
  idViolations,
  instancesOf,
  materialise,
  moveBlock,
  pageInterface,
  pictureIdViolations,
  planPictures,
  readPageBlocks,
  regenerateBlock,
  setBlink,
  updateBlock,
  userCode,
} from "@pane/blocks";
import { check, context, done, equal, fakeStore, group, groupAsync, realProject, throws } from "./harness";

const project = realProject();
const real = docOf(project);
const ctx = context(project);
// A new empty page at the end of the real project: page index 4.
const base: Doc = { ...real, pages: [...real.pages, newPage(real, ctx.catalog, "blank")] };
const P = 4;

const comp = (doc: Doc, name: string): DisplayComponent | undefined =>
  doc.pages[P].components.find((c) => componentName(c) === name);
const code = (doc: Doc, name: string, section: string) => comp(doc, name)?.events.find((e) => e.section === section)?.code ?? "";
const names = (doc: Doc) => doc.pages[P].components.slice(1).map(componentName);
const step = (before: Doc, after: Doc, deleted?: string[]) => {
  assertIdsStable(before, after, { deleted: deleted?.map((n) => `${before.pages[P].name}.${n}`) });
  return after;
};
const button = (name: string, extra: Partial<BlockSpec> = {}): BlockSpec => ({ name, kind: "button", art: "sheet", parts: {}, ...extra });

group("a sheet button", () => {
  const doc = step(base, addBlock(base, P, button("save", { look: { label: "Save" } }), { x: 10, y: 20, w: 100, h: 40 }, ctx));
  const c = comp(doc, "save")!;
  equal("is one crop", [names(doc), c.type], [["save"], TYPE.CROP]);
  equal("at its box", rectOf(c), { x: 10, y: 20, w: 100, h: 40 });
  equal("reports press and release", intAttr(c, "sendkey"), 3);
  equal("parts", readPageBlocks(doc.pages[P]).blocks[0].parts, { touch: "save", state: "save" });
  equal("press code between markers, picture still to come", code(doc, "save", "codesdown"), "//@gen save\nsave.picc=65535\n//@/gen");
  equal("pending until the pictures are made", checkBlock(doc, P, "save", ctx)?.state, "pending");
  throws("a second one of that name", () => addBlock(doc, P, button("save"), { x: 0, y: 0, w: 10, h: 10 }, ctx), /already has a component called save/);
  throws("a name that is too long", () => addBlock(doc, P, button("a_very_long_name"), { x: 0, y: 0, w: 10, h: 10 }, ctx), /longer than 14/);
  throws("wrap is for adoptBlock", () => addBlock(doc, P, button("x", { art: "wrap" }), { x: 0, y: 0, w: 10, h: 10 }, ctx), /adoptBlock/);
  throws("a kind that can't be drawn yet", () => addBlock(doc, P, { ...button("x"), kind: "pager" }, { x: 0, y: 0, w: 10, h: 10 }, ctx), /can't be drawn yet/);
});

group("live labels", () => {
  const centred = step(base, addBlock(base, P, button("ok", { look: { label: "OK", labelLive: true }, font: 8 }), { x: 0, y: 0, w: 80, h: 40 }, ctx));
  const t = comp(centred, "ok")!;
  equal("centred: one text with a crop background", [names(centred), t.type, intAttr(t, "sta"), textAttr(t, "txt"), intAttr(t, "xcen"), intAttr(t, "font"), intAttr(t, "pco")], [["ok"], TYPE.TEXT, 0, "OK", 1, 8, 65535]);
  equal("which is touch, state and label", readPageBlocks(centred.pages[P]).blocks[0].parts, { touch: "ok", state: "ok", label: "ok" });
  equal("font picked by size when not given", intAttr(comp(addBlock(base, P, button("ok", { look: { labelLive: true } }), { x: 0, y: 0, w: 80, h: 40 }, ctx), "ok")!, "font"), 8);

  const beside = step(base, addBlock(base, P, button("go", { look: { label: "Go", labelLive: true, icon: "play", layout: "inline" } }), { x: 100, y: 50, w: 120, h: 40 }, ctx));
  equal("beside an icon: art, text over the label area, hotspot on top", doc3(beside), [["goA", TYPE.CROP], ["goT", TYPE.TEXT], ["go", TYPE.HOTSPOT]]);
  equal("the label sits in its box", rectOf(comp(beside, "goT")!), { x: 140, y: 54, w: 76, h: 32 });
  equal("left aligned", intAttr(comp(beside, "goT")!, "xcen"), 0);
  equal("the hotspot is a pixel larger than the art (two equal boxes make the compiler warn)", rectOf(comp(beside, "go")!), { x: 99, y: 49, w: 122, h: 42 });
  equal("the hotspot reports, the others don't", ["go", "goA", "goT"].map((n) => intAttr(comp(beside, n)!, "sendkey")), [3, 0, 0]);
  equal("pressing lights art and label", genBody(code(beside, "go", "codesdown"), "go"), ["goA.picc=65535", "goT.picc=65535"]);
  equal("parts", readPageBlocks(beside.pages[P]).blocks[0].parts, { touch: "go", art: "goA", state: "goA", label: "goT" });
});
function doc3(doc: Doc) {
  return doc.pages[P].components.slice(1).map((c) => [componentName(c), c.type]);
}

group("blocks with pictures of their own", () => {
  const at = { x: 5, y: 5, w: 90, h: 30 };
  const own = (kind: BlockSpec["kind"], extra: Partial<BlockSpec> = {}) => {
    const doc = step(base, addBlock(base, P, { name: "x", kind, art: "own", parts: {}, ...extra }, at, ctx));
    return { doc, c: comp(doc, "x")! };
  };
  const b = own("button", { look: { label: "Hi", labelLive: true } });
  equal("button: a Button showing pictures", [b.c.type, intAttr(b.c, "sta"), textAttr(b.c, "txt"), intAttr(b.c, "pic")], [TYPE.BUTTON, 2, "Hi", 65535]);
  equal("with no code: the display shows the pressed picture itself", code(b.doc, "x", "codesdown"), "");
  equal("baked label: empty text", textAttr(own("button", { look: { label: "Hi" } }).c, "txt"), "");
  equal("toggle by touch: a dual-state button", own("toggle").c.type, TYPE.DUAL_STATE_BUTTON);
  equal("toggle by firmware: a Picture", own("toggle", { stateBy: "firmware" }).c.type, TYPE.PICTURE);
  equal("a toggle that is on at first", intAttr(own("toggle", { value: 1 }).c, "val"), 1);
  equal("toggle by firmware with live label: a Text over a picture", [own("toggle", { stateBy: "firmware", look: { labelLive: true } }).c.type, intAttr(own("toggle", { stateBy: "firmware", look: { labelLive: true } }).c, "sta")], [TYPE.TEXT, 2]);
  equal("tile with live text: a Text over a picture", own("tile", { look: { labelLive: true } }).c.type, TYPE.TEXT);
  equal("banner: not touchable", intAttr(own("banner", { look: { labelLive: true } }).c, "sendkey"), 0);
  const m = own("meter");
  equal("meter: a progress bar of two pictures", [m.c.type, intAttr(m.c, "sta")], [TYPE.PROGRESS_BAR, 1]);
  equal("a sheet meter gets own pictures too", comp(addBlock(base, P, { name: "x", kind: "meter", art: "sheet", parts: {} }, at, ctx), "x")!.type, TYPE.PROGRESS_BAR);
  equal("and needs an empty and a full one", planPictures(m.doc, ctx).jobs.map((j) => [j.key, j.ops[0].op === "block" && j.ops[0].request.value]), [["page0/x/normal", 0], ["page0/x/on", 1]]);
});

group("kinds made of pieces", () => {
  const stepper = step(base, addBlock(base, P, { name: "gain", kind: "stepper", art: "sheet", parts: {}, look: { label: "0" }, font: 8 }, { x: 10, y: 10, w: 140, h: 40 }, ctx));
  equal("a stepper: its body, minus, plus and the live value", doc3(stepper), [["gain", TYPE.CROP], ["gainM", TYPE.CROP], ["gainP", TYPE.CROP], ["gainT", TYPE.TEXT]]);
  equal("parts by what they are", readPageBlocks(stepper.pages[P]).blocks[0].parts, { art: "gain", minus: "gainM", plus: "gainP", label: "gainT" });
  equal("where the art code says", ["gainM", "gainP", "gainT"].map((n) => rectOf(comp(stepper, n)!)), [{ x: 10, y: 10, w: 40, h: 40 }, { x: 110, y: 10, w: 40, h: 40 }, { x: 50, y: 12, w: 60, h: 36 }]);
  equal("only the pieces report", ["gain", "gainM", "gainP", "gainT"].map((n) => intAttr(comp(stepper, n)!, "sendkey")), [0, 3, 3, 0]);
  equal("each piece has its pressed look", [genBody(code(stepper, "gainP", "codesdown"), "gain"), genBody(code(stepper, "gainP", "codesup"), "gain")], [["gainP.picc=65535"], ["gainP.picc=65535"]]);
  equal("the lit sheet shows every piece pressed", planPictures(stepper, ctx).jobs[1].ops.map((o) => (o.op === "block" ? [o.request.state, o.request.value] : o.op)), ["backdrop", ["pressed", undefined]]);
  equal("own art is not for these: still the sheets", comp(addBlock(base, P, { name: "g", kind: "stepper", art: "own", parts: {} }, { x: 0, y: 0, w: 120, h: 30 }, ctx), "g")!.type, TYPE.CROP);

  const seg = step(base, addBlock(base, P, { name: "mode", kind: "segmented", art: "sheet", parts: {}, look: { options: ["A", "B", "C"] } }, { x: 0, y: 60, w: 150, h: 30 }, ctx));
  equal("segments", names(seg), ["mode", "modeS0", "modeS1", "modeS2"]);
  equal("touching one lights it and puts the others out", genBody(code(seg, "modeS1", "codesdown"), "mode"), ["modeS0.picc=65535", "modeS2.picc=65535", "modeS1.picc=65535"]);
  equal("drawn with none chosen on the normal sheet and all on the lit one", planPictures(seg, ctx).jobs.map((j) => j.ops.map((o) => (o.op === "block" ? [o.request.state, o.request.value ?? null] : o.op))[1]), [["normal", -1], ["on", null]]);
  const fewer = step(seg, updateBlock(seg, P, "mode", (s) => ({ ...s, look: { options: ["A", "B"] } }), ctx), ["modeS2"]);
  equal("one option less: its piece goes, the others are resized", [names(fewer), rectOf(comp(fewer, "modeS1")!)], [["mode", "modeS0", "modeS1"], { x: 75, y: 60, w: 75, h: 30 }]);
  const whole = step(base, addBlock(base, P, { name: "one", kind: "segmented", art: "sheet", parts: {}, look: { options: ["A"] } }, { x: 0, y: 0, w: 60, h: 30 }, ctx));
  equal("a piece as large as the block is a pixel narrower (equal boxes make the compiler warn)", rectOf(comp(whole, "oneS0")!), { x: 0, y: 0, w: 59, h: 30 });

  const header = step(base, addBlock(base, P, { name: "top", kind: "header", art: "sheet", parts: {}, look: { label: "Total Control", options: ["Bank", "Tempo"] }, font: 8 }, { x: 0, y: 0, w: 480, h: 24 }, ctx));
  equal("a header: its body and a live text per field", [doc3(header), readPageBlocks(header.pages[P]).blocks[0].parts], [[["top", TYPE.CROP], ["topF0", TYPE.TEXT], ["topF1", TYPE.TEXT]], { art: "top", field0: "topF0", field1: "topF1" }]);
  equal("which the firmware fills", pageInterface(header, P)!.lines.map((l) => [l.part, l.what, l.command]), [["topF0", "label", 'topF0.txt="…"'], ["topF1", "label", 'topF1.txt="…"']]);
  const narrow = addBlock(base, P, { name: "t", kind: "header", art: "sheet", parts: {}, look: { options: ["A", "B", "C", "D", "E"] } }, { x: 0, y: 0, w: 30, h: 24 }, ctx);
  equal("fields the art has no room for get no component (the editor refuses a width under 2)", names(narrow), ["t"]);
  throws("nor is a block smaller than 4 by 4", () => addBlock(base, P, button("tiny"), { x: 0, y: 0, w: 3, h: 20 }, ctx), /at least 4 by 4/);
  equal("a stepper reports minus and plus", pageInterface(stepper, P)!.lines.filter((l) => l.what === "touch").map((l) => l.text), ["minus: reports its touch as id 2, when pressed and when released", "plus: reports its touch as id 3, when pressed and when released"]);
});

group("a field opens a keyboard", () => {
  const doc = step(base, addBlock(base, P, { name: "nameIn", kind: "field", art: "sheet", parts: {}, look: { labelLive: true } }, { x: 0, y: 0, w: 200, h: 30 }, ctx));
  const c = comp(doc, "nameIn")!;
  equal("text bound to the keyboard, global", [c.type, intAttr(c, "key"), intAttr(c, "vscope")], [TYPE.TEXT, 1, 1]);
  equal("keybdA was there already: no page added", doc.pages.length, base.pages.length);
  const without: Doc = { ...base, pages: base.pages.filter((p) => p.name !== "keybdA") };
  const added = addBlock(without, 3, { name: "nameIn", kind: "field", art: "sheet", parts: {}, look: { labelLive: true } }, { x: 0, y: 0, w: 200, h: 30 }, ctx);
  assertIdsStable(without, added);
  equal("else the keyboard page is added at the end", added.pages.map((p) => p.name), ["main", "performance", "performance2", "page0", "keybdA"]);
  equal("numeric keyboard on request", intAttr(comp(addBlock(base, P, { name: "n", kind: "field", art: "sheet", parts: {}, look: { labelLive: true }, keyboard: "keybdB" }, { x: 0, y: 0, w: 99, h: 30 }, ctx), "n")!, "key"), 2);
});

group("a grid of tiles with blink", () => {
  const spec: BlockSpec = { name: "slot%d", kind: "tile", art: "sheet", parts: {}, look: { labelLive: true }, repeat: { count: 8, cols: 4, gapX: 4, gapY: 6 }, behaviours: { blink: { bit: 0 } }, firmware: ["label", "blink"] };
  const withBlink = step(base, setBlink(base, P, DEFAULT_BLINK, ctx));
  equal("the blink's timer and variables are appended", names(withBlink), ["blink", "aphV", "comp", "rising", "blink_timer"]);
  equal("with nothing to blink yet", genBody(code(withBlink, "blink_timer", "codestimer"), "blink"), blinkCode(DEFAULT_BLINK, []));
  const doc = step(withBlink, addBlock(withBlink, P, spec, { x: 8, y: 60, w: 112, h: 40 }, ctx));
  equal("eight texts", names(doc).slice(5), ["slot0", "slot1", "slot2", "slot3", "slot4", "slot5", "slot6", "slot7"]);
  equal("laid out four to a row", ["slot1", "slot4", "slot7"].map((n) => rectOf(comp(doc, n)!)), [{ x: 124, y: 60, w: 112, h: 40 }, { x: 8, y: 106, w: 112, h: 40 }, { x: 356, y: 106, w: 112, h: 40 }]);
  equal("names with numbers", instancesOf(readPageBlocks(doc.pages[P]).blocks[0]).map((i) => i.name).join(), "slot0,slot1,slot2,slot3,slot4,slot5,slot6,slot7");
  equal("the timer fades each by its bit", genBody(code(doc, "blink_timer", "codestimer"), "blink"), blinkCode(DEFAULT_BLINK, blinkTargets(doc.pages[P])));
  check("slot5 by bit 5", code(doc, "blink_timer", "codestimer").includes("comp.val=blink.val&32\nif(comp.val==32)\n{\n  slot5.aph=aphV.val"));
  equal("all pending or ok", checkPage(doc, P, ctx).map((s) => s.state), ["pending", "ok"]);

  const moved = step(doc, moveBlock(doc, P, "slot%d", { x: 0, y: 100, w: 100, h: 30 }, ctx));
  equal("moving the first moves the grid", ["slot0", "slot5"].map((n) => rectOf(comp(moved, n)!)), [{ x: 0, y: 100, w: 100, h: 30 }, { x: 104, y: 136, w: 100, h: 30 }]);

  const fewer = step(doc, updateBlock(doc, P, "slot%d", (s) => ({ ...s, repeat: { ...s.repeat!, count: 6 } }), ctx), ["slot6", "slot7"]);
  equal("fewer copies: the last ones go (they were last on the page)", names(fewer).slice(5), ["slot0", "slot1", "slot2", "slot3", "slot4", "slot5"]);
  check("and stop blinking", !code(fewer, "blink_timer", "codestimer").includes("slot6"));
  const more = step(fewer, updateBlock(fewer, P, "slot%d", (s) => ({ ...s, repeat: { ...s.repeat!, count: 7 } }), ctx));
  equal("one more is appended", names(more)[11], "slot6");

  const dragged: Doc = { ...doc, pages: doc.pages.map((p, i) => (i === P ? { ...p, components: p.components.map((c) => (componentName(c) === "slot2" ? withValues(c, { x: 300 }) : c)) } : p)) };
  const status = checkBlock(dragged, P, "slot%d", ctx)!;
  equal("a copy dragged out of the grid elsewhere: detached", [status.state, status.differences.map((d) => d.text)], ["detached", ["slot2.x is 300, the block puts it at 240"]]);
  const relooked = updateBlock(dragged, P, "slot%d", (s) => ({ ...s, look: { ...s.look, label: "new" } }), ctx);
  equal("changing the block then leaves the components alone", [rectOf(comp(relooked, "slot2")!).x, textAttr(comp(relooked, "slot0")!, "txt")], [300, ""]);
  equal("but remembers the change", readPageBlocks(relooked.pages[P]).blocks[0].look?.label, "new");
  const back = step(relooked, regenerateBlock(relooked, P, "slot%d", ctx));
  equal("regenerating puts it back", [rectOf(comp(back, "slot2")!).x, textAttr(comp(back, "slot0")!, "txt")], [240, "new"]);
});

group("long press and repeat while held", () => {
  const spec = button("vol", { behaviours: { longPress: { timer: "volL", ms: 600 }, repeat: { timer: "volR", delay: 400, every: 100 } } });
  const doc = step(base, addBlock(base, P, spec, { x: 0, y: 0, w: 60, h: 60 }, ctx));
  equal("two timers", doc3(doc), [["vol", TYPE.CROP], ["volR", TYPE.TIMER], ["volL", TYPE.TIMER]]);
  equal("long press timer", [intAttr(comp(doc, "volL")!, "tim"), intAttr(comp(doc, "volL")!, "en")], [600, 0]);
  equal("press starts both", genBody(code(doc, "vol", "codesdown"), "vol"), ["vol.picc=65535", "if(volR.en==0)", "{", "  volR.tim=400", "  volR.en=1", "}", "volL.en=1"]);
  equal("release: the short press sits between the two regions", code(doc, "vol", "codesup"), ["//@gen vol", "vol.picc=65535", "volR.en=0", "if(volL.en==1)", "{", "  volL.en=0", "//@/gen", "//@gen vol.end", "}", "//@/gen"].join("\n"));
  equal("the repeat timer presses again", genBody(code(doc, "volR", "codestimer"), "vol"), ["volR.tim=100", "click vol,1"]);
  // The user's actions: a short press, and what the long press does.
  const acted: Doc = { ...doc, pages: doc.pages.map((p, i) => (i === P ? { ...p, components: p.components.map((c) => {
    if (componentName(c) === "vol") return { ...c, events: c.events.map((e) => (e.section === "codesup" ? { ...e, code: e.code.replace("//@/gen\n//@gen vol.end", "//@/gen\n  page 1\n//@gen vol.end") } : e)) };
    if (componentName(c) === "volL") return { ...c, events: c.events.map((e) => ({ ...e, code: e.code + "\npage 2" })) };
    return c;
  }) } : p)) };
  equal("still what the block describes", checkBlock(acted, P, "vol", ctx)?.state, "pending");
  const slower = step(acted, updateBlock(acted, P, "vol", (s) => ({ ...s, behaviours: { ...s.behaviours, longPress: { timer: "volL", ms: 900 } } }), ctx));
  equal("changing the behaviour keeps the user's code", [userCode(code(slower, "vol", "codesup")), userCode(code(slower, "volL", "codestimer")), intAttr(comp(slower, "volL")!, "tim")], ["  page 1", "page 2", 900]);
  const plain = step(slower, updateBlock(slower, P, "vol", (s) => ({ ...s, behaviours: undefined }), ctx), ["volR", "volL"]);
  equal("without behaviours the timers go and the regions shrink", [names(plain), code(plain, "vol", "codesup")], [["vol"], "//@gen vol\nvol.picc=65535\n//@/gen\n  page 1"]);
});

group("changing what a block is made of", () => {
  const doc = step(base, addBlock(base, P, button("a"), { x: 0, y: 0, w: 50, h: 50 }, ctx));
  const two = step(doc, addBlock(doc, P, button("b"), { x: 60, y: 0, w: 50, h: 50 }, ctx));
  const live = step(two, updateBlock(two, P, "a", { look: { label: "A", labelLive: true } }, ctx));
  equal("a live label turns the crop into a text at the same id", [componentName(live.pages[P].components[1]), live.pages[P].components[1].type, componentName(live.pages[P].components[2])], ["a", TYPE.TEXT, "b"]);
  equal("its press code is kept", genBody(code(live, "a", "codesdown"), "a"), ["a.picc=65535"]);
  const own = step(live, updateBlock(live, P, "a", { art: "own" }, ctx));
  equal("own art turns it into a button, still id 1", [own.pages[P].components[1].type, genBody(code(own, "a", "codesdown"), "a")], [TYPE.BUTTON, null]);
  const gone = step(own, deleteBlock(own, P, "a", ctx), ["a"]);
  equal("deleting leaves a free id", names(gone), ["_free1", "b"]);
  const reused = step(gone, addBlock(gone, P, button("c"), { x: 0, y: 0, w: 50, h: 50 }, ctx, { useFree: [1] }));
  equal("which a new block takes only when asked", [names(reused), names(addBlock(gone, P, button("c"), { x: 0, y: 0, w: 50, h: 50 }, ctx))], [["c", "b"], ["_free1", "b", "c"]]);
  const detached = step(two, deleteBlock(two, P, "a", ctx, { keepParts: true }));
  equal("detaching keeps the component and turns its regions into plain code", [names(detached), code(detached, "a", "codesdown"), readPageBlocks(detached.pages[P]).blocks.map((b) => b.name)], [["a", "b"], "a.picc=65535", ["b"]]);
});

group("the ids-never-move check itself", () => {
  const made = addBlock(addBlock(base, P, button("a"), { x: 0, y: 0, w: 50, h: 50 }, ctx), P, button("b"), { x: 60, y: 0, w: 50, h: 50 }, ctx);
  // As after a save: the server gave every component a key. Only saved components have ids anybody relies on.
  const doc: Doc = { ...made, pages: made.pages.map((p, i) => (i === P ? { ...p, components: p.components.map((c, n) => ({ ...c, key: `9.pa#${n}` })) } : p)) };
  const page = doc.pages[P];
  const unsaved: Doc = { ...made, pages: made.pages.map((p, i) => (i === P ? { ...p, components: p.components.filter((c) => componentName(c) !== "a") } : p)) };
  equal("components that were never saved are not held to it", idViolations(made, unsaved), []);
  const dropped: Doc = { ...doc, pages: doc.pages.map((p, i) => (i === P ? { ...p, components: p.components.filter((c) => componentName(c) !== "a") } : p)) };
  equal("a component removed from the middle", idViolations(doc, dropped).map((v) => v.text), ["page0.a (id 1) is gone", "page0.b was id 2, is now id 1"]);
  const renamed: Doc = { ...doc, pages: doc.pages.map((p, i) => (i === P ? { ...p, components: p.components.map((c) => (componentName(c) === "b" ? withValues(c, { objname: "bb" }) : c)) } : p)) };
  equal("a rename", idViolations(doc, renamed).map((v) => v.text), ["page0.b (id 2) is gone"]);
  const swapped: Doc = { ...doc, pages: [doc.pages[1], doc.pages[0], ...doc.pages.slice(2)] };
  equal("pages swapped", idViolations(doc, swapped).map((v) => v.text), ["page main was id 0, is now id 1", "page performance was id 1, is now id 0"]);
  equal("a page deleted", idViolations(doc, { ...doc, pages: doc.pages.slice(1) }).length, 5);
  equal("appending is fine", idViolations(doc, { ...doc, pages: doc.pages.map((p, i) => (i === P ? { ...p, components: [...p.components, withValues(page.components[1], { objname: "z" })] } : p)) }), []);
  equal("a picture plan may replace generated pictures only", pictureIdViolations([{ id: 0, entry: "1.i", width: 1, height: 1, available: true, fileName: "bg.png" }, { id: 1, entry: "2.i", width: 1, height: 1, available: true, fileName: "_gen.x.1.png" }], [{ replaceId: 0, fileName: "_gen.a.png" }, { replaceId: 1, fileName: "_gen.b.png" }, { replaceId: null, fileName: "_gen.c.png" }, { replaceId: 9, fileName: "_gen.d.png" }]), ["_gen.a.png would replace picture 0 (bg.png), which is the user's own", "_gen.d.png would replace picture 9, which doesn't exist"]);
});

async function saving() {
  await groupAsync("pictures at save time", pictures);
  await groupAsync("blocks over the user's own art", overOwnArt);
}

async function pictures() {
  let doc = addBlock(base, P, button("save", { look: { label: "Save" } }), { x: 10, y: 20, w: 100, h: 40 }, ctx);
  doc = addBlock(doc, P, { name: "mute", kind: "toggle", art: "sheet", parts: {}, stateBy: "touch" }, { x: 120, y: 20, w: 60, h: 40 }, ctx);
  doc = addBlock(doc, P, { name: "led", kind: "toggle", art: "own", parts: {}, stateBy: "firmware" }, { x: 200, y: 20, w: 30, h: 30 }, ctx);
  const plan = planPictures(doc, ctx);
  equal("two sheets and two pictures of the toggle's own", plan.jobs.map((j) => [j.key, j.width, j.height, j.replaceId]), [["page0/sheet/normal", 480, 272, null], ["page0/sheet/lit", 480, 272, null], ["page0/led/normal", 30, 30, null], ["page0/led/on", 30, 30, null]]);
  equal("a sheet: the backdrop, then each block in its state", plan.jobs[1].ops.map((o) => (o.op === "block" ? `${o.request.kind}:${o.request.state}@${o.x},${o.y}` : o.op)), ["backdrop", "button:pressed@10,20", "toggle:on@120,20"]);
  check("recognisable file names", plan.jobs.every((j) => /^_gen\.page0\.(sheet|led)\.[a-z]+\.[0-9a-f]+\.png$/.test(j.fileName)), plan.jobs.map((j) => j.fileName));
  equal("no id is at risk", pictureIdViolations(project.pictures, plan.jobs), []);

  const store = fakeStore(project.pictures);
  const first = await materialise(doc, ctx, store.io);
  assertIdsStable(doc, first.doc);
  equal("four pictures appended after the project's four", first.put.map((p) => [p.key, p.id, p.replaced]), [["page0/sheet/normal", 4, false], ["page0/sheet/lit", 5, false], ["page0/led/normal", 6, false], ["page0/led/on", 7, false]]);
  equal("the existing pictures were not touched", store.pictures().slice(0, 4), project.pictures);
  const page = first.doc.pages[P];
  equal("the page shows the normal sheet", [intAttr(page.components[0], "sta"), intAttr(page.components[0], "pic")], [2, 4]);
  equal("the button crops it and switches to the lit one", [intAttr(comp(first.doc, "save")!, "picc"), genBody(code(first.doc, "save", "codesdown"), "save"), genBody(code(first.doc, "save", "codesup"), "save")], [4, ["save.picc=5"], ["save.picc=4"]]);
  equal("the toggle flips itself", genBody(code(first.doc, "mute", "codesdown"), "mute"), ["if(mute.picc==4)", "{", "  mute.picc=5", "}else", "{", "  mute.picc=4", "}"]);
  equal("the own toggle shows its normal picture", intAttr(comp(first.doc, "led")!, "pic"), 6);
  equal("what is remembered", [readPageBlocks(page).record.sheets, readPageBlocks(page).blocks[2].pictures], [{ normal: 4, lit: 5 }, { normal: 6, on: 7 }]);
  const now = context(project, store.pictures());
  equal("everything is what the blocks describe", checkPage(first.doc, P, now).map((s) => s.state), ["ok", "ok", "ok"]);

  const again = await materialise(first.doc, now, store.io);
  check("a second save uploads nothing and changes nothing", again.put.length === 0 && again.doc === first.doc, again.put);

  const relooked = updateBlock(first.doc, P, "save", { look: { label: "Store" } }, now);
  const third = await materialise(relooked, now, store.io);
  assertIdsStable(relooked, third.doc);
  equal("a new look replaces the two sheets by id", third.put.map((p) => [p.key, p.id, p.replaced]), [["page0/sheet/normal", 4, true], ["page0/sheet/lit", 5, true]]);
  equal("eight pictures still", store.pictures().length, 8);

  // The id a block remembers turns out to be the user's picture (deleted and re-added elsewhere).
  const stolen = store.pictures().map((p) => (p.id === 6 ? { ...p, fileName: "photo.png" } : p));
  const careful = planPictures(third.doc, context(project, stolen));
  equal("a picture that is not the editor's is never replaced", [careful.jobs.find((j) => j.key === "page0/led/normal")?.replaceId, careful.notes.length], [null, 1]);

  const dropped = deleteBlock(third.doc, P, "led", now);
  equal("pictures nothing uses any more are listed", planPictures(dropped, context(project, store.pictures())).unused, [6, 7]);

  // A detached block keeps its components when the pictures are made.
  const hand: Doc = { ...doc, pages: doc.pages.map((p, i) => (i === P ? { ...p, components: p.components.map((c) => (componentName(c) === "save" ? withValues(c, { sendkey: 0 }) : c)) } : p)) };
  const kept = await materialise(hand, ctx, fakeStore(project.pictures).io);
  equal("a detached block is left as it is", [intAttr(comp(kept.doc, "save")!, "picc"), intAttr(comp(kept.doc, "mute")!, "picc")], [65535, 4]);
}

async function overOwnArt() {
  // main shows the user's picture 2; its buttons light up with picture 3.
  const doc = adoptPage(base, 0);
  const added = addBlock(doc, 0, button("extra", { look: { label: "New" } }), { x: 200, y: 230, w: 80, h: 30 }, ctx);
  assertIdsStable(doc, added);
  equal("the new block is appended after id 39", componentName(added.pages[0].components[40]), "extra");
  equal("the page remembers its own art", readPageBlocks(added.pages[0]).record.backdrop, { normal: 2, lit: 3 });
  const store = fakeStore(project.pictures);
  const result = await materialise(added, ctx, store.io);
  assertIdsStable(added, result.doc);
  equal("the sheets are drawn over it", planPictures(added, ctx).jobs.map((j) => j.ops.map((o) => (o.op === "picture" ? `picture ${o.id}` : o.op))), [["picture 2", "block"], ["picture 3", "block"]]);
  equal("and appended: pictures 2 and 3 stay the user's", [result.put.map((p) => p.id), store.pictures()[2], store.pictures()[3]], [[4, 5], project.pictures[2], project.pictures[3]]);
  equal("the page now shows the new normal sheet; r0 still shows picture 2", [intAttr(result.doc.pages[0].components[0], "pic"), intAttr(result.doc.pages[0].components[11], "picc"), intAttr(result.doc.pages[0].components[40], "picc")], [4, 2, 4]);
  equal("all blocks ok", checkPage(result.doc, 0, context(project, store.pictures())).map((s) => s.state).filter((s) => s !== "ok"), []);
}

void saving().then(() => done("translate"));
