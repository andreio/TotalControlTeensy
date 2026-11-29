// What the first real project built with the editor showed to be wrong, and
// what each fix promises: a live text is never left under its art (and what
// the firmware reaches a saved block by never changes unasked), a settings
// row and a field can be touched, a stepper repeats while held, a second
// text that can change gets a component, the copies of a repeater have texts
// of their own, fonts are chosen by what fits and then kept, the "Edited"
// count sees blocks, and a keyboard page takes the theme's colours.
import type { DisplayComponent, DisplayPage } from "@pane/api";
import { Doc, docOf, newPage, describeChanges } from "@pane/document";
import { componentName, intAttr, rectOf, textAttr, TYPE, withValues } from "@pane/model";
import {
  addBlock,
  assertIdsStable,
  BlockConsent,
  BlockContext,
  BlockSpec,
  checkBlock,
  genBody,
  idViolations,
  pageInterface,
  pickFont,
  planPictures,
  readPageBlocks,
  regenerateBlock,
  updateBlock,
} from "@pane/blocks";
import { blockChanges } from "@pane/blocks/changes";
import { keyboardColours, keyboardPagesOf, themeKeyboard } from "@pane/blocks/keyboardTheme";
import { copyText, fontHeightFor } from "@pane/blocks/plan";
import type { ArtRequest, NamedLabelBox } from "@pane/blocks/art/types";
import { check, context, done, equal, fakeArt, group, realProject, throws } from "./harness";

const project = realProject();
const real = docOf(project);
// The stand-in art, with a second text at the right for the kinds that have one.
const art = {
  ...fakeArt,
  statesOf: (kind: BlockSpec["kind"]) => (kind === "list" ? (["normal", "on"] as const).slice() : fakeArt.statesOf(kind)),
  labelBoxes(request: ArtRequest): NamedLabelBox[] {
    const { width, height, look, kind } = request;
    if (kind !== "banner" && kind !== "list") return fakeArt.labelBoxes!(request);
    const base = { colour: 0xffff, size: Math.min(32, Math.round(height * 0.5)) };
    const out: NamedLabelBox[] = [];
    const half = Math.floor(width / 2);
    if (look.labelLive) out.push({ part: "label", x: 4, y: 4, w: half - 8, h: height - 8, align: "left", ...base });
    if (look.detailLive) out.push({ part: "detail", x: half + 4, y: 4, w: half - 8, h: height - 8, align: "right", ...base });
    return out;
  },
  labelBox(request: ArtRequest) {
    if (request.kind !== "banner" && request.kind !== "list") return fakeArt.labelBox(request);
    return { x: 4, y: 4, w: Math.floor(request.width / 2) - 8, h: request.height - 8, align: "left" as const, colour: 0xffff, size: Math.min(32, Math.round(request.height * 0.5)) };
  },
};
const ctx: BlockContext = { ...context(project), art };
const base: Doc = { ...real, pages: [...real.pages, newPage(real, ctx.catalog, "blank")] };
const P = 4;

const comp = (doc: Doc, name: string): DisplayComponent | undefined => doc.pages[P].components.find((c, i) => i > 0 && componentName(c) === name);
const at = (doc: Doc, name: string) => doc.pages[P].components.findIndex((c, i) => i > 0 && componentName(c) === name);
const names = (doc: Doc) => doc.pages[P].components.slice(1).map(componentName);
const code = (doc: Doc, name: string, section: string) => comp(doc, name)?.events.find((e) => e.section === section)?.code ?? "";
const state = (doc: Doc, name: string, c: BlockContext = ctx) => checkBlock(doc, P, name, c)?.state;
/** The document as it is after a save: every component of the page has a key, as the server gives them. */
const saved = (doc: Doc): Doc => ({
  ...doc,
  pages: doc.pages.map((page, p) => (p === P ? { ...page, key: page.key ?? "9.pa", components: page.components.map((c, i) => ({ ...c, key: c.key ?? `9.pa#${i}` })) } : page)),
});
const withCode = (doc: Doc, name: string, section: string, text: string): Doc => ({
  ...doc,
  pages: doc.pages.map((page, p) =>
    p === P ? { ...page, components: page.components.map((c) => (componentName(c) === name ? { ...c, events: c.events.map((e) => (e.section === section ? { ...e, code: text } : e)) } : c)) } : page
  ),
});
const tile = (name: string, extra: Partial<BlockSpec> = {}): BlockSpec => ({ name, kind: "tile", art: "sheet", parts: {}, look: { label: "Clean", labelLive: true }, ...extra });
// In the stand-in art an icon beside the label is what a caption is in the real art: the label leaves the middle.
const beside = { label: "Clean", labelLive: true, icon: "play", layout: "inline" as const };

group("a live text is never left under its art", () => {
  const one = addBlock(base, P, tile("val"), { x: 10, y: 10, w: 120, h: 40 }, ctx);
  equal("a tile starts as one text", names(one), ["val"]);
  const three = updateBlock(one, P, "val", (s) => ({ ...s, look: beside }), ctx);
  assertIdsStable(base, three);
  equal("its art is put under the text, the touch area on top: nobody has seen these ids yet", names(three), ["valA", "val", "valH"]);
  equal("which is what the block describes", [state(three, "val"), checkBlock(three, P, "val", ctx)?.differences], ["pending", []]);
  equal("the text is still called val", [comp(three, "val")?.type, textAttr(comp(three, "val")!, "txt")], [TYPE.TEXT, "Clean"]);
  const back = updateBlock(three, P, "val", (s) => ({ ...s, look: { label: "Clean", labelLive: true } }), ctx);
  equal("and back to one text", [names(back).filter((n) => !n.startsWith("_free")), state(back, "val")], [["val"], "pending"]);

  // The same on a block that is in the saved file.
  const kept = saved(withCode(one, "val", "codesup", "page main"));
  let refused: unknown = null;
  try {
    updateBlock(kept, P, "val", (s) => ({ ...s, look: beside }), ctx);
  } catch (error) {
    refused = error;
  }
  check("a saved block is not changed unasked", refused instanceof BlockConsent, String(refused));
  const said = refused instanceof BlockConsent ? refused.changes.join(" | ") : "";
  check("it says the touch would be taken under another id", /the touch of val would be reported as id 3 \(valH\) instead of id 1 \(val\)/.test(said), said);
  check("and that the text would get another id under the same name", /val would get id 2 instead of id 1, under the same name \(id 1 becomes valA/.test(said), said);
  const agreed = updateBlock(kept, P, "val", (s) => ({ ...s, look: beside }), { ...ctx, allowMoves: true });
  equal("once agreed: art at the old id, the text after it, the touch on top", names(agreed), ["valA", "val", "valH"]);
  equal("in step", state(agreed, "val"), "pending");
  check("the id check names exactly that move", idViolations(kept, agreed).map((v) => v.text).join() === "page0.val was id 1, is now id 2", idViolations(kept, agreed));
  equal("what a touch did goes with the touch", [code(agreed, "valH", "codesup"), code(agreed, "val", "codesup")], ["page main", ""]);
  equal("the moved text is a new component for the file, the old one is gone", [comp(agreed, "val")?.key, comp(agreed, "valA")?.key], [null, null]);

  // A text that did get under its art (an older file, a hand edit) is reported, and regenerating puts it right.
  const page = agreed.pages[P];
  const swapped: DisplayPage = { ...page, components: [page.components[0], page.components[2], page.components[1], page.components[3]] };
  const wrong: Doc = { ...agreed, pages: agreed.pages.map((p, i) => (i === P ? swapped : p)) };
  const status = checkBlock(wrong, P, "val", ctx)!;
  equal("a covered text is a difference", [status.state, status.differences.map((d) => d.what)], ["detached", ["order"]]);
  check("in words", /valA \(id 2\) is drawn over val \(id 1\): on the display its text never shows/.test(status.differences[0].text), status.differences[0].text);
  equal("regenerating puts the parts in order", names(regenerateBlock(wrong, P, "val", ctx)), ["valA", "val", "valH"]);

  // A toggle keeps its name on its state; its text gets a name of its own. On a saved block that is asked first.
  const sw = saved(addBlock(base, P, { name: "fx", kind: "toggle", art: "sheet", parts: {}, look: { label: "Fx", labelLive: true }, stateBy: "firmware" }, { x: 0, y: 60, w: 80, h: 40 }, ctx));
  throws("a saved toggle whose text would get another name", () => updateBlock(sw, P, "fx", (s) => ({ ...s, look: { ...s.look, icon: "play", layout: "inline" } }), ctx), /the text fx\.txt would become fxT\.txt/);
});

group("a second text that can change", () => {
  const note = addBlock(base, P, { name: "note", kind: "banner", art: "sheet", parts: {}, look: { label: "Saved", detail: "B04", detailLive: true } }, { x: 0, y: 0, w: 240, h: 30 }, ctx);
  equal("a banner's second text is a text component over the art", names(note).map((n) => [n, comp(note, n)!.type]), [["note", TYPE.CROP], ["noteD", TYPE.TEXT]]);
  equal("showing the text it starts with, where the art says", [textAttr(comp(note, "noteD")!, "txt"), rectOf(comp(note, "noteD")!)], ["B04", { x: 124, y: 4, w: 112, h: 22 }]);
  equal("which the firmware fills", pageInterface(note, P)!.lines.map((l) => [l.part, l.what]), [["noteD", "label"]]);
  const both = updateBlock(note, P, "note", (s) => ({ ...s, look: { ...s.look, labelLive: true } }), ctx);
  equal("with a label that can change too: art, label, second text, in that order", names(both), ["noteA", "note", "noteD"]);
  equal("in step", state(both, "note"), "pending");
});

group("a settings row is touched", () => {
  const row = addBlock(base, P, { name: "row", kind: "list", art: "sheet", parts: {}, look: { label: "MIDI" } }, { x: 0, y: 0, w: 480, h: 44 }, ctx);
  equal("its art is what is touched", [names(row), readPageBlocks(row.pages[P]).blocks[0].parts], [["row"], { art: "row", state: "row", touch: "row" }]);
  equal("silent unless asked", intAttr(comp(row, "row")!, "sendkey"), 0);
  equal("reporting on request", intAttr(comp(updateBlock(row, P, "row", { report: "release" }, ctx), "row")!, "sendkey"), 1);
  const live = updateBlock(row, P, "row", (s) => ({ ...s, look: { ...s.look, detailLive: true }, report: "release" }), ctx);
  equal("with a value that can change, a hotspot on top takes the touch", names(live).map((n) => [n, comp(live, n)!.type, intAttr(comp(live, n)!, "sendkey")]), [["row", TYPE.CROP, 0], ["rowD", TYPE.TEXT, 0], ["rowH", TYPE.HOTSPOT, 1]]);
  equal("the firmware hears of it", pageInterface(live, P)!.lines.filter((l) => l.what === "touch").map((l) => l.part), ["rowH"]);
});

group("a field reports its touch", () => {
  const field = addBlock(base, P, { name: "nm", kind: "field", art: "sheet", parts: {}, look: { labelLive: true, icon: "edit", layout: "inline" } }, { x: 0, y: 0, w: 200, h: 40 }, ctx);
  equal("art and a text; the text is what is touched (it opens the keyboard)", [names(field), readPageBlocks(field.pages[P]).blocks[0].parts.touch, intAttr(comp(field, "nm")!, "key")], [["nmA", "nm"], "nm", 1]);
  equal("silent unless asked", intAttr(comp(field, "nm")!, "sendkey"), 0);
  equal("reporting on request", intAttr(comp(updateBlock(field, P, "nm", { report: "release" }, ctx), "nm")!, "sendkey"), 1);
});

group("a stepper repeats while held", () => {
  const stepper = addBlock(base, P, { name: "gain", kind: "stepper", art: "sheet", parts: {}, report: "none", behaviours: { repeat: { timer: "gainR", delay: 400, every: 100 } } }, { x: 0, y: 0, w: 140, h: 40 }, ctx);
  equal("one timer for minus and plus", names(stepper), ["gain", "gainM", "gainP", "gainT", "gainR"]);
  equal("pressing a piece starts it after the pressed look", genBody(code(stepper, "gainM", "codesdown"), "gain"), ["gainM.picc=65535", "if(gainR.en==0)", "{", "  gainR.tim=400", "  gainR.en=1", "}"]);
  equal("letting go stops it", genBody(code(stepper, "gainP", "codesup"), "gain"), ["gainP.picc=65535", "gainR.en=0"]);
  equal("it presses the piece that shows its pressed look again", genBody(code(stepper, "gainR", "codestimer"), "gain"), ["gainR.tim=100", "if(gainM.picc==65535)", "{", "  click gainM,1", "}", "if(gainP.picc==65535)", "{", "  click gainP,1", "}"]);
  equal("silent pieces are still pieces", ["gainM", "gainP"].map((n) => intAttr(comp(stepper, n)!, "sendkey")), [0, 0]);
});

group("the copies of a repeater have texts of their own", () => {
  const spec: BlockSpec = { name: "r%d", kind: "toggle", art: "sheet", parts: {}, look: { label: "FX" }, repeat: { count: 4, cols: 4, textPattern: "L%d" }, stateBy: "firmware" };
  equal("a pattern counts from 1", [0, 1, 3].map((n) => copyText(spec, n)), ["L1", "L2", "L4"]);
  equal("or from where it is told", copyText({ ...spec, repeat: { ...spec.repeat!, textStart: 5 } }, 1), "L6");
  equal("a list, with the pattern (or the block's own text) where it has nothing", [0, 1, 2].map((n) => copyText({ ...spec, repeat: { ...spec.repeat!, texts: ["Dly", "", "Mod"] } }, n)), ["Dly", "L2", "Mod"]);
  const row = addBlock(base, P, spec, { x: 0, y: 0, w: 80, h: 40 }, ctx);
  const drawn = planPictures(row, ctx).jobs[0].ops.flatMap((op) => (op.op === "block" ? [op.request.look.label] : []));
  equal("each copy is drawn with its own", drawn, ["L1", "L2", "L3", "L4"]);
  const live = addBlock(base, P, { ...spec, look: { label: "FX", labelLive: true } }, { x: 0, y: 0, w: 80, h: 40 }, ctx);
  equal("a label that can change starts with it", ["r0", "r3"].map((n) => textAttr(comp(live, n)!, "txt")), ["L1", "L4"]);
  equal("in step", state(live, "r%d"), "pending");
  const badge = addBlock(base, P, { name: "t%d", kind: "tile", art: "sheet", parts: {}, look: { label: "Preset", labelLive: true, variant: "badge", caption: "0" }, repeat: { count: 3, cols: 3, textPattern: "%d" } }, { x: 0, y: 60, w: 100, h: 40 }, ctx);
  equal("a badge's number is what differs there, not the text the firmware fills", planPictures(badge, ctx).jobs[0].ops.flatMap((op) => (op.op === "block" ? [[op.request.look.caption, op.request.look.label]] : [])), [["1", "Preset"], ["2", "Preset"], ["3", "Preset"]]);
});

group("fonts: chosen by what fits, then kept", () => {
  const fonts = [16, 24, 32, 40].map((height, id) => ({ id, entry: `${id}.zi`, name: `f${height}`, encoding: "ascii", height }));
  equal("a font's letters are four fifths of its height", fontHeightFor(16), 20);
  equal("the nearest to the art's lettering", [12, 16, 20, 26].map((size) => pickFont(fonts, { size, h: 100 })), [0, 0, 1, 2]);
  equal("never one taller than the text's box, while one fits", pickFont(fonts, { size: 26, h: 30 }), 1);
  equal("the smallest when none fits", pickFont(fonts, { size: 26, h: 10 }), 0);
  const small: BlockContext = { ...ctx, fonts };
  const made = addBlock(base, P, tile("val"), { x: 0, y: 0, w: 120, h: 40 }, small);
  equal("a new label gets the best fit (20 px lettering in a 32 px box: the 24 px font)", intAttr(comp(made, "val")!, "font"), 1);
  const more: BlockContext = { ...ctx, fonts: [...fonts, { id: 4, entry: "4.zi", name: "f25", encoding: "ascii", height: 25 }] };
  equal("a font added later changes nothing by itself", [state(made, "val", more), intAttr(comp(updateBlock(made, P, "val", { textLength: 12 }, more), "val")!, "font")], ["pending", 1]);
  const byHand: Doc = { ...made, pages: made.pages.map((p, i) => (i === P ? { ...p, components: p.components.map((c) => (componentName(c) === "val" ? withValues(c, { font: 3 }) : c)) } : p)) };
  equal("nor does a font given to the text by hand detach its block", state(byHand, "val", small), "pending");
  equal("the block's own choice counts", intAttr(comp(updateBlock(made, P, "val", { font: 2 }, small), "val")!, "font"), 2);
  const row = addBlock(base, P, { name: "row", kind: "list", art: "sheet", parts: {}, look: { labelLive: true, detailLive: true }, font: 1, fonts: { detail: 0 } }, { x: 0, y: 60, w: 300, h: 40 }, small);
  equal("a second text can have a font of its own", ["rowT", "rowD"].map((n) => intAttr(comp(row, n)!, "font")), [1, 0]);
  const header = addBlock(base, P, { name: "top", kind: "header", art: "sheet", parts: {}, look: { options: ["Bank", "Tempo"] } }, { x: 0, y: 120, w: 480, h: 30 }, small);
  const sample: Doc = { ...header, pages: header.pages.map((p, i) => (i === P ? { ...p, components: p.components.map((c) => (componentName(c) === "topF0" ? withValues(c, { txt: "B 04" }) : c)) } : p)) };
  equal("what a header's field shows at first is the user's", [textAttr(comp(header, "topF0")!, "txt"), state(sample, "top", small)], ["", "pending"]);
});

group("the Edited count sees blocks", () => {
  const one = addBlock(base, P, tile("val", { look: { label: "Clean" } }), { x: 0, y: 0, w: 120, h: 40 }, ctx);
  const kept = saved(one);
  const edited = updateBlock(updateBlock(kept, P, "val", (s) => ({ ...s, look: { label: "Lead" } }), ctx), P, "val", { report: "release" }, ctx);
  const more = addBlock(edited, P, tile("two", { look: { label: "Two" } }), { x: 0, y: 50, w: 120, h: 40 }, ctx);
  equal("a changed block and a new one, each a change of its own", blockChanges(kept, more).map((c) => c.text), ["page0: block val: look, touch report", "page0: new block two (tile)"]);
  const plain = describeChanges(kept, more).map((c) => c.text);
  check("and the comment lines that hold them are not counted again as the page's code", !plain.some((text) => /page0 \(page\)/.test(text)), plain);
  equal("nothing changed: nothing listed", blockChanges(kept, kept), []);
});

group("a keyboard page in the theme's colours", () => {
  const pages = keyboardPagesOf(real);
  equal("the project's keyboard page is found", pages.map((i) => real.pages[i].name), ["keybdA"]);
  const theme = { name: "t", surface: "#101418", raised: "#202830", text: "#f0f0f0", accent: "#ff8000" };
  const themed = themeKeyboard(real, pages[0], theme);
  const colours = keyboardColours(theme);
  const before = real.pages[pages[0]];
  const after = themed.pages[pages[0]];
  assertIdsStable(real, themed);
  equal("the page, a key and the text typed into show the theme", [intAttr(after.components[0], "bco"), intAttr(after.components[3], "bco"), intAttr(after.components[3], "pco"), intAttr(after.components.find((c) => componentName(c) === "show")!, "pco")], [colours.page, colours.key, colours.ink, colours.ink]);
  const strip = (page: DisplayPage) => page.components.map((c) => ({ ...c, attributes: c.attributes.filter((a) => !["bco", "bco2", "pco", "pco2", "borderc"].includes(a.name)) }));
  equal("nothing but colours changed: names, places, fonts, code", strip(after), strip(before));
  check("doing it again changes nothing", themeKeyboard(themed, pages[0], theme) === themed);
  check("a page that is no keyboard is left alone", themeKeyboard(real, 0, theme) === real);
});

done("fixes");
