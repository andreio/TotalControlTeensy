// The blocks of the test page that the end-to-end scripts build: one of every
// kind the engine translates, in every shape, with every behaviour.
import type { Doc } from "@pane/document";
import { componentName } from "@pane/model";
import type { BlockSpec } from "@pane/blocks";

export const BLOCKS: [BlockSpec, { x: number; y: number; w: number; h: number }][] = [
  [{ name: "save", kind: "button", art: "sheet", parts: {}, look: { label: "Save", icon: "check" } }, { x: 8, y: 8, w: 100, h: 44 }],
  [{ name: "mute", kind: "toggle", art: "sheet", parts: {}, stateBy: "touch", look: { label: "Mute" } }, { x: 116, y: 8, w: 80, h: 44 }],
  [{ name: "fx%d", kind: "toggle", art: "sheet", parts: {}, stateBy: "firmware", firmware: ["state"], repeat: { count: 2, cols: 2, gapX: 4 } }, { x: 204, y: 8, w: 60, h: 44 }],
  [{ name: "bank", kind: "button", art: "sheet", parts: {}, look: { label: "Bank 1", labelLive: true }, firmware: ["label"], font: 8 }, { x: 396, y: 8, w: 76, h: 44 }],
  [{ name: "slot%d", kind: "tile", art: "sheet", parts: {}, look: { labelLive: true }, textLength: 12, font: 8, repeat: { count: 8, cols: 4, gapX: 4, gapY: 4 }, behaviours: { blink: { bit: 0 } }, firmware: ["label", "blink"] }, { x: 8, y: 60, w: 113, h: 40 }],
  [{ name: "go", kind: "button", art: "sheet", parts: {}, look: { label: "Go", labelLive: true, icon: "play", layout: "inline" }, font: 8 }, { x: 8, y: 152, w: 120, h: 40 }],
  [{ name: "vol", kind: "button", art: "sheet", parts: {}, look: { icon: "plus" }, behaviours: { repeat: { timer: "volR", delay: 400, every: 100 } } }, { x: 136, y: 152, w: 50, h: 40 }],
  [{ name: "menu", kind: "button", art: "sheet", parts: {}, look: { label: "Menu" }, behaviours: { longPress: { timer: "menuL", ms: 700 } } }, { x: 194, y: 152, w: 70, h: 40 }],
  [{ name: "ok", kind: "button", art: "own", parts: {}, look: { label: "OK", labelLive: true }, font: 8 }, { x: 272, y: 152, w: 60, h: 40 }],
  [{ name: "rec", kind: "toggle", art: "own", parts: {}, stateBy: "touch" }, { x: 340, y: 152, w: 40, h: 40 }],
  [{ name: "led", kind: "toggle", art: "own", parts: {}, stateBy: "firmware", firmware: ["state"] }, { x: 388, y: 152, w: 40, h: 40 }],
  [{ name: "level", kind: "meter", art: "own", parts: {}, firmware: ["value"] }, { x: 8, y: 200, w: 200, h: 16 }],
  [{ name: "title", kind: "banner", art: "own", parts: {}, look: { label: "Ready", labelLive: true }, font: 8 }, { x: 216, y: 196, w: 256, h: 24 }],
  [{ name: "gain", kind: "stepper", art: "sheet", parts: {}, look: { label: "0" }, font: 8 }, { x: 216, y: 226, w: 120, h: 36 }],
  [{ name: "mode", kind: "segmented", art: "sheet", parts: {}, look: { options: ["A", "B", "C"] } }, { x: 344, y: 226, w: 129, h: 36 }],
  [{ name: "top", kind: "header", art: "sheet", parts: {}, look: { label: "Total", options: ["Bank", "Tempo"] }, font: 8 }, { x: 332, y: 8, w: 60, h: 44 }],
  [{ name: "nameIn", kind: "field", art: "sheet", parts: {}, look: { label: "name", labelLive: true }, font: 8, textLength: 16 }, { x: 8, y: 226, w: 200, h: 36 }],
];

/**
 * What the user adds to generated code, the way the actions layer writes it:
 * a short press and a long press action for `menu`, and what `vol` repeats.
 */
export function withUserCode(doc: Doc, pageIndex: number): Doc {
  return {
    ...doc,
    pages: doc.pages.map((page, i) =>
      i !== pageIndex
        ? page
        : {
            ...page,
            components: page.components.map((c) => {
              if (componentName(c) === "menu") return { ...c, events: c.events.map((e) => (e.section === "codesup" ? { ...e, code: e.code.replace("//@/gen\n//@gen menu.end", "//@/gen\n  page main\n//@gen menu.end") } : e)) };
              if (componentName(c) === "menuL") return { ...c, events: c.events.map((e) => ({ ...e, code: e.code + "\npage keybdA" })) };
              if (componentName(c) === "vol") return { ...c, events: c.events.map((e) => (e.section === "codesdown" ? { ...e, code: e.code + "\nlevel.val+=5" } : e)) };
              return c;
            }),
          }
    ),
  };
}
