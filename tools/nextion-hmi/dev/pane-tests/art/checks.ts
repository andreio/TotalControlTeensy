// Pixel checks: the promises the art makes to the block engine.

import {
  ArtRequest,
  BlockKind,
  DRAWABLE_KINDS,
  ICON_NAMES,
  THEMES,
  artHash,
  defaultLook,
  drawBlock,
  encodePng,
  labelBoxes,
  lookFields,
  partBoxes,
  quantise565,
  renderBlock,
  renderSheet,
  statesOf,
  clearArtCache,
} from "@art/index";
import { mainItems } from "./pages";

type Check = { name: string; ok: boolean; detail?: string };

const SIZES: [number, number][] = [
  [60, 60],
  [120, 40],
  [63, 49],
  [35, 56],
  [240, 32],
  [17, 9],
  [1, 1],
  [300, 160],
];

function requests(): ArtRequest[] {
  const out: ArtRequest[] = [];
  for (const theme of THEMES) {
    for (const kind of DRAWABLE_KINDS) {
      const variants = (lookFields(kind).find((f) => f.key === "variant")?.choices ?? [{ value: undefined }]).map((c) => c.value as string | undefined);
      for (const variant of variants) {
        for (const state of statesOf(kind)) {
          for (const [width, height] of SIZES) {
            for (const value of [undefined, 0, 0.5, 1, 2]) {
              if (value !== undefined && theme !== THEMES[0]) continue;
              out.push({ kind, look: { ...defaultLook(kind, theme), variant, icon: "edit", caption: "Cap", detail: "Detail text" }, theme, state, width, height, value });
            }
          }
        }
      }
    }
  }
  return out;
}

const same = (a: Uint8Array | Uint8ClampedArray, b: Uint8Array | Uint8ClampedArray) => a.length === b.length && a.every((v, i) => v === b[i]);

async function decodePng(bytes: Uint8Array): Promise<ImageData> {
  const bitmap = await createImageBitmap(new Blob([bytes], { type: "image/png" }), { premultiplyAlpha: "none", colorSpaceConversion: "none" });
  const canvas = new OffscreenCanvas(bitmap.width, bitmap.height);
  const ctx = canvas.getContext("2d")!;
  ctx.drawImage(bitmap, 0, 0);
  return ctx.getImageData(0, 0, bitmap.width, bitmap.height);
}

export async function runChecks(): Promise<Check[]> {
  const checks: Check[] = [];
  const all = requests();

  // 1. Never outside the box: draw in the middle of a larger canvas and look at the rim.
  {
    let bad = "";
    const M = 12;
    for (const r of all) {
      const canvas = new OffscreenCanvas(r.width + 2 * M, r.height + 2 * M);
      const ctx = canvas.getContext("2d", { willReadFrequently: true })!;
      drawBlock(ctx, r, M, M);
      const d = ctx.getImageData(0, 0, canvas.width, canvas.height).data;
      outer: for (let y = 0; y < canvas.height; y++) {
        for (let x = 0; x < canvas.width; x++) {
          const inside = x >= M && x < M + r.width && y >= M && y < M + r.height;
          if (!inside && d[(y * canvas.width + x) * 4 + 3] !== 0) {
            bad = `${r.kind}/${r.look.variant}/${r.state} ${r.width}x${r.height} at ${x - M},${y - M}`;
            break outer;
          }
        }
      }
      if (bad) break;
    }
    checks.push({ name: `drawBlock stays inside its box (${all.length} drawings)`, ok: !bad, detail: bad });
  }

  // 2. The same request gives the same PNG bytes: twice, and again with the cache emptied.
  {
    let bad = "";
    const sample = all.filter((_, i) => i % 7 === 0);
    for (const r of sample) {
      const a = await encodePng(renderBlock(r, { display: "dither" }));
      const b = await encodePng(renderBlock(r, { display: "dither" }));
      clearArtCache();
      const c = await encodePng(renderBlock(r, { display: "dither" }));
      if (!same(a, b) || !same(a, c)) {
        bad = `${r.kind}/${r.look.variant}/${r.state} ${r.width}x${r.height}`;
        break;
      }
    }
    checks.push({ name: `same request, same PNG bytes (${sample.length} requests, three renders each)`, ok: !bad, detail: bad });
  }

  // 3. Our PNG decodes to the pixels that went in (the browser's decoder as the judge).
  {
    let bad = "";
    let bytes = 0;
    let raw = 0;
    const sheet = renderSheet(480, 272, mainItems(THEMES[0], "live"), { theme: THEMES[0], display: "dither" });
    const images = [sheet, ...all.filter((_, i) => i % 31 === 0).map((r) => renderBlock(r, { display: "dither" }))];
    for (const image of images) {
      const png = await encodePng(image);
      bytes += png.length;
      raw += image.data.length;
      const back = await decodePng(png);
      // Colour under invisible pixels is not kept by a canvas; compare what can be seen.
      let equal = back.width === image.width && back.height === image.height;
      for (let i = 0; equal && i < image.data.length; i += 4) {
        const a = image.data[i + 3];
        if (a !== back.data[i + 3]) equal = false;
        else if (a === 255 && (image.data[i] !== back.data[i] || image.data[i + 1] !== back.data[i + 1] || image.data[i + 2] !== back.data[i + 2])) equal = false;
      }
      if (!equal) {
        bad = `${image.width}x${image.height}`;
        break;
      }
    }
    const sheetPng = await encodePng(sheet);
    checks.push({
      name: `encodePng round trip (${images.length} images)`,
      ok: !bad,
      detail: bad || `${bytes} bytes for ${raw} of pixels; the 480x272 dithered sheet is ${sheetPng.length} bytes`,
    });
  }

  // Pictures for verify_png.py: the sheet in each finish, and one block with transparency.
  {
    const base64 = (bytes: Uint8Array) => {
      let text = "";
      for (let i = 0; i < bytes.length; i += 4096) text += String.fromCharCode(...bytes.subarray(i, i + 4096));
      return btoa(text);
    };
    const theme = THEMES[0];
    const exports: Record<string, string> = {};
    for (const display of ["none", "plain", "dither"] as const) {
      exports[`sheet-${display}`] = base64(await encodePng(renderSheet(480, 272, mainItems(theme, "live"), { theme, display })));
    }
    const raw = renderSheet(480, 272, mainItems(theme, "live"), { theme });
    exports["sheet-diffusion"] = base64(await encodePng(quantise565(raw, "diffusion")));
    const fade = { ...theme, backdrop: "fade" as const };
    exports["fade-plain"] = base64(await encodePng(renderSheet(480, 272, mainItems(fade, "live"), { theme: fade, display: "plain" })));
    exports["fade-dither"] = base64(await encodePng(renderSheet(480, 272, mainItems(fade, "live"), { theme: fade, display: "dither" })));
    exports["fade-diffusion"] = base64(await encodePng(quantise565(renderSheet(480, 272, mainItems(fade, "live"), { theme: fade }), "diffusion")));
    exports["block-alpha"] = base64(await encodePng(renderBlock({ kind: "toggle", look: { label: "Delay", variant: "fill" }, theme, state: "on", width: 63, height: 49 }, { display: "dither" })));
    (window as unknown as { galleryExports: Record<string, string> }).galleryExports = exports;
  }

  // 4. quantise565: only display colours, twice = once, alpha kept.
  {
    let bad = "";
    for (const mode of [false, true, "diffusion"] as const) {
      for (const r of all.filter((_, i) => i % 53 === 0)) {
        const image = renderBlock(r);
        const q = quantise565(image, mode);
        const again = quantise565(q, mode);
        for (let i = 0; i < q.data.length && !bad; i += 4) {
          const [R, G, B, A] = [q.data[i], q.data[i + 1], q.data[i + 2], q.data[i + 3]];
          if (A !== image.data[i + 3]) bad = "alpha changed";
          else if (A && (R !== ((R >> 3) << 3 | R >> 5) || G !== ((G >> 2) << 2 | G >> 6) || B !== ((B >> 3) << 3 | B >> 5))) bad = `not a display colour: ${R},${G},${B}`;
        }
        if (!bad && !same(q.data, again.data)) bad = "quantising twice changed pixels";
        if (bad) {
          bad = `${String(mode)} ${r.kind}/${r.look.variant}/${r.state}: ${bad}`;
          break;
        }
      }
    }
    checks.push({ name: "quantise565 gives display colours, is stable when repeated, keeps alpha", ok: !bad, detail: bad });
  }

  // 5. Flat theme colours need no dithering: a dithered sheet of plain bodies equals the undithered one there.
  {
    const theme = { ...THEMES[0], backdrop: "plain" as const };
    const items = mainItems(theme, "normal");
    const a = renderSheet(480, 272, items, { theme, display: "plain" });
    const b = renderSheet(480, 272, items, { theme, display: "dither" });
    let differ = 0;
    for (let i = 0; i < a.data.length; i += 4) if (a.data[i] !== b.data[i] || a.data[i + 1] !== b.data[i + 1] || a.data[i + 2] !== b.data[i + 2]) differ++;
    const share = differ / (480 * 272);
    checks.push({ name: "flat areas are display colours already (dithering touches edges only)", ok: share < 0.12, detail: `${(share * 100).toFixed(1)}% of the page's pixels change under dithering` });
  }

  // 6. A block cut from the lit sheet over the idle sheet leaves no seam: outside every block the two sheets are identical.
  {
    const theme = THEMES[0];
    const idle = renderSheet(480, 272, mainItems(theme, "normal"), { theme, display: "dither" });
    const lit = renderSheet(480, 272, mainItems(theme, "lit"), { theme, display: "dither" });
    const boxes = mainItems(theme, "normal").map((i) => ({ x: i.x, y: i.y, w: i.request.width, h: i.request.height }));
    let outside = 0;
    let inside = 0;
    for (let y = 0; y < 272; y++) {
      for (let x = 0; x < 480; x++) {
        const i = (y * 480 + x) * 4;
        if (idle.data[i] === lit.data[i] && idle.data[i + 1] === lit.data[i + 1] && idle.data[i + 2] === lit.data[i + 2]) continue;
        if (boxes.some((b) => x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h)) inside++;
        else outside++;
      }
    }
    checks.push({ name: "state sheets differ only inside block boxes", ok: outside === 0 && inside > 0, detail: `${inside} pixels differ inside, ${outside} outside` });

    // And a block dithered alone at its place equals the same region of the dithered sheet, where it is opaque.
    const plain = { ...theme, backdrop: "plain" as const };
    const sheet = renderSheet(480, 272, mainItems(plain, "lit"), { theme: plain, display: "dither" });
    let wrong = 0;
    let compared = 0;
    for (const item of mainItems(plain, "lit")) {
      const own = renderBlock(item.request, { display: "dither", at: { x: item.x, y: item.y } });
      const full = renderBlock(item.request);
      for (let y = 0; y < own.height; y++) {
        for (let x = 0; x < own.width; x++) {
          const i = (y * own.width + x) * 4;
          if (full.data[i + 3] !== 255) continue;
          const j = ((item.y + y) * 480 + item.x + x) * 4;
          compared++;
          if (own.data[i] !== sheet.data[j] || own.data[i + 1] !== sheet.data[j + 1] || own.data[i + 2] !== sheet.data[j + 2]) wrong++;
        }
      }
    }
    checks.push({ name: "a block dithered alone matches the dithered sheet", ok: wrong === 0 && compared > 0, detail: `${compared} opaque pixels compared, ${wrong} differ` });
  }

  // 7. States can be told apart: each state of a kind differs from "normal" in a fair share of its pixels.
  {
    const weak: string[] = [];
    for (const kind of DRAWABLE_KINDS) {
      const variants = (lookFields(kind).find((f) => f.key === "variant")?.choices ?? [{ value: undefined }]).map((c) => c.value as string | undefined);
      for (const variant of variants) {
        const base: ArtRequest = { kind, look: { ...defaultLook(kind, THEMES[0]), variant }, theme: THEMES[0], state: "normal", width: 120, height: 48, value: 0.5 };
        const normal = renderBlock(base).data;
        for (const state of statesOf(kind).slice(1)) {
          const other = renderBlock({ ...base, state }).data;
          let differ = 0;
          for (let i = 0; i < normal.length; i += 4) {
            if (Math.abs(normal[i] - other[i]) + Math.abs(normal[i + 1] - other[i + 1]) + Math.abs(normal[i + 2] - other[i + 2]) + Math.abs(normal[i + 3] - other[i + 3]) > 24) differ++;
          }
          const share = differ / (normal.length / 4);
          if (share < 0.01) weak.push(`${kind}/${variant}/${state} ${(share * 100).toFixed(1)}%`);
        }
      }
    }
    checks.push({ name: "every state differs visibly from normal (at least 1% of pixels)", ok: weak.length === 0, detail: weak.join(", ") });
  }

  // 8. Label and part boxes lie inside the block, and a live label's area is one flat colour.
  {
    let bad = "";
    let boxes = 0;
    for (const r of all) {
      for (const b of [...labelBoxes(r), ...partBoxes(r)]) {
        boxes++;
        if (b.x < 0 || b.y < 0 || b.x + b.w > r.width || b.y + b.h > r.height) {
          bad = `${r.kind}/${r.look.variant}/${r.state} ${r.width}x${r.height}: ${b.part} ${b.x},${b.y} ${b.w}x${b.h}`;
          break;
        }
      }
      if (bad) break;
    }
    checks.push({ name: `label and part boxes inside the block (${boxes} boxes)`, ok: !bad, detail: bad });

    let notFlat = "";
    let areas = 0;
    for (const theme of THEMES) {
      for (const kind of DRAWABLE_KINDS as BlockKind[]) {
        const variants = (lookFields(kind).find((f) => f.key === "variant")?.choices ?? [{ value: undefined }]).map((c) => c.value as string | undefined);
        for (const variant of variants) {
          for (const state of statesOf(kind)) {
            const r: ArtRequest = { kind, look: { ...defaultLook(kind, theme), variant, labelLive: true, detailLive: true, readout: true }, theme, state, width: kind === "dialog" ? 300 : 160, height: kind === "dialog" ? 150 : 48, value: 0.5 };
            const image = renderBlock(r);
            for (const b of labelBoxes(r)) {
              if (b.w < 2 || b.h < 2) continue;
              areas++;
              const at = (x: number, y: number) => {
                const i = (y * image.width + x) * 4;
                return `${image.data[i]},${image.data[i + 1]},${image.data[i + 2]},${image.data[i + 3]}`;
              };
              const first = at(b.x + (b.w >> 1), b.y + (b.h >> 1));
              for (let y = b.y; y < b.y + b.h && !notFlat; y++) {
                for (let x = b.x; x < b.x + b.w; x++) {
                  if (at(x, y) !== first) {
                    notFlat = `${theme.name} ${kind}/${variant}/${state}: ${b.part} at ${x},${y} is ${at(x, y)}, not ${first}`;
                    break;
                  }
                }
              }
            }
          }
        }
      }
    }
    checks.push({ name: `live label areas are one flat colour (${areas} areas)`, ok: !notFlat, detail: notFlat });
  }

  // 9. artHash: equal values, equal hash, whatever the key order; different values differ.
  {
    const a = artHash({ kind: "button", look: { label: "A", icon: undefined }, w: 1 });
    const b = artHash({ w: 1, look: { label: "A" }, kind: "button" });
    const c = artHash({ kind: "button", look: { label: "B" }, w: 1 });
    const hashes = new Set(all.map((r) => artHash(r)));
    const distinct = new Set(all.map((r) => JSON.stringify(r))).size;
    checks.push({ name: "artHash is stable and tells requests apart", ok: a === b && a !== c && /^[0-9a-f]{12}$/.test(a) && hashes.size === distinct, detail: `${a}; ${hashes.size} hashes for ${distinct} distinct requests` });
  }

  checks.push({ name: "icons", ok: ICON_NAMES.length >= 40, detail: `${ICON_NAMES.length} icons` });
  return checks;
}
