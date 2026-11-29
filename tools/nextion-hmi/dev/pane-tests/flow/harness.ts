// A few lines of test harness, so the tests need no packages.
import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";
import type { DisplayProject, FirmwareInfo } from "@pane/api";

let failed = 0;
let passed = 0;
const groups: string[] = [];

export function group(name: string, body: () => void) {
  groups.push(name);
  body();
  groups.pop();
}

export function check(what: string, ok: boolean, detail?: unknown) {
  if (ok) {
    passed++;
    return;
  }
  failed++;
  console.log(`FAIL ${[...groups, what].join(" › ")}${detail === undefined ? "" : `\n     ${typeof detail === "string" ? detail : JSON.stringify(detail)}`}`);
}

export function equal<T>(what: string, got: T, want: T) {
  const a = JSON.stringify(got);
  const b = JSON.stringify(want);
  check(what, a === b, `got  ${a}\n     want ${b}`);
}

export function done(name: string) {
  console.log(`${failed === 0 ? "ok  " : "FAIL"} ${name}: ${passed} checks passed${failed ? `, ${failed} failed` : ""}`);
  process.exit(failed === 0 ? 0 : 1);
}

/** The projects of FLOW_JSON, by file name without .json. */
export function projects(): Record<string, DisplayProject> {
  const folder = process.env.FLOW_JSON;
  if (!folder) throw new Error("FLOW_JSON is not set; run the tests through run.sh");
  const out: Record<string, DisplayProject> = {};
  for (const file of readdirSync(folder).sort()) {
    if (file.endsWith(".json")) out[file.slice(0, -5)] = JSON.parse(readFileSync(join(folder, file), "utf8"));
  }
  return out;
}

export const firmware = (): FirmwareInfo => JSON.parse(readFileSync(process.env.FLOW_FIRMWARE!, "utf8"));
