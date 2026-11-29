// The block-art gallery: every kind, style and state at the sizes the real
// project uses, plain and as the display shows it. Bundled and opened by
// run.mjs; the section is the URL's hash, the zoom its `s` parameter.

import {
  ArtRequest,
  BlockKind,
  BlockLook,
  BlockState,
  DEFAULT_THEME,
  DRAWABLE_KINDS,
  ICON_NAMES,
  THEMES,
  Theme,
  drawBackdrop,
  drawBlock,
  drawIcon,
  lookFields,
  parseColour,
  quantise565,
  statesOf,
} from "@art/index";
import { mainPage } from "./pages";
import { runChecks } from "./checks";
import { componentSection } from "./component";

const scale = Number(new URLSearchParams(location.search).get("s") ?? "1") || 1;
const root = document.getElementById("g") as HTMLDivElement;

document.body.style.cssText = "margin:0;background:#0a0d14;color:#94a3b8;font:11px/1.3 system-ui,sans-serif;";
root.style.cssText = "display:inline-block;padding:12px;white-space:nowrap;";

export type Display = "none" | "plain" | "dither" | "diffusion";

function el(tag: string, style: string, text?: string): HTMLElement {
  const e = document.createElement(tag);
  e.style.cssText = style;
  if (text !== undefined) e.textContent = text;
  return e;
}

/** A canvas shown `scale` times enlarged, pixel for pixel. */
export function canvasOf(width: number, height: number, zoom = scale): { canvas: HTMLCanvasElement; ctx: CanvasRenderingContext2D } {
  const canvas = document.createElement("canvas");
  canvas.width = width;
  canvas.height = height;
  canvas.style.cssText = `width:${width * zoom}px;height:${height * zoom}px;image-rendering:pixelated;display:block;`;
  const ctx = canvas.getContext("2d", { willReadFrequently: true }) as CanvasRenderingContext2D;
  return { canvas, ctx };
}

export function toDisplay(ctx: CanvasRenderingContext2D, display: Display): void {
  if (display === "none") return;
  const image = ctx.getImageData(0, 0, ctx.canvas.width, ctx.canvas.height);
  ctx.putImageData(quantise565(image, display === "dither" ? true : display === "diffusion" ? "diffusion" : false), 0, 0);
}

const PAD = 6;

/** One block on its theme's page, with a caption under it. */
function cell(request: ArtRequest, caption: string, display: Display = "dither"): HTMLElement {
  const { canvas, ctx } = canvasOf(request.width + 2 * PAD, request.height + 2 * PAD);
  drawBackdrop(ctx, request.theme, canvas.width, canvas.height);
  drawBlock(ctx, request, PAD, PAD);
  toDisplay(ctx, display);
  const box = el("div", "display:inline-block;vertical-align:top;margin:0 4px 6px 0;");
  box.append(canvas, el("div", "font-size:10px;color:#64748b;margin-top:2px;", caption));
  return box;
}

function heading(text: string): void {
  root.append(el("div", "font-size:13px;font-weight:600;color:#e2e8f0;margin:10px 0 6px;", text));
}

function row(title: string, cells: HTMLElement[]): void {
  const line = el("div", "display:flex;align-items:flex-start;margin-bottom:2px;");
  line.append(el("div", "width:120px;flex:none;padding-top:8px;white-space:normal;", title), ...cells);
  root.append(line);
}

function req(kind: BlockKind, look: BlockLook, state: BlockState, width: number, height: number, theme: Theme, value?: number): ArtRequest {
  return { kind, look, theme, state, width, height, value };
}

const variantsOf = (kind: BlockKind): string[] =>
  (lookFields(kind).find((f) => f.key === "variant")?.choices ?? []).map((c) => String(c.value));

function statesRow(title: string, kind: BlockKind, look: BlockLook, w: number, h: number, theme: Theme, value?: number, display: Display = "dither"): void {
  row(title, statesOf(kind).map((state) => cell(req(kind, look, state, w, h, theme, value), state, display)));
}

const sections: Record<string, (theme: Theme) => void | Promise<void>> = {
  button(theme) {
    heading(`Button, ${theme.name}`);
    for (const variant of variantsOf("button")) {
      for (const tone of ["neutral", "accent", "danger"] as const) {
        const line = el("div", "display:flex;align-items:flex-start;margin-bottom:2px;");
        line.append(el("div", "width:120px;flex:none;padding-top:8px;", `${variant} ${tone}`));
        for (const state of statesOf("button")) line.append(cell(req("button", { icon: "edit", variant, tone }, state, 60, 60, theme), state));
        for (const state of statesOf("button")) line.append(cell(req("button", { label: "Save", variant, tone }, state, 120, 40, theme), state));
        for (const state of ["normal", "pressed"] as const) line.append(cell(req("button", { label: "Tap", icon: "metronome", variant, tone }, state, 60, 60, theme), "stack"));
        line.append(cell(req("button", { label: "Bank up", icon: "up", variant, tone }, "normal", 120, 40, theme), "inline"));
        root.append(line);
      }
    }
    heading("Sizes");
    row("icon only", [40, 48, 60, 80].map((s) => cell(req("button", { icon: "settings", variant: "tonal" }, "normal", s, s, theme), `${s}×${s}`)));
    row("label only", [[60, 28], [80, 32], [120, 40], [160, 56]].map(([w, h]) => cell(req("button", { label: "Store", variant: "filled", tone: "accent" }, "normal", w, h, theme), `${w}×${h}`)));
    row("long label", [[60, 40], [120, 40]].map(([w, h]) => cell(req("button", { label: "Performance 2", variant: "tonal" }, "normal", w, h, theme), `${w}×${h}`)));
  },
  toggle(theme) {
    heading(`Toggle, ${theme.name}`);
    for (const variant of variantsOf("toggle")) {
      statesRow(`${variant} 63×49`, "toggle", { label: "Delay", variant }, 63, 49, theme);
      statesRow(`${variant} 120×40`, "toggle", { label: "Chorus", variant, tone: "accent" }, 120, 40, theme);
      statesRow(`${variant} 60×60 icon`, "toggle", { icon: "loop", label: variant === "lamp" ? "" : "Loop", variant }, 60, 60, theme);
    }
    statesRow("lamp, no label", "toggle", { variant: "lamp" }, 63, 49, theme);
    statesRow("switch, no label", "toggle", { variant: "switch" }, 63, 49, theme);
  },
  tile(theme) {
    heading(`Tile, ${theme.name}`);
    for (const variant of variantsOf("tile")) {
      statesRow(`${variant}`, "tile", { label: "Clean Chorus", labelLive: false, variant, caption: variant === "badge" ? "3" : "" }, 120, 40, theme);
    }
    statesRow("plate, caption", "tile", { label: "A 12", labelLive: false, caption: "Bank", variant: "plate" }, 120, 40, theme);
    statesRow("strip, tone ink", "tile", { label: "Lead Solo", labelLive: false, variant: "strip", ink: "tone" }, 120, 40, theme);
    statesRow("plate 120×56 caption", "tile", { label: "120", labelLive: false, caption: "Tempo", variant: "plate", icon: "metronome" }, 120, 56, theme);
    statesRow("live (area left clean)", "tile", { label: "Clean", labelLive: true, variant: "badge", caption: "1" }, 120, 40, theme);
  },
  header(theme) {
    heading(`Header, ${theme.name}`);
    for (const variant of variantsOf("header")) {
      row(variant, [cell(req("header", { label: "Total Control", icon: "switch", variant, options: ["Bank:B 04", "Tempo:120", "MIDI:Ch 1"] }, "normal", 480, 28, theme), "480×28")]);
      row("", [cell(req("header", { label: "Performance", variant, options: ["Bank:B 04", "Tempo:120"] }, "normal", 480, 40, theme), "480×40, captions above")]);
    }
    row("no title", [cell(req("header", { variant: "bar", options: ["Bank:B 04", "Page:2 / 3", "Tempo:120", "Clock:Int"] }, "normal", 480, 28, theme), "fields only")]);
    row("live fields", [cell(req("header", { label: "Setup", labelLive: false, variant: "bar", options: ["Bank", "Tempo"] }, "normal", 480, 28, theme), "values left for live text")]);
    heading(`Pager, ${theme.name}`);
    for (const variant of variantsOf("pager")) {
      row(variant, [0, 1, 2].map((value) => cell(req("pager", { variant, count: 3 }, "normal", 120, 24, theme, value), `page ${value + 1}`)).concat([
        cell(req("pager", { variant, count: 5, arrows: true, tone: "accent" }, "normal", 160, 32, theme, 3), "arrows, accent"),
        cell(req("pager", { variant, count: 5 }, "on", 120, 24, theme), "on = all"),
        cell(req("pager", { variant, count: 5 }, "disabled", 120, 24, theme, 1), "disabled"),
      ]));
    }
    heading(`Banner, ${theme.name}`);
    for (const variant of variantsOf("banner")) {
      row(variant, (["accent", "positive", "warning", "danger"] as const).map((tone) =>
        cell(req("banner", { label: { accent: "MIDI clock found", positive: "Preset stored", warning: "No MIDI clock", danger: "Loop 4 overload" }[tone], variant, tone }, "normal", 200, 36, theme), tone)));
    }
    row("with second text", [cell(req("banner", { label: "Preset stored", detail: "B 04 · 3", variant: "tonal", tone: "positive" }, "normal", 300, 36, theme), "300×36"), cell(req("banner", { label: "Saved", variant: "filled", tone: "positive" }, "normal", 120, 28, theme), "120×28")]);
  },
  controls(theme) {
    heading(`Segmented, ${theme.name}`);
    for (const variant of variantsOf("segmented")) {
      row(variant, [
        cell(req("segmented", { variant, options: ["Clean", "Drive", "Lead"] }, "normal", 200, 40, theme, 0), "first"),
        cell(req("segmented", { variant, options: ["Clean", "Drive", "Lead"] }, "normal", 200, 40, theme, 1), "second"),
        cell(req("segmented", { variant, options: ["icon:previous", "icon:play", "icon:stop", "icon:record"], tone: "positive" }, "normal", 200, 40, theme, 1), "icons"),
        cell(req("segmented", { variant, options: ["A", "B"] }, "on", 100, 32, theme), "on = all"),
        cell(req("segmented", { variant, options: ["Clean", "Drive", "Lead"] }, "disabled", 200, 40, theme, 1), "disabled"),
      ]);
    }
    heading(`Stepper, ${theme.name}`);
    for (const variant of variantsOf("stepper")) {
      row(variant, [
        cell(req("stepper", { variant, label: "120", labelLive: false }, "normal", 160, 44, theme), "normal"),
        cell(req("stepper", { variant, label: "120", labelLive: false }, "pressed", 160, 44, theme, 1), "plus pressed"),
        cell(req("stepper", { variant, label: "12", labelLive: false, caption: "Channel", tone: "accent" }, "normal", 160, 48, theme), "caption"),
        cell(req("stepper", { variant, label: "4", labelLive: false }, "normal", 120, 32, theme), "120×32"),
        cell(req("stepper", { variant, label: "120", labelLive: false }, "disabled", 160, 44, theme), "disabled"),
      ]);
    }
    heading(`Slider, ${theme.name}`);
    for (const variant of variantsOf("slider")) {
      row(variant, [
        cell(req("slider", { variant }, "normal", 180, 40, theme, 0.35), "35%"),
        cell(req("slider", { variant, icon: "volume", readout: true, detail: "72", detailLive: false }, "normal", 220, 40, theme, 0.72), "icon and value"),
        cell(req("slider", { variant, tone: "positive" }, "pressed", 180, 40, theme, 0.6), "pressed"),
        cell(req("slider", { variant }, "disabled", 180, 40, theme, 0.5), "disabled"),
        cell(req("slider", { variant }, "normal", 40, 120, theme, 0.7), "upright"),
        cell({ ...req("slider", { variant }, "normal", 180, 40, theme, 0.5), part: "track" }, "part: track"),
        cell({ ...req("slider", { variant }, "normal", 34, 34, theme, 0.5), part: "thumb" }, "thumb"),
      ]);
    }
  },
  meters(theme) {
    heading(`Meter, ${theme.name}`);
    for (const variant of ["bar", "segments"]) {
      row(variant, [
        cell(req("meter", { variant }, "normal", 180, 24, theme, 0.6), "60%"),
        cell(req("meter", { variant, zones: true }, "normal", 180, 24, theme, 0.95), "zones, 95%"),
        cell(req("meter", { variant, zones: true, caption: "In", readout: true, label: "-6", labelLive: false }, "normal", 220, 32, theme, 0.75), "caption and value"),
        cell(req("meter", { variant }, "normal", 180, 12, theme, 0), "empty, 12 high"),
        cell(req("meter", { variant }, "normal", 180, 12, theme, 1), "full"),
        cell(req("meter", { variant }, "disabled", 180, 24, theme, 0.6), "disabled"),
        cell(req("meter", { variant, zones: true }, "normal", 20, 100, theme, 0.8), "upright"),
        cell(req("meter", { variant, zones: true }, "normal", 20, 100, theme, 1), ""),
      ]);
    }
    row("arc", [
      cell(req("meter", { variant: "arc", label: "120", labelLive: false, caption: "BPM", tone: "accent" }, "normal", 120, 96, theme, 0.55), "120×96"),
      cell(req("meter", { variant: "arc", label: "-3", labelLive: false, caption: "dB", zones: true }, "normal", 120, 96, theme, 0.93), "zones"),
      cell(req("meter", { variant: "arc", label: "64", labelLive: false }, "normal", 80, 64, theme, 0.5), "80×64"),
      cell(req("meter", { variant: "arc", label: "0", labelLive: false }, "normal", 120, 96, theme, 0), "empty"),
      cell(req("meter", { variant: "arc", label: "64", labelLive: false }, "disabled", 120, 96, theme, 0.5), "disabled"),
    ]);
    heading(`Field, ${theme.name}`);
    for (const variant of variantsOf("field")) {
      row(variant, [
        cell(req("field", { variant, label: "Lead Solo", labelLive: false, caption: "Name", icon: "edit" }, "normal", 180, 44, theme), "normal"),
        cell(req("field", { variant, label: "Lead Solo", labelLive: false, caption: "Name", icon: "edit" }, "pressed", 180, 44, theme), "pressed = being edited"),
        cell(req("field", { variant, label: "12", labelLive: false, caption: "Channel" }, "normal", 140, 32, theme), "caption beside"),
        cell(req("field", { variant, label: "Lead Solo", labelLive: false, caption: "Name", icon: "edit" }, "disabled", 180, 44, theme), "disabled"),
      ]);
    }
  },
  panels(theme) {
    heading(`List row, ${theme.name}`);
    for (const variant of variantsOf("list")) {
      row(variant, statesOf("list").map((state) => cell(req("list", { variant, label: "Brightness", detail: "80 %", icon: "sun" }, state, 230, 40, theme), state)));
    }
    const rows = el("div", "display:inline-block;margin:4px 0 0 120px;");
    const { canvas, ctx } = canvasOf(240, 4 * 36);
    drawBackdrop(ctx, { ...theme, backdrop: "plain" }, 240, 144);
    [["MIDI channel", "1", "midi"], ["Tempo source", "Internal", "clock"], ["Bluetooth", "On", "bluetooth"], ["About", "", "info"]].forEach(([label, detail, icon], i) =>
      drawBlock(ctx, req("list", { label, detail, icon }, i === 1 ? "on" : "normal", 240, 36, theme), 0, i * 36));
    toDisplay(ctx, "dither");
    rows.append(canvas, el("div", "font-size:10px;color:#64748b;margin-top:2px;", "four plain rows as a settings page"));
    root.append(rows);
    heading(`Dialog, ${theme.name}`);
    const look = { label: "Overwrite preset?", detail: "Preset 12 already holds settings. Storing replaces them.", options: ["Cancel", "Store"] };
    for (const variant of variantsOf("dialog")) {
      row(variant, [
        cell(req("dialog", { ...look, variant }, "normal", 300, 150, theme), "normal"),
        cell(req("dialog", { ...look, variant, icon: "warning", tone: "danger", label: "Delete bank B?", detail: "All eight presets in it are removed.", options: ["Cancel", "Delete"] }, "pressed", 300, 150, theme, 1), "danger, last pressed"),
        cell(req("dialog", { variant, label: "Pair device?", detail: "Total Control 2", options: ["No", "Yes"], tone: "positive" }, "normal", 200, 100, theme), "200×100"),
      ]);
    }
  },
  zoom(theme) {
    heading(`Details, 4× enlarged, as the display shows them, ${theme.name}`);
    const items: [ArtRequest, string][] = [
      [req("toggle", { label: "Delay", variant: "fill" }, "normal", 63, 49, theme), "toggle off"],
      [req("toggle", { label: "Delay", variant: "fill" }, "on", 63, 49, theme), "on"],
      [req("toggle", { label: "Verb", variant: "lamp" }, "on", 63, 49, theme), "lamp on"],
      [req("toggle", { label: "Mod", variant: "bar" }, "on", 63, 49, theme), "bar on"],
      [req("button", { icon: "edit", variant: "ghost" }, "normal", 60, 60, theme), "icon 32"],
      [req("button", { icon: "settings", variant: "tonal" }, "normal", 40, 40, theme), "icon 24"],
      [req("tile", { label: "Lead", labelLive: false, variant: "badge", caption: "3" }, "on", 120, 40, theme), "tile chosen"],
      [req("meter", { variant: "bar", zones: true }, "normal", 120, 20, theme, 0.8), "meter"],
      [req("slider", { variant: "line" }, "normal", 120, 36, theme, 0.6), "slider"],
      [req("segmented", { options: ["A", "B", "C"] }, "normal", 120, 36, theme, 1), "segmented"],
      [req("meter", { variant: "arc", label: "120", labelLive: false, caption: "BPM", tone: "accent" }, "normal", 100, 80, theme, 0.6), "arc"],
      [req("stepper", { label: "12", labelLive: false }, "normal", 120, 40, theme), "stepper"],
    ];
    const line = el("div", "display:flex;flex-wrap:wrap;gap:8px;width:1240px;");
    for (const [request, caption] of items) {
      const { canvas, ctx } = canvasOf(request.width + 2 * PAD, request.height + 2 * PAD, 4 * scale);
      drawBackdrop(ctx, request.theme, canvas.width, canvas.height);
      drawBlock(ctx, request, PAD, PAD);
      toDisplay(ctx, "dither");
      const box = el("div", "");
      box.append(canvas, el("div", "font-size:10px;color:#64748b;margin-top:2px;", caption));
      line.append(box);
    }
    root.append(line);
  },
  icons(theme) {
    heading(`Icons (${ICON_NAMES.length})`);
    const text = parseColour(theme.text ?? "#ffffff");
    for (const size of [16, 20, 24, 32]) {
      const perRow = 22;
      const step = size + 12;
      const rows = Math.ceil(ICON_NAMES.length / perRow);
      const { canvas, ctx } = canvasOf(perRow * step + 8, rows * step + 8);
      drawBackdrop(ctx, { ...theme, backdrop: "plain" }, canvas.width, canvas.height);
      ICON_NAMES.forEach((name, i) => drawIcon(ctx, name, 10 + (i % perRow) * step, 10 + Math.floor(i / perRow) * step, size, text));
      root.append(el("div", "margin:8px 0 4px;", `${size} px`), canvas);
    }
    const names = el("div", "white-space:normal;width:760px;margin-top:8px;color:#64748b;", ICON_NAMES.join("  "));
    root.append(names);
  },
  main(theme) {
    heading(`A main page built from blocks, ${theme.name}`);
    const line = el("div", "display:flex;gap:10px;");
    for (const display of ["none", "dither"] as Display[]) {
      const { canvas, ctx } = canvasOf(480, 272);
      mainPage(ctx, theme, "live");
      toDisplay(ctx, display);
      const box = el("div", "");
      box.append(canvas, el("div", "margin-top:3px;", display === "none" ? "as drawn" : "on the display (RGB565, ordered dither)"));
      line.append(box);
    }
    root.append(line);
  },
  sheets(theme) {
    heading(`The two state sheets of that page, ${theme.name}`);
    const line = el("div", "display:flex;gap:10px;");
    for (const which of ["normal", "lit"] as const) {
      const { canvas, ctx } = canvasOf(480, 272);
      mainPage(ctx, theme, which);
      toDisplay(ctx, "dither");
      const box = el("div", "");
      box.append(canvas, el("div", "margin-top:3px;", which === "normal" ? "every block idle (picture 2)" : "every block lit (picture 3)"));
      line.append(box);
    }
    root.append(line);
  },
  dither(theme) {
    heading("RGB565: a fade and a page corner, 3× enlarged");
    const fade: Theme = { ...theme, backdrop: "fade" };
    for (const display of ["none", "plain", "dither", "diffusion"] as Display[]) {
      const { canvas, ctx } = canvasOf(240, 90, 3 * scale);
      drawBackdrop(ctx, fade, 480, 90);
      drawBlock(ctx, req("toggle", { label: "Delay", variant: "fill" }, "on", 63, 49, fade), 8, 8);
      drawBlock(ctx, req("toggle", { label: "Verb", variant: "lamp" }, "on", 63, 49, fade), 76, 8);
      drawBlock(ctx, req("tile", { label: "Lead", labelLive: false, variant: "plate" }, "on", 90, 40, fade), 144, 12);
      toDisplay(ctx, display);
      const names = { none: "as drawn (24-bit)", plain: "nearest colour", dither: "ordered 4×4 (what we use)", diffusion: "error diffusion" };
      root.append(el("div", "margin:8px 0 3px;", names[display]), canvas);
    }
  },
  component: componentSection,
  async checks() {
    (window as unknown as { galleryDone: unknown }).galleryDone = { checks: await runChecks() };
  },
};

// One section per theme for the things that depend on it.
const themed = ["button", "toggle", "tile", "header", "controls", "meters", "panels", "zoom", "main"];
const all: string[] = [];
for (const name of Object.keys(sections)) {
  if (name === "checks") continue;
  if (themed.includes(name)) THEMES.forEach((_, i) => all.push(i ? `${name}-${i}` : name));
  else all.push(name);
}
all.push("checks");

async function show(): Promise<void> {
  const hash = location.hash.slice(1) || "button";
  const w = window as unknown as { galleryDone: unknown; gallerySections: string[]; galleryKinds: string[] };
  w.gallerySections = all;
  w.galleryKinds = DRAWABLE_KINDS;
  if (hash === "list") {
    w.galleryDone = { w: 10, h: 10 };
    return;
  }
  const [name, themeIndex] = hash.split("-");
  const theme = THEMES[Number(themeIndex ?? 0)] ?? DEFAULT_THEME;
  await sections[name]?.(theme);
  if (name !== "checks") {
    const r = root.getBoundingClientRect();
    w.galleryDone = { w: Math.ceil(r.width), h: Math.ceil(r.height) };
  }
}

void show();
