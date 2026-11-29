// A whole page built from blocks, laid out like the real project's `main`:
// a toolbar, eight preset tiles, nine loop toggles, status fields and tap.

import { ArtRequest, BlockKind, BlockLook, BlockState, SheetItem, Theme, drawSheet } from "@art/index";

type Placed = { kind: BlockKind; look: BlockLook; x: number; y: number; w: number; h: number; lit?: boolean };

const PRESETS = ["Clean", "Crunch", "Lead Solo", "Ambient", "Funk Wah", "Acoustic", "Heavy", "Swell Pad"];
const LOOPS = ["Comp", "Drive", "Fuzz", "Mod", "Delay", "Verb", "Trem", "Wah", "Boost"];

export function mainBlocks(): Placed[] {
  const blocks: Placed[] = [];
  const tools = ["edit", "copy", "paste", "up", "down", "left", "right", "more"];
  tools.forEach((icon, i) => blocks.push({ kind: "button", look: { icon, variant: "ghost" }, x: i * 60, y: 0, w: 60, h: 60 }));
  PRESETS.forEach((label, i) =>
    blocks.push({
      kind: "tile",
      look: { label, labelLive: false, variant: "badge", caption: String(i + 1), tone: "accent" },
      x: (i % 4) * 120,
      y: i < 4 ? 60 : 230,
      w: 120,
      h: 42,
      lit: i === 2,
    }),
  );
  blocks.push({ kind: "tile", look: { label: "B 04", labelLive: false, caption: "Bank", variant: "plate", tone: "neutral" }, x: 0, y: 104, w: 120, h: 40 });
  blocks.push({ kind: "tile", look: { label: "2 / 3", labelLive: false, caption: "Page", variant: "plate", tone: "neutral" }, x: 0, y: 144, w: 120, h: 40 });
  blocks.push({ kind: "button", look: { label: "Tap", icon: "metronome", variant: "tonal", tone: "accent", layout: "inline" }, x: 0, y: 186, w: 120, h: 42 });
  LOOPS.forEach((label, i) =>
    blocks.push({
      kind: "toggle",
      look: { label, variant: "fill", tone: "positive" },
      x: 124 + (i % 5) * 71,
      y: i < 5 ? 104 : 166,
      w: 71,
      h: 62,
      lit: [0, 4, 5].includes(i),
    }),
  );
  blocks.push({ kind: "button", look: { icon: "bank", label: "Bank", variant: "tonal", tone: "neutral" }, x: 124 + 4 * 71, y: 166, w: 71, h: 62 });
  return blocks;
}

/** "live": some blocks lit, as in use; "normal" and "lit": the two state sheets. */
export function mainItems(theme: Theme, mode: "live" | "normal" | "lit"): SheetItem[] {
  return mainBlocks().map((b) => {
    const on = mode === "lit" || (mode === "live" && !!b.lit);
    const state: BlockState = b.kind === "button" ? (mode === "lit" ? "pressed" : "normal") : on ? "on" : "normal";
    const request: ArtRequest = { kind: b.kind, look: b.look, theme, state, width: b.w, height: b.h };
    return { request, x: b.x, y: b.y };
  });
}

export function mainPage(ctx: CanvasRenderingContext2D, theme: Theme, mode: "live" | "normal" | "lit"): void {
  drawSheet(ctx, mainItems(theme, mode), { theme, width: 480, height: 272 });
}
