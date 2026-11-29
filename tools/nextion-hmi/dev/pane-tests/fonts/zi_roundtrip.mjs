// Reads reference .zi fonts with the pane's own code and writes them again:
// the result must be the same bytes. That checks the header layout, the glyph
// table, the padding and both glyph codings against files Nextion Editor made.
//
//   node dev/pane-tests/fonts/zi_roundtrip.mjs DIR_OR_FILE.zi ...
//
// (Node >= 23.6 runs the TypeScript directly.) Exit status 1 if a font that
// should come back identical does not. Fonts this format can't hold (gb2312)
// are skipped and said so.
import { readFileSync, readdirSync, statSync } from "node:fs";
import { join, basename } from "node:path";
import { homedir } from "node:os";

const pane = process.env.PANE_SRC ?? join(homedir(), "projects/totalcontrol/src/editor/displayEditor");
const zi = await import(join(pane, "fonts/generate/zi.ts"));
const { readZi, writeZi, encodeGlyphData, ZI_HEADER_SIZE, ZI_RECORD_SIZE } = zi;

const files = [];
for (const arg of process.argv.slice(2)) {
  if (statSync(arg).isDirectory()) for (const name of readdirSync(arg).sort()) { if (name.endsWith(".zi")) files.push(join(arg, name)); }
  else files.push(arg);
}
if (files.length === 0) { console.error("usage: zi_roundtrip.mjs DIR_OR_FILE.zi ..."); process.exit(2); }

let failed = 0, glyphTotal = 0, glyphSame = 0, fontsSame = 0;
for (const file of files) {
  const bytes = new Uint8Array(readFileSync(file));
  let font;
  try { font = readZi(bytes); }
  catch (error) {
    // One glyph of the 54880-glyph sample is damaged in the file itself; gb2312 is another format.
    console.log(`skip   ${basename(file)}: ${error.message}`);
    // Still compare glyph by glyph where the table can be walked.
    const result = glyphwise(bytes);
    if (result) { glyphTotal += result.total; glyphSame += result.same; console.log(`       glyph data re-encoded: ${result.same} of ${result.total} identical (${result.unreadable} unreadable)`); if (result.same !== result.total) failed++; }
    continue;
  }
  const again = writeZi(font);
  const same = again.length === bytes.length && again.every((b, i) => b === bytes[i]);
  const result = glyphwise(bytes);
  glyphTotal += result.total; glyphSame += result.same;
  if (same) { fontsSame++; console.log(`same   ${basename(file)}  ${font.name} ${font.encoding} ${font.height}px ${font.glyphs.length} glyphs, ${bytes.length} bytes`); }
  else {
    let first = 0; while (first < Math.min(again.length, bytes.length) && again[first] === bytes[first]) first++;
    console.log(`DIFFER ${basename(file)}  ${font.name}: ${bytes.length} bytes in, ${again.length} out, first difference at 0x${first.toString(16)}; glyph data ${result.same} of ${result.total} identical`);
    failed++;
  }
}
console.log(`${fontsSame} of ${files.length} fonts byte-identical; ${glyphSame} of ${glyphTotal} glyphs re-encoded to the same data`);
process.exit(failed ? 1 : 0);

// Decode and re-encode every glyph's data on its own, whatever the header says.
function glyphwise(bytes) {
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const count = view.getUint32(0x0c, true), height = bytes[7], table = ZI_HEADER_SIZE + bytes[0x11];
  let total = 0, same = 0, unreadable = 0;
  const { decodeGlyphData } = zi;
  for (let i = 0; i < count; i++) {
    const r = table + i * ZI_RECORD_SIZE;
    const width = bytes[r + 2] + bytes[r + 3] + bytes[r + 4];
    const offset = view.getUint16(r + 5, true) | (bytes[r + 7] << 16), length = view.getUint16(r + 8, true);
    const data = bytes.subarray(table + offset, table + offset + length);
    let levels;
    try { levels = decodeGlyphData(data, width * height); } catch { unreadable++; continue; }
    total++;
    const again = encodeGlyphData(levels, data[0]);   // in the mode the file used
    if (again.length === data.length && again.every((b, k) => b === data[k])) same++;
  }
  return { total, same, unreadable };
}
