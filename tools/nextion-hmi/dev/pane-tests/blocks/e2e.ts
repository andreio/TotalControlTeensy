// What the two end-to-end scripts share: talking to a test hmi-server the way
// the pane does, saving, compiling, and running the official editor on a file.
import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";
import type { Catalog, DisplayProject, FirmwareInfo, Job, SaveAnswer, ServerStatus } from "@pane/api";
import { Doc, pagesToSave } from "@pane/document";
import type { PictureIo } from "@pane/blocks";
import { fakeRender } from "./harness";

export const SERVER = process.env.BLOCKS_SERVER ?? "http://127.0.0.1:8402";
export const TOOL = process.env.BLOCKS_TOOL ?? "";

let failed = 0;
export function say(what: string, ok: boolean, detail?: unknown) {
  if (!ok) failed++;
  console.log(`${ok ? "ok  " : "FAIL"} ${what}${detail === undefined || ok ? "" : `\n     ${typeof detail === "string" ? detail : JSON.stringify(detail)}`}`);
}
export const finish = (name: string) => {
  console.log(failed === 0 ? `\n${name}: all good` : `\n${name}: ${failed} FAILED`);
  process.exit(failed === 0 ? 0 : 1);
};

async function call<T>(path: string, init?: RequestInit): Promise<T> {
  const response = await fetch(SERVER + path, init);
  const data = (await response.json()) as T & { error?: string };
  if (!response.ok) throw new Error(`${path}: ${response.status} ${data.error ?? ""} ${JSON.stringify(data).slice(0, 600)}`);
  return data;
}
const post = <T>(path: string, body: unknown) =>
  call<T>(path, { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) });

export const status = () => call<ServerStatus>("/api/status");
export const openFile = (path: string, name: string) =>
  call<DisplayProject>(`/api/open?name=${encodeURIComponent(name)}`, {
    method: "POST",
    headers: { "Content-Type": "application/octet-stream" },
    body: readFileSync(path),
  });
export const getCatalog = (session: string) => call<Catalog>(`/api/catalog?session=${session}`);
export const getFirmware = () => call<FirmwareInfo>("/api/firmware").catch(() => undefined);

/** Save the document as the pane does: never with `allowIdChanges`, so a moved id is an error here. */
export const save = (project: DisplayProject, doc: Doc, catalog: Catalog) =>
  post<SaveAnswer>("/api/save", { session: project.session, pages: pagesToSave(doc, catalog), program: doc.program, macros: doc.macros });

export async function download(session: string, to: string) {
  const response = await fetch(`${SERVER}/api/file?session=${session}`);
  writeFileSync(to, Buffer.from(await response.arrayBuffer()));
}

export async function compile(session: string): Promise<Job> {
  let job = await post<Job>("/api/compile", { session });
  while (job.running) {
    await new Promise((resolve) => setTimeout(resolve, 500));
    job = await call<Job>(`/api/job?id=${job.id}`);
  }
  return job;
}

export async function tftHash(session: string) {
  const response = await fetch(`${SERVER}/api/tft?session=${session}`);
  return createHash("sha1").update(Buffer.from(await response.arrayBuffer())).digest("hex");
}

/** `put` for materialise: the pane's POST /api/picture. Keeps `project` current through `onProject`. */
export const pictureIo = (session: string, onProject: (project: DisplayProject) => void): PictureIo => ({
  render: fakeRender,
  async put({ id, fileName, rendered }) {
    const answer = await post<{ project: DisplayProject; id: number }>("/api/picture", {
      session,
      id,
      fileName,
      file: Buffer.from(rendered.png).toString("base64"),
      width: rendered.width,
      height: rendered.height,
      rgba: Buffer.from(rendered.rgba).toString("base64"),
    });
    onProject(answer.project);
    return answer.id;
  },
});

const run = (command: string, args: string[], timeout = 120_000) => {
  try {
    return { ok: true, out: execFileSync(command, args, { encoding: "utf8", stdio: ["ignore", "pipe", "pipe"], timeout }) };
  } catch (error) {
    const e = error as { stdout?: string; stderr?: string };
    return { ok: false, out: `${e.stdout ?? ""}${e.stderr ?? ""}` };
  }
};

/** `hmi ids OLD --diff NEW`: exit status 0 means no id that exists in both moved. */
export const idsDiff = (before: string, after: string) => run(`${TOOL}/hmi`, ["ids", before, "--diff", after]);

/**
 * Open a file in the official editor (headless), show a page, change one
 * attribute of one of its components there (the opacity: 127 → 126, save,
 * → 127, save), so that the editor writes the page out itself but the page
 * ends up the same. `component` is the id of a visible component of that page.
 */
export function editorRoundTrip(file: string, page: number, component: number) {
  const nxed = `${TOOL}/dev/nxed`;
  const log: string[] = [];
  const ask = (command: string) => {
    const result = run(nxed, ["ask", command]);
    log.push(`${command} -> ${result.out.trim().split("\n").pop()}`);
    return result;
  };
  // The compiler's editor lives in the same environment: close it first, then start ours.
  run(`${TOOL}/nextion-compile`, ["--stop"], 60_000);
  // Under Wine the editor's toolbar sometimes fails to paint while it starts
  // ("Overflow error" in its own dialog, whatever the file); then start again.
  for (let attempt = 1; attempt <= 3; attempt++) {
    const started = run(nxed, ["start", file], 90_000);
    const title = started.ok ? run(nxed, ["ask", "text main"], 30_000).out : "";
    log.push(`start (${attempt}) -> ${started.out.trim().split("\n").pop()} | ${title.trim()}`);
    if (started.ok && title.includes(".HMI")) break;
    run(nxed, ["stop"]);
    if (attempt === 3) return { ok: false, log };
  }
  let ok = ask(`call pageadmin1 selectindex ${page}`).ok;
  ok = ask(`mouse TFTEDIT0@allobjedits[${component}] click 3 3`).ok && ok;
  // Row 5 of the attribute pane must be the opacity, or this would change something else.
  const grid = run(nxed, ["ask", "grid objatt2/dataGridView1"]).out;
  if (!/^5\taph\t127 /m.test(grid)) {
    log.push(`row 5 of the attribute pane is not aph=127: ${grid.split("\n")[5]?.slice(0, 40)}`);
    ok = false;
  } else {
    for (const command of ["cell objatt2/dataGridView1 5 1 126", "click main/tsave", "cell objatt2/dataGridView1 5 1 127", "click main/tsave"]) {
      const result = ask(command);
      ok = ok && result.ok && !/ERROR/.test(result.out);
    }
  }
  run(nxed, ["stop"]);
  return { ok, log };
}
