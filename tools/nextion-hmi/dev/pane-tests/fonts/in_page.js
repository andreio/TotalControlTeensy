// Runs in the harness page (see harness.html): helpers the test scripts call through the DevTools protocol.
// `H` holds the modules under test.
window.T = {
  b64(bytes) { let s = ""; for (let i = 0; i < bytes.length; i += 0x8000) s += String.fromCharCode(...bytes.subarray(i, i + 0x8000)); return btoa(s); },
  unb64(text) { return Uint8Array.from(atob(text), (c) => c.charCodeAt(0)); },
  typefaces: {}, fonts: {},
  async typeface(key, source) {
    T.typefaces[key] = await H.gen.loadTypeface(typeof source === "string" ? T.unb64(source) : source);
    const { file, face, ...rest } = T.typefaces[key];
    return { ...rest, file: file ? { format: file.format, family: file.family, unitsPerEm: file.unitsPerEm, ascent: file.ascent, descent: file.descent, coverage: file.coverage, vdmx: !!file.vdmx } : null, metrics: H.gen.measureTypeface(T.typefaces[key]) };
  },
  async digest(font) {
    const parts = []; let pixels = 0;
    for (const g of font.glyphs) {
      parts.push(Uint8Array.of(g.code & 255, g.code >> 8, g.advance, g.left, g.right));
      parts.push(Uint8Array.from(g.levels, (l) => H.gen.levelCoverage(l))); pixels += g.levels.length;
    }
    const all = new Uint8Array(parts.reduce((n, p) => n + p.length, 0)); let at = 0;
    for (const p of parts) { all.set(p, at); at += p.length; }
    const hash = new Uint8Array(await crypto.subtle.digest("SHA-256", all));
    return { hash: Array.from(hash, (b) => b.toString(16).padStart(2, "0")).join(""), pixels };
  },
  async make(key, typefaceKey, options, wish) {
    const typeface = T.typefaces[typefaceKey];
    let suggestion = null;
    if (wish) { suggestion = H.gen.suggestFontOptions({ typeface, ...wish }); options = { ...suggestion.options, ...options }; }
    const t0 = performance.now();
    const made = H.gen.generateFont({ typeface, ...options });
    const ms = performance.now() - t0;
    T.fonts[key] = made;
    const again = H.gen.readZi(made.bytes);
    let same = again.glyphs.length === made.font.glyphs.length;
    for (let i = 0; same && i < again.glyphs.length; i++) {
      const a = again.glyphs[i], b = made.font.glyphs[i];
      same = a.code === b.code && a.advance === b.advance && a.left === b.left && a.right === b.right && a.levels.length === b.levels.length && a.levels.every((v, k) => v === b.levels[k]);
    }
    const { bytes, font, ...info } = made;
    if (suggestion) { const { options: _, ...rest } = suggestion; info.suggestion = rest; }
    return { ...info, ms: Math.round(ms), size: bytes.length, glyphs: font.glyphs.length, range: font.range, readBackSame: same, b64: T.b64(bytes), ...(await T.digest(font)) };
  },
  // The server's atlas of font `id` against the generated glyphs.
  async atlasCheck(session, id, key) {
    const font = T.fonts[key].font;
    const extra = font.glyphs.map((g) => g.code).filter((c) => c >= 0x250);
    const answer = await (await fetch(H.HMI_SERVER + "/api/font?session=" + session + "&id=" + id + (extra.length ? "&extra=" + extra.join(",") : ""))).json();
    const image = new Image(); image.src = answer.atlas; await image.decode();
    const canvas = document.createElement("canvas"); canvas.width = image.naturalWidth; canvas.height = image.naturalHeight;
    const context = canvas.getContext("2d", { willReadFrequently: true }); context.drawImage(image, 0, 0);
    const data = context.getImageData(0, 0, canvas.width, canvas.height).data;
    let glyphs = 0, pixels = 0, badGlyphs = 0, badPixels = 0, absent = 0;
    for (const g of font.glyphs) {
      const cell = answer.glyphs[g.code];
      if (!cell) { absent++; continue; }
      glyphs++;
      const w = g.left + g.advance + g.right;
      let bad = cell.w !== w || cell.h !== font.height || cell.advance !== g.advance || cell.left !== g.left ? 1 : 0;
      for (let y = 0; !bad && y < font.height; y++) for (let x = 0; x < w; x++) {
        pixels++;
        if (data[((cell.y + y) * canvas.width + cell.x + x) * 4 + 3] !== H.gen.levelCoverage(g.levels[y * w + x])) { badPixels++; bad = 2; }
      }
      if (bad) badGlyphs++;
    }
    const mine = H.gen.atlasFromZi(T.fonts[key].bytes);
    return { glyphs, pixels, badGlyphs, badPixels, absent, height: answer.height, encoding: answer.encoding, missingAdvance: answer.missingAdvance, codeMask: answer.codeMask,
             sameMetrics: mine.height === answer.height && mine.encoding === answer.encoding && mine.missingAdvance === answer.missingAdvance && mine.codeMask === answer.codeMask };
  },
  // A font the editor's own generator made against ours from the same typeface and height.
  async reference(typefaceKey, editorB64, sample) {
    const theirs = H.gen.readZi(T.unb64(editorB64));
    const typeface = T.typefaces[typefaceKey];
    const characters = theirs.encoding === "ascii" ? "ascii" : { codes: theirs.glyphs.map((g) => g.code) };
    const made = H.gen.generateFont({ typeface, height: theirs.height, characters, antialias: theirs.antialias, name: "ours" });
    const ours = made.font, h = theirs.height;
    const byCode = new Map(ours.glyphs.map((g) => [g.code, g]));
    const rowsOf = (g) => { const w = g.left + g.advance + g.right; let first = -1, last = -1; for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) if (g.levels[y * w + x]) { if (first < 0) first = y; last = y; } return [first, last]; };
    if (!byCode.has(72) || !theirs.glyphs.some((g) => g.code === 72)) throw new Error("no capital H to compare the baseline with");
    const capital = (font) => rowsOf(font.glyphs.find((g) => g.code === 72));
    const [theirTop, theirBottom] = capital(theirs), [ourTop, ourBottom] = capital(ours);
    const shift = (theirBottom - ourBottom);            // rows ours would have to move down to share the baseline
    let glyphs = 0, advanceSame = 0, advanceOff1 = 0, leftSame = 0, rightSame = 0, penTheirs = 0, penOurs = 0;
    const tally = () => ({ union: 0, equal: 0, within1: 0, sum: 0, levelsTheirs: 0, levelsOurs: 0 });
    const asIs = tally(), aligned = tally();
    const at = (g, column, row) => { const w = g.left + g.advance + g.right, x = column + g.left; return x < 0 || x >= w || row < 0 || row >= h ? 0 : g.levels[row * w + x]; };
    for (const a of theirs.glyphs) {
      const b = byCode.get(a.code);
      if (!b) continue;
      glyphs++;
      if (a.advance === b.advance) advanceSame++; else if (Math.abs(a.advance - b.advance) === 1) advanceOff1++;
      if (a.left === b.left) leftSame++;
      if (a.right === b.right) rightSame++;
      penTheirs += a.advance; penOurs += b.advance;
      const from = -Math.max(a.left, b.left), to = Math.max(a.advance + a.right, b.advance + b.right);
      for (const [t, dy] of [[asIs, 0], [aligned, shift]]) {
        for (let row = 0; row < h; row++) for (let column = from; column < to; column++) {
          const p = at(a, column, row), q = at(b, column, row - dy);
          if (!p && !q) continue;
          t.union++; t.sum += Math.abs(p - q); t.levelsTheirs += p; t.levelsOurs += q;
          if (p === q) t.equal++;
          if (Math.abs(p - q) <= 1) t.within1++;
        }
      }
    }
    const summary = (t) => ({ inkPixels: t.union, equal: +(100 * t.equal / t.union).toFixed(1), within1Level: +(100 * t.within1 / t.union).toFixed(1), meanLevelDifference: +(t.sum / t.union).toFixed(2), inkRatio: +(t.levelsOurs / t.levelsTheirs).toFixed(3) });
    // A line in both, the editor's on top, 3x, on dark and on light.
    const codes = Array.from(sample, (c) => c.codePointAt(0));
    const atlases = [H.gen.atlasFromZi(theirs), H.gen.atlasFromZi(ours)];
    const width = Math.max(...atlases.map((atlas) => codes.reduce((sum, code) => sum + (atlas.glyphs[code]?.advance ?? atlas.missingAdvance), 0))) + 8;
    const line = document.createElement("canvas"); line.width = width * 2; line.height = h * 2 + 6;
    const context = line.getContext("2d");
    context.fillStyle = "#000"; context.fillRect(0, 0, width, line.height); context.fillStyle = "#fff"; context.fillRect(width, 0, width, line.height);
    atlases.forEach((atlas, index) => { H.drawGlyphs(context, atlas, codes, 4, 2 + index * (h + 2), "#ffffff", 0); H.drawGlyphs(context, atlas, codes, width + 4, 2 + index * (h + 2), "#000000", 0); });
    const sheet = document.createElement("canvas"); sheet.width = line.width * 3; sheet.height = line.height * 3;
    const big = sheet.getContext("2d"); big.imageSmoothingEnabled = false; big.drawImage(line, 0, 0, sheet.width, sheet.height);
    return { height: h, glyphs, emOurs: +made.emSize.toFixed(3), baselineOurs: made.baseline, baselineShiftOurs: made.baselineShift,
             capitalRowsTheirs: [theirTop, theirBottom], capitalRowsOurs: [ourTop, ourBottom],
             advanceSame, advanceOff1, leftSame, rightSame, lineWidthRatio: +(penOurs / penTheirs).toFixed(4),
             sizeTheirs: T.unb64(editorB64).length, sizeOurs: made.bytes.length,
             asPlaced: summary(asIs), baselinesAligned: shift ? summary(aligned) : null, sheet: sheet.toDataURL("image/png") };
  },
  // The FontGenerator component in a frame like the dialog it will sit in.
  mount(props) {
    const e = H.React.createElement;
    T.added = null;
    T.root?.unmount();
    T.root = H.createRoot(document.getElementById("root"));
    // Sizes as inline styles: the app's Tailwind build only has the classes the app itself uses.
    T.root.render(e("div", { className: "rounded-lg border border-slate-700 bg-slate-900 p-5 shadow-2xl", style: { width: 560, margin: "24px auto" } },
      e("h2", { className: "mb-3 text-base font-semibold text-slate-50" }, "Make a font"),
      e(H.gen.FontGenerator, { ...props, onCancel: () => {}, onAdd: (font) => { T.added = { fileName: font.fileName, size: font.bytes.length, b64: T.b64(font.bytes) }; } })));
    return true;
  },
  // Give the component's file input a file, as choosing one would.
  chooseFile(name, b64) {
    const input = document.querySelector("[data-font-generator] input[type=file]");
    const transfer = new DataTransfer();
    transfer.items.add(new File([T.unb64(b64)], name));
    input.files = transfer.files;
    input.dispatchEvent(new Event("change", { bubbles: true }));
    return true;
  },
  // Type into a controlled input.
  setInput(selector, value) {
    const input = document.querySelector(selector);
    Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, "value").set.call(input, value);
    input.dispatchEvent(new Event("input", { bubbles: true }));
    return true;
  },
  // How much of a preview canvas is drawn on, and with what colour.
  previewInk(kind) {
    const canvas = document.querySelector("[data-font-preview=" + kind + "] canvas");
    const data = canvas.getContext("2d").getImageData(0, 0, canvas.width, canvas.height).data;
    let ink = 0, r = 0;
    for (let i = 0; i < data.length; i += 4) if (data[i + 3]) { ink++; r = Math.max(r, data[i]); }
    return { w: canvas.width, h: canvas.height, ink, brightest: r };
  },
  // One component as the pane draws it, as a PNG data URL of the component's rectangle.
  async render(project, pageIndex, componentIndex) {
    const component = project.pages[pageIndex].components[componentIndex];
    const value = (name) => component.attributes.find((a) => a.name === name).value;
    const store = H.fontStoreFor(project.session);
    const provider = (id) => { const font = project.fonts.find((f) => f.id === id); return font ? store.atlas(font) : undefined; };
    const canvas = document.createElement("canvas"); canvas.width = value("w"); canvas.height = value("h");
    const context = canvas.getContext("2d");
    const draw = () => { context.setTransform(1, 0, 0, 1, 0, 0); context.clearRect(0, 0, canvas.width, canvas.height); context.translate(-value("x"), -value("y")); H.drawComponent(context, component, new Map(), project.fonts, { fontProvider: provider }); };
    // The first passes fetch the atlas and any characters beyond its default range.
    for (let pass = 0; pass < 40; pass++) {
      draw();
      await new Promise((r) => setTimeout(r, 150));
      if (provider(value("font")) && !store.busy) break;
    }
    draw();
    return { url: canvas.toDataURL("image/png"), atlas: !!provider(value("font")) };
  },
  async pixels(url) {
    const image = new Image(); image.src = url; await image.decode();
    const canvas = document.createElement("canvas"); canvas.width = image.naturalWidth; canvas.height = image.naturalHeight;
    const context = canvas.getContext("2d", { willReadFrequently: true }); context.drawImage(image, 0, 0);
    return { w: canvas.width, h: canvas.height, data: context.getImageData(0, 0, canvas.width, canvas.height).data, canvas };
  },
  // Pixel comparison of the editor's picture and the pane's, and a sheet showing both and where they differ.
  async compare(editorUrl, paneUrl) {
    const a = await T.pixels(editorUrl), b = await T.pixels(paneUrl);
    if (a.w !== b.w || a.h !== b.h) return { sameSize: false, editor: [a.w, a.h], pane: [b.w, b.h] };
    let differ = 0, over8 = 0, most = 0, ink = 0;
    const scale = 3, sheet = document.createElement("canvas"); sheet.width = a.w * scale; sheet.height = a.h * scale * 3 + 8;
    const context = sheet.getContext("2d"); context.imageSmoothingEnabled = false; context.fillStyle = "#334155"; context.fillRect(0, 0, sheet.width, sheet.height);
    context.drawImage(a.canvas, 0, 0, a.w * scale, a.h * scale); context.drawImage(b.canvas, 0, a.h * scale + 4, a.w * scale, a.h * scale);
    const diff = context.createImageData(a.w, a.h);
    const bg = [a.data[0], a.data[1], a.data[2]];
    for (let i = 0; i < a.data.length; i += 4) {
      const d = Math.max(Math.abs(a.data[i] - b.data[i]), Math.abs(a.data[i + 1] - b.data[i + 1]), Math.abs(a.data[i + 2] - b.data[i + 2]));
      if (a.data[i] !== bg[0] || a.data[i + 1] !== bg[1] || a.data[i + 2] !== bg[2]) ink++;
      if (d) differ++; if (d > 8) over8++; most = Math.max(most, d);
      diff.data[i] = d > 8 ? 255 : d ? 255 : 0; diff.data[i + 1] = d > 8 ? 0 : d ? 200 : 0; diff.data[i + 2] = 0; diff.data[i + 3] = 255;
    }
    const small = document.createElement("canvas"); small.width = a.w; small.height = a.h; small.getContext("2d").putImageData(diff, 0, 0);
    context.drawImage(small, 0, (a.h * scale + 4) * 2, a.w * scale, a.h * scale);
    return { sameSize: true, w: a.w, h: a.h, pixels: a.w * a.h, ink, differ, over8, most, sheet: sheet.toDataURL("image/png") };
  },
};
true;
