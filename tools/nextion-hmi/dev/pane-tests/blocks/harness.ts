// A few lines of test harness and the stand-ins the block tests and scripts
// share, so that they need no packages and no browser.
import { readFileSync } from "node:fs";
import { join } from "node:path";
import type { Catalog, DisplayProject, FirmwareInfo, Picture } from "@pane/api";
import type { ArtApi, BlockContext, PictureIo, PictureJob, RenderedPicture } from "@pane/blocks";
import type { ArtRequest, BlockKind, BlockState, LabelBox, NamedLabelBox, PartBox } from "@pane/blocks/art/types";

function stable(value: unknown): string {
  return JSON.stringify(value, (_, v) =>
    v && typeof v === "object" && !Array.isArray(v)
      ? Object.fromEntries(Object.keys(v).sort().map((k) => [k, (v as Record<string, unknown>)[k]]))
      : v
  );
}

let failed = 0;
let passed = 0;
const groups: string[] = [];

export function group(name: string, body: () => void) {
  groups.push(name);
  try {
    body();
  } catch (error) {
    failed++;
    console.log(`FAIL ${groups.join(" › ")}: threw ${error instanceof Error ? error.stack : String(error)}`);
  }
  groups.pop();
}

export async function groupAsync(name: string, body: () => Promise<void>) {
  groups.push(name);
  try {
    await body();
  } catch (error) {
    failed++;
    console.log(`FAIL ${groups.join(" › ")}: threw ${error instanceof Error ? error.stack : String(error)}`);
  }
  groups.pop();
}

export function check(what: string, ok: boolean, detail?: unknown) {
  if (ok) {
    passed++;
    return;
  }
  failed++;
  console.log(
    `FAIL ${[...groups, what].join(" › ")}${detail === undefined ? "" : `\n     ${typeof detail === "string" ? detail : JSON.stringify(detail)}`}`
  );
}

/** Equal as data: the order of an object's members doesn't count. */
export function equal<T>(what: string, got: T, want: T) {
  const a = stable(got);
  const b = stable(want);
  check(what, a === b, `got  ${a}\n     want ${b}`);
}

export function throws(what: string, body: () => unknown, pattern?: RegExp) {
  try {
    body();
  } catch (error) {
    const message = error instanceof Error ? error.message : String(error);
    check(what, !pattern || pattern.test(message), `threw: ${message}`);
    return;
  }
  check(what, false, "did not throw");
}

export function done(name: string) {
  console.log(`${failed === 0 ? "ok  " : "FAIL"} ${name}: ${passed} checks passed${failed ? `, ${failed} failed` : ""}`);
  process.exit(failed === 0 ? 0 : 1);
}

// ---- fixtures -------------------------------------------------------------------

const folder = () => {
  const dir = process.env.BLOCKS_JSON;
  if (!dir) throw new Error("BLOCKS_JSON is not set; run the tests through run.sh");
  return dir;
};

const read = <T>(name: string): T => JSON.parse(readFileSync(join(folder(), name), "latin1")) as T;

/** The real project as hmi-server sends it. */
export const realProject = (): DisplayProject => read<DisplayProject>("real.json");

export const catalog = (): Catalog => read<Catalog>("catalog.json");

/** What GET /api/firmware answers for the controller today, cut down to what the tests use. */
export const FIRMWARE: FirmwareInfo = {
  available: true,
  root: "src",
  pages: [
    { name: "MAIN_PAGE", value: 0, at: { file: "nextion_main.h", line: 23 } },
    { name: "PERF1_PAGE", value: 1, at: { file: "nextion_main.h", line: 24 } },
  ],
  touches: [
    { name: "EDIT", value: 3, at: { file: "nextion_main.h", line: 37 }, handledAt: [], pages: [] },
    { name: "L3", value: 14, at: { file: "nextion_main.h", line: 56 }, handledAt: [], pages: [] },
    { name: "P0", value: 21, at: { file: "nextion_main.h", line: 45 }, handledAt: [], pages: [] },
    { name: "NOBODY", value: 39, at: { file: "nextion_main.h", line: 99 }, handledAt: [], pages: [] },
  ],
  commands: [
    { at: { file: "rack.cpp", line: 8 }, format: "r%d.picc=%d", kind: "set", target: "r%d", attribute: "picc", args: "index, toggled ? 3 : 2" },
    { at: { file: "ui.cpp", line: 27 }, format: 'loop%d.txt="%s"', kind: "set", target: "loop%d", attribute: "txt", args: "i, name" },
    { at: { file: "ui.cpp", line: 29 }, format: 'pInf0.txt="Bank %d"', kind: "set", target: "pInf0", attribute: "txt", args: "index" },
    { at: { file: "ui.cpp", line: 62 }, format: "blink.val=%d", kind: "set", target: "blink", attribute: "val", args: "mask" },
    { at: { file: "ui.cpp", line: 45 }, format: "page %d", kind: "page", args: "page" },
  ],
};

// ---- art that draws nothing -------------------------------------------------------

const STATES: Partial<Record<BlockKind, BlockState[]>> = {
  button: ["normal", "pressed"],
  toggle: ["normal", "on"],
  tile: ["normal", "on"],
  banner: ["normal"],
  field: ["normal"],
  meter: ["normal"],
  header: ["normal"],
  stepper: ["normal", "pressed"],
  segmented: ["normal", "on"],
};

function hash(text: string) {
  let h = 0x811c9dc5;
  for (let i = 0; i < text.length; i++) h = Math.imul(h ^ text.charCodeAt(i), 0x01000193) >>> 0;
  return h.toString(16).padStart(8, "0");
}


/**
 * A stand-in for the art code with the contract's signatures. A live label is
 * centred with 4 pixels of padding; a look with an icon and `layout: "inline"`
 * pushes it to the right of the icon, which makes the three-part shape.
 */
export const fakeArt: ArtApi = {
  statesOf: (kind) => STATES[kind] ?? ["normal"],
  // As the real art: a stepper's value is live unless the look says otherwise.
  defaultLook: (kind) => (kind === "stepper" ? { labelLive: true } : {}),
  labelBox(request: ArtRequest): LabelBox | null {
    const { width, height, look } = request;
    const base = { colour: 0xffff, size: Math.min(32, Math.round(height * 0.5)) };
    if (look.icon && look.layout === "inline") {
      return { x: height, y: 4, w: width - height - 4, h: height - 8, align: "left", ...base };
    }
    return { x: 4, y: 4, w: width - 8, h: height - 8, align: look.align ?? "center", ...base };
  },
  // A stepper is minus, a live value, plus; a segmented control one piece per option; a header one live field per option.
  labelBoxes(request: ArtRequest): NamedLabelBox[] {
    const { width, height, look, kind } = request;
    const base = { colour: 0xffff, size: Math.min(32, Math.round(height * 0.5)), align: "center" as const };
    if (kind === "stepper") return [{ part: "label", x: height, y: 2, w: width - 2 * height, h: height - 4, ...base }];
    if (kind === "header") {
      const fields = look.options ?? [];
      const each = Math.floor(width / (fields.length + 1));
      return fields.map((_, i) => ({ part: `field${i}`, x: each * (i + 1), y: 2, w: each - 4, h: height - 4, ...base }));
    }
    if (kind === "segmented") return [];
    const one = look.labelLive ? fakeArt.labelBox(request) : null;
    return one ? [{ ...one, part: "label" }] : [];
  },
  partBoxes(request: ArtRequest): PartBox[] {
    const { width, height, look, kind } = request;
    if (kind === "stepper") return [{ part: "minus", x: 0, y: 0, w: height, h: height }, { part: "plus", x: width - height, y: 0, w: height, h: height }];
    if (kind === "segmented") {
      const options = look.options ?? ["A", "B", "C"];
      const each = Math.floor(width / options.length);
      return options.map((_, i) => ({ part: `segment${i}`, x: each * i, y: 0, w: each, h: height }));
    }
    return [];
  },
  artHash: (value) => hash(stable(value)),
};

export const context = (project: DisplayProject, pictures: Picture[] = project.pictures): BlockContext => ({
  catalog: catalog(),
  art: fakeArt,
  theme: { name: "test" },
  fonts: project.fonts,
  pictures,
});

/** A valid PNG of one colour, small enough to write by hand: enough for the server and the compiler. */
export function plainPng(width: number, height: number, rgba: [number, number, number, number]): Uint8Array {
  // Node only (zlib); the browser uses the art code's encoder.
  // eslint-disable-next-line @typescript-eslint/no-require-imports
  const zlib = require("node:zlib") as typeof import("node:zlib");
  const raw = Buffer.alloc((width * 4 + 1) * height);
  for (let y = 0; y < height; y++) {
    for (let x = 0; x < width; x++) raw.set(rgba, y * (width * 4 + 1) + 1 + x * 4);
  }
  const chunk = (type: string, data: Buffer) => {
    const body = Buffer.concat([Buffer.from(type, "latin1"), data]);
    const out = Buffer.alloc(body.length + 8);
    out.writeUInt32BE(data.length, 0);
    body.copy(out, 4);
    out.writeUInt32BE(zlib.crc32(body) >>> 0, body.length + 4);
    return out;
  };
  const header = Buffer.alloc(13);
  header.writeUInt32BE(width, 0);
  header.writeUInt32BE(height, 4);
  header.set([8, 6, 0, 0, 0], 8);
  return new Uint8Array(
    Buffer.concat([
      Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]),
      chunk("IHDR", header),
      chunk("IDAT", zlib.deflateSync(raw)),
      chunk("IEND", Buffer.alloc(0)),
    ])
  );
}

/** A `render` that paints each job one flat colour taken from its file name. */
export const fakeRender = async (job: PictureJob): Promise<RenderedPicture> => {
  const seed = parseInt(hash(job.fileName).slice(0, 6), 16);
  const colour: [number, number, number, number] = [(seed >> 16) & 0xf8, (seed >> 8) & 0xfc, seed & 0xf8, 255];
  const rgba = new Uint8Array(job.width * job.height * 4);
  for (let i = 0; i < rgba.length; i += 4) rgba.set(colour, i);
  return { width: job.width, height: job.height, rgba, png: plainPng(job.width, job.height, colour) };
};

/** A picture list that behaves like the server's: replace keeps the id, add appends. */
export function fakeStore(pictures: Picture[]): { io: PictureIo; pictures: () => Picture[]; puts: { id: number | null; fileName: string }[] } {
  let list = pictures.map((p) => ({ ...p }));
  const puts: { id: number | null; fileName: string }[] = [];
  const io: PictureIo = {
    render: fakeRender,
    async put({ id, fileName, rendered }) {
      puts.push({ id, fileName });
      const entry = { entry: "x.i", extension: "png", width: rendered.width, height: rendered.height, available: true, fileName, free: false };
      if (id === null) {
        list = [...list, { ...entry, id: list.length }];
        return list.length - 1;
      }
      list = list.map((p) => (p.id === id ? { ...entry, id } : p));
      return id;
    },
  };
  return { io, pictures: () => list, puts };
}
