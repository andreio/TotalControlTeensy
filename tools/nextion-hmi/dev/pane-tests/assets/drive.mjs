// The Pictures and fonts view and the Ids view in headless Chrome, on a copy
// of the real project: a deleted picture leaves a free id and nothing moves,
// the slot is filled again, closing the gaps is refused until agreed to, a
// picture the editor drew is marked and guarded, a font is made in the dialog
// and used, and the Ids view shows the firmware's names and the mismatches.
//
//   node drive.mjs COPY.HMI [SHOT_DIR]
//
// COPY.HMI is only read (the pane saves into the browser's private copy). It
// should be the real project with a `//@page {"sheets":{"lit":4}}` line in
// the first event of page main (run.sh makes it so). Needs the test server
// (with a compile environment of its own) and the dev server; run.sh starts
// both. The firmware is what the server reads from the repository's src/.
import { execFileSync } from "node:child_process";
import { mkdirSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { openPane, SERVER } from "../flow/pane.mjs";

const here = dirname(fileURLToPath(import.meta.url));
const hmi = join(here, "../../../hmi");
const [file, shots] = process.argv.slice(2);
const scratch = process.env.FLOW_SCRATCH ?? process.env.TMPDIR ?? "/tmp";
if (shots) mkdirSync(shots, { recursive: true });
let failed = 0;
const check = (what, ok, detail) => {
  if (!ok) failed++;
  console.log(`${ok ? "ok  " : "FAIL"} ${what}${ok || detail === undefined ? "" : "  " + JSON.stringify(detail)}`);
};

const page = await openPane(file, { firmware: null });
const q = (js) => page.eval(js);
// A dialog fades in and out: wait for it before the picture is taken. The wait
// is part of the test's timing (the next click must not land on a dialog that
// is still closing), so it is kept when no pictures are asked for.
const shot = async (name) => {
  await page.sleep(450);
  if (shots) await page.shot(`${shots}/${name}.png`);
};
const text = (selector) => q(`document.querySelector(${JSON.stringify(selector)})?.textContent.replace(/\\s+/g, " ").trim() ?? null`);
const exists = (selector) => q(`document.querySelector(${JSON.stringify(selector)}) !== null`);
/**
 * Click an element once it can take the click: it stands still (dialogs zoom
 * in) and nothing lies over it (a dialog that is still closing does). Without
 * this the test only passed while screenshots slowed it down.
 */
const click = async (selector) => {
  const js = `document.querySelector(${JSON.stringify(selector)})`;
  const ready = `(() => { const e = ${js}; if (!e) return null; const r = e.getBoundingClientRect(); const hit = document.elementFromPoint(r.x + r.width / 2, r.y + r.height / 2); return { x: r.x, y: r.y, w: r.width, h: r.height, hit: hit !== null && (e === hit || e.contains(hit) || hit.contains(e)) }; })()`;
  let last = null;
  for (let i = 0; i < 40; i++) {
    const now = await q(ready);
    if (now && last && now.hit && now.x === last.x && now.y === last.y && now.w === last.w && now.h === last.h) break;
    last = now;
    await page.sleep(80);
  }
  return page.clickEl(js);
};
const view = async (name) => {
  await click(`[data-nav=${name}]`);
  await page.waitFor(`document.querySelector('[data-view=${name}]') !== null`);
  await page.sleep(400);
};
const idle = () => page.waitFor("document.querySelector('[data-view=assets]')?.dataset.assetsBusy === 'false'", 30000);
const tiles = () =>
  q(`[...document.querySelectorAll('[data-view=assets] [data-picture]')].map((n) => [Number(n.dataset.picture), n.hasAttribute('data-picture-free') ? 'free' : n.dataset.pictureSize, n.dataset.pictureGenerated ?? null])`);
const notice = () => text("[data-assets-notice]");
/** Hands a hidden file input a PNG drawn in the page. */
const choose = (input, name, width, height, colour) =>
  q(`(async () => {
    const canvas = document.createElement("canvas");
    canvas.width = ${width}; canvas.height = ${height};
    const context = canvas.getContext("2d");
    context.fillStyle = ${JSON.stringify(colour)}; context.fillRect(0, 0, ${width}, ${height});
    context.fillStyle = "#ffffff"; context.fillRect(4, 4, ${width} / 3, ${height} / 3);
    const blob = await new Promise((resolve) => canvas.toBlob(resolve, "image/png"));
    const data = new DataTransfer();
    data.items.add(new File([blob], ${JSON.stringify(name)}, { type: "image/png" }));
    const element = document.querySelector(${JSON.stringify(input)});
    element.files = data.files;
    element.dispatchEvent(new Event("change", { bubbles: true }));
    return true;
  })()`);
/** The server's working copy of the pane's session, as a file here. */
const session = () => q(`new URL(document.querySelector('[data-view] img[src*="/api/picture"]')?.src ?? document.querySelector('img[src*="/api/picture"]').src).searchParams.get("session")`);
const workingCopy = async (id, name) => {
  const target = join(scratch, name);
  writeFileSync(target, Buffer.from(await (await fetch(`${SERVER}/api/file?session=${id}`)).arrayBuffer()));
  return target;
};
const run = (args) => {
  try {
    return { status: 0, out: execFileSync(hmi, args, { encoding: "utf8" }) };
  } catch (error) {
    return { status: error.status, out: String(error.stdout ?? "") };
  }
};
const compile = async () => {
  await click("[data-step=compile]");
  await page.waitFor("['done','failed'].includes(document.querySelector('[data-step=compile]')?.dataset.stepState)", 240000);
  const state = await q("document.querySelector('[data-step=compile]').dataset.stepState");
  const log = await q(`(async () => { const b = document.querySelector('[data-action=toggle-log]'); if (b) b.click(); await new Promise((r) => setTimeout(r, 400)); const found = document.body.innerText.match(/Compile[^\\n]*Errors[^\\n]*/)?.[0] ?? ""; if (b) b.click(); return found; })()`);
  return { state, log };
};

try {
  await view("assets");
  const sid = await session();
  check("the pane's session is known", typeof sid === "string" && sid.length > 0);
  const before = await tiles();
  check("the real project has four pictures", JSON.stringify(before) === JSON.stringify([[0, "480x272", null], [1, "480x272", null], [2, "480x272", null], [3, "480x272", null]]), before);
  check("the view says that deleting keeps ids", (await text("[data-note=assets-ids]"))?.startsWith("Deleting a picture leaves its id free, so every other picture keeps its id."), await text("[data-note=assets-ids]"));
  check("picture 3 is marked as sent by the firmware", (await text("[data-picture='3'] [data-usage]"))?.includes("sent by the firmware"), await text("[data-picture='3'] [data-usage]"));
  await shot("01-assets");

  // ---- delete a picture in the middle: every other id stays -------------------------------
  await click("[data-picture='1'] [data-action=delete-picture]");
  await page.waitFor("document.querySelector('[data-delete-asset=picture-1]') !== null");
  check("the dialog says every other picture keeps its id", (await text("[data-asset-ids-kept]"))?.startsWith("Every other picture keeps its id."), await text("[data-asset-ids-kept]"));
  check("no list of ids that move", !(await exists("[data-asset-id-changes]")));
  check("the button no longer says “change ids”", (await text("[data-asset-confirm]")) === "Delete picture 1", await text("[data-asset-confirm]"));
  await shot("02-delete-dialog");
  await click("[data-asset-confirm]");
  await page.waitFor("document.querySelector('[data-asset-refusal]') !== null");
  check("in use: the server refuses first", (await text("[data-asset-refusal]"))?.includes("picture 1 is still used by"));
  check("and the words for insisting speak of a free id", (await text("[data-asset-refusal] label"))?.includes("a free id, which shows nothing"), await text("[data-asset-refusal] label"));
  await q("document.querySelector('[data-asset-force]').click()");
  await click("[data-asset-confirm]");
  await page.waitFor("document.querySelector('[data-delete-asset]') === null");
  await idle();
  let now = await tiles();
  check("picture 1 is a free id; 0, 2 and 3 are where they were", JSON.stringify(now) === JSON.stringify([[0, "480x272", null], [1, "free", null], [2, "480x272", null], [3, "480x272", null]]), now);
  check("the notice says so", (await notice())?.includes("Id 1 is free now; every other picture kept its id."), await notice());
  check("the free id shows as a free slot, not as a 1 by 1 picture", (await text("[data-picture='1']"))?.startsWith("Free id 1") && (await exists("[data-picture='1'] [data-action=fill-picture]")), await text("[data-picture='1']"));
  check("and says who still names it", (await text("[data-picture='1'] [data-usage]"))?.startsWith("still named by 2 components"), await text("[data-picture='1'] [data-usage]"));
  check("the heading counts it apart", (await q("[...document.querySelectorAll('[data-view=assets] h3')].map((h) => h.textContent)"))[0] === "Pictures (3 · 1 free id)");
  await shot("03-free-slot");

  // ---- save, compile, and compare with the original ----------------------------------------
  await click("[data-step=save]");
  await page.waitFor("document.querySelector('[data-step=save]')?.dataset.stepState === 'done'", 30000);
  const deleted = await workingCopy(sid, "assets-deleted.HMI");
  let diff = run(["ids", file, "--diff", deleted]);
  check("hmi ids --diff: nothing moved", diff.status === 0 && diff.out.includes("no existing id changed") && /removed\s+picture 480x272\s+was id 1 \(kept free\)/.test(diff.out), diff.out);
  let compiled = await compile();
  check("it compiles with 0 errors with the free id in it", compiled.state === "done" && compiled.log.includes(" 0 Errors"), compiled.log);
  console.log("     " + compiled.log);

  // ---- a picture the editor drew --------------------------------------------------------------
  await view("assets");
  await click("[data-action=add-picture]");
  await choose("[data-input=picture]", "_gen.main.sheet.lit.9f3a1c.png", 480, 272, "#1e3a5f");
  await page.waitFor("document.querySelector('[data-picture=\"4\"]') !== null", 30000);
  await idle();
  now = await tiles();
  check("without being asked, a new picture goes to the end and leaves the free id", JSON.stringify(now.map((t) => t.slice(0, 2))) === JSON.stringify([[0, "480x272"], [1, "free"], [2, "480x272"], [3, "480x272"], [4, "480x272"]]), now);
  check("it is marked as drawn by the editor, and the block still uses it", now[4][2] === "used" && (await text("[data-picture='4']"))?.includes("drawn by the editor"), now[4]);
  check("and says what it belongs to", (await text("[data-picture='4'] [data-generated-owner]")) === "the lit sheet of page main", await text("[data-picture='4'] [data-generated-owner]"));
  await click("[data-picture='4'] [data-action=replace-picture]");
  await page.waitFor("document.querySelector('[data-replace-generated]') !== null");
  check("replacing it by hand is warned about: the block draws it again", (await text("[data-replace-generated]"))?.includes("At the next save the block is drawn again as a new picture"), await text("[data-replace-generated]"));
  await shot("04-replace-generated");
  await click("[data-action=keep-generated]");
  await page.sleep(300);
  await click("[data-picture='4'] [data-action=delete-picture]");
  await page.waitFor("document.querySelector('[data-delete-asset=picture-4]') !== null");
  check("deleting it by hand is warned about too", (await text("[data-delete-asset] [data-asset-generated]"))?.includes("The block still uses it, so the next save draws it again"), await text("[data-delete-asset] [data-asset-generated]"));
  await shot("05-delete-generated");
  await click("[data-asset-cancel]");
  await page.sleep(300);
  check("nothing was replaced or deleted", JSON.stringify(await tiles()) === JSON.stringify(now));

  // ---- fill the free id -------------------------------------------------------------------------
  await click("[data-picture='1'] [data-action=fill-picture]");
  await choose("[data-input=picture]", "mine.png", 120, 60, "#7c3aed");
  await page.waitFor("document.querySelector('[data-picture=\"1\"]')?.dataset.pictureSize === '120x60'", 30000);
  await idle();
  now = await tiles();
  check("the picture took id 1 and nothing else moved", JSON.stringify(now.map((t) => t.slice(0, 2))) === JSON.stringify([[0, "480x272"], [1, "120x60"], [2, "480x272"], [3, "480x272"], [4, "480x272"]]), now);
  check("the notice says the id was free", (await notice())?.includes("Picture 1 is mine.png now") && (await notice())?.includes("The id was free; no other picture moved."), await notice());
  check("its file name shows", (await text("[data-picture='1'] [data-picture-file]")) === "mine.png");
  check("no gaps left: nothing to close", !(await exists("[data-action=compact-pictures]")));
  await shot("06-filled");

  // ---- on request a new picture takes a free id ---------------------------------------------------
  await click("[data-picture='0'] [data-action=delete-picture]");
  await page.waitFor("document.querySelector('[data-delete-asset=picture-0]') !== null");
  await click("[data-asset-confirm]");
  await page.waitFor("document.querySelector('[data-delete-asset]') === null || document.querySelector('[data-asset-refusal]') !== null");
  if (await exists("[data-asset-refusal]")) {
    await q("document.querySelector('[data-asset-force]').click()");
    await click("[data-asset-confirm]");
    await page.waitFor("document.querySelector('[data-delete-asset]') === null");
  }
  await idle();
  check("picture 0 is free now", (await tiles())[0][1] === "free", await tiles());
  await q("document.querySelector('[data-action=reuse-free]').click()");
  await page.sleep(200);
  check("asked for, the view says where the next picture goes", (await text("[data-note=reuse-free]"))?.includes("takes free id 0"), await text("[data-note=reuse-free]"));
  await click("[data-action=add-picture]");
  await choose("[data-input=picture]", "reused.png", 64, 64, "#059669");
  await page.waitFor("document.querySelector('[data-picture=\"0\"]')?.dataset.pictureSize === '64x64'", 30000);
  await idle();
  check("the new picture took id 0", (await notice())?.includes("Added reused.png as picture 0") && (await tiles()).length === 5, await notice());
  await q("document.querySelector('[data-action=reuse-free]')?.click()");

  // ---- closing the gaps is refused until agreed to -------------------------------------------------
  await click("[data-picture='1'] [data-action=delete-picture]");
  await page.waitFor("document.querySelector('[data-delete-asset=picture-1]') !== null");
  await click("[data-asset-confirm]");
  await page.waitFor("document.querySelector('[data-delete-asset]') === null || document.querySelector('[data-asset-refusal]') !== null");
  if (await exists("[data-asset-refusal]")) {
    await q("document.querySelector('[data-asset-force]').click()");
    await click("[data-asset-confirm]");
    await page.waitFor("document.querySelector('[data-delete-asset]') === null");
  }
  await idle();
  const gapped = await tiles();
  check("id 1 is free again", gapped[1][1] === "free", gapped);
  // The server alone: asked without the permission, it refuses and changes nothing.
  const refusal = await fetch(`${SERVER}/api/picture/compact`, { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ session: sid }) });
  const refused = await refusal.json();
  check("the server refuses to compact without the permission (409, with the list)", refusal.status === 409 && JSON.stringify(refused.idChanges.map((c) => [c.from, c.to])) === JSON.stringify([[2, 1], [3, 2], [4, 3]]), refused);
  await click("[data-action=compact-pictures]");
  await page.waitFor("document.querySelector('[data-compact-pictures] [data-picture-id-changes]') !== null", 15000);
  const moves = await q("[...document.querySelectorAll('[data-picture-move]')].map((n) => n.dataset.pictureMove)");
  check("the dialog lists what moves, from the server's refusal", JSON.stringify(moves) === JSON.stringify(["2-1", "3-2", "4-3"]), moves);
  check("the code that names those ids", /Code is not rewritten\. \d+ lines? name/.test((await text("[data-compact-code]")) ?? ""), await text("[data-compact-code]"));
  const firmwareLines = await q("[...document.querySelectorAll('[data-compact-pictures] [data-firmware-use]')].map((n) => n.textContent.replace(/\\s+/g, ' ').trim())");
  check("and the firmware lines that send them", firmwareLines.length === 2 && firmwareLines.every((l) => l.startsWith("rack.cpp:8") && l.includes("r%d.picc=%d")) && firmwareLines.some((l) => l.endsWith("3 becomes 2")) && firmwareLines.some((l) => l.endsWith("2 becomes 1")), firmwareLines);
  check("attributes that follow are listed", (await q("document.querySelectorAll('[data-compact-pictures] [data-use]').length")) > 0);
  check("and that the block's record of its picture follows", (await text("[data-compact-generated]"))?.startsWith("1 picture that the editor drew for blocks moves. The blocks follow"), await text("[data-compact-generated]"));
  check("nothing can be done before agreeing", await q("document.querySelector('[data-compact-confirm]').disabled"));
  await shot("07-compact-dialog");
  await click("[data-compact-cancel]");
  await page.sleep(300);
  check("kept: the ids are as they were", JSON.stringify(await tiles()) === JSON.stringify(gapped), await tiles());
  await click("[data-action=compact-pictures]");
  await page.waitFor("document.querySelector('[data-compact-pictures] [data-picture-id-changes]') !== null", 15000);
  await q("document.querySelector('[data-compact-agree]').click()");
  await page.sleep(200);
  check("agreed: now it can be done", !(await q("document.querySelector('[data-compact-confirm]').disabled")));
  await click("[data-compact-confirm]");
  await page.waitFor("document.querySelector('[data-compact-pictures]') === null", 30000);
  await idle();
  now = await tiles();
  check("the gap is closed: four pictures, ids 0 to 3", JSON.stringify(now.map((t) => t.slice(0, 2))) === JSON.stringify([[0, "64x64"], [1, "480x272"], [2, "480x272"], [3, "480x272"]]), now);
  check("the notice lists the moves and what is left to put right", (await notice())?.includes("picture 2 is now 1, picture 3 is now 2, picture 4 is now 3") && (await notice())?.includes("Left for you to put right"), await notice());
  // What main remembers (its lit sheet, picture 4) is a comment line the server does not read:
  // the pane rewrites it to the new id, as an edit to save.
  check("the page's record of its sheet follows the picture: one edit to save", (await text("[data-step=edit]"))?.includes("1 change"), await text("[data-step=edit]"));
  await shot("08-compacted");

  // ---- make a font, use it, compile ---------------------------------------------------------------
  const fontsBefore = await q("document.querySelectorAll('[data-view=assets] [data-font]').length");
  check("the text no longer says fonts only come from Nextion Editor", (await text("[data-note=fonts]"))?.includes("Make one here from a typeface") && !(await text("[data-note=fonts]"))?.includes("made with Nextion Editor's font generator (Tools"), await text("[data-note=fonts]"));
  // Fonts still move down when one is deleted, and the dialog still says so
  // (the same words pictures get on a server without stable picture ids).
  await q("(document.querySelector('[data-font=\"0\"]').scrollIntoView({ block: 'center' }), true)");
  await page.sleep(300);
  await click("[data-font='0'] [data-action=delete-font]");
  await page.waitFor("document.querySelector('[data-delete-asset=font-0]') !== null");
  check("deleting a font still lists the ids that move", (await q("document.querySelectorAll('[data-delete-asset] [data-asset-id-changes] tbody tr').length")) === fontsBefore - 1 && (await text("[data-asset-confirm]")) === "Delete and change ids", await text("[data-asset-confirm]"));
  await shot("09a-delete-font");
  await click("[data-asset-cancel]");
  await page.sleep(300);
  await q("(document.querySelector('[data-view=assets]').scrollTop = 0, true)");
  await page.sleep(300);
  await click("[data-action=make-font]");
  await page.waitFor("document.querySelector('[data-make-font] [data-font-facts]') !== null", 30000);
  const box = await page.rect("document.querySelector('[data-make-font]')");
  check("the dialog is wide enough for the generator and scrolls", box.w >= 560 && (await q("getComputedStyle(document.querySelector('[data-make-font]')).overflowY")) === "auto", box);
  await shot("09-make-font");
  await q("(document.querySelector('[data-make-font] [data-action=add-generated-font]').scrollIntoView({ block: 'center' }), true)");
  await page.sleep(200);
  await click("[data-make-font] [data-action=add-generated-font]");
  await page.waitFor("document.querySelector('[data-make-font]') === null", 30000);
  await page.sleep(500);
  const fontsAfter = await q("[...document.querySelectorAll('[data-view=assets] [data-font]')].map((n) => [Number(n.dataset.font), n.dataset.fontName])");
  check("the font is in the project, last", fontsAfter.length === fontsBefore + 1 && fontsAfter.at(-1)[0] === fontsBefore, fontsAfter.at(-1));
  check("the notice names it", (await notice())?.includes(`added it as font ${fontsBefore}`), await notice());
  const scrolling = await q(`(() => { const v = document.querySelector('[data-view=assets]'); const list = v.querySelector('[data-font]').parentElement; v.scrollTop = 1e6; return { scrolls: v.scrollHeight > v.clientHeight && v.scrollTop > 0, shrink: getComputedStyle(list).flexShrink, bottom: Math.round(list.getBoundingClientRect().bottom) <= Math.round(v.getBoundingClientRect().bottom) + 1 }; })()`);
  check("the fonts list still scrolls to its end", scrolling.scrolls && scrolling.shrink === "0" && scrolling.bottom, scrolling);
  await page.sleep(600);
  await shot("10-font-added");
  await click("[data-step=save]");
  await page.waitFor("document.querySelector('[data-step=save]')?.dataset.stepState === 'done'", 30000);
  // A text component takes the new font. (Through the server, as the pane's
  // save would send it: the inspector is not this test's business.)
  const opened = await (await fetch(`${SERVER}/api/open?name=font.HMI`, { method: "POST", headers: { "Content-Type": "application/octet-stream" }, body: Buffer.from(await (await fetch(`${SERVER}/api/file?session=${sid}`)).arrayBuffer()) })).json();
  const mainPage = opened.pages.find((p) => p.name === "main");
  const loop0 = mainPage.components.find((c) => c.attributes.some((a) => a.name === "objname" && a.value === "loop0"));
  loop0.attributes.find((a) => a.name === "font").value = fontsBefore;
  const txt = loop0.attributes.find((a) => a.name === "txt");
  if ((txt.maxLength ?? 0) >= 8) txt.value = "Preset 1";
  const saved = await fetch(`${SERVER}/api/save`, { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ session: opened.session, pages: opened.pages, program: opened.program, macros: opened.macros }) });
  const answer = await saved.json();
  check("main.loop0 is given the new font", saved.status === 200 && answer.changes.includes("main.loop0.font"), answer.changes ?? answer);
  let job = await (await fetch(`${SERVER}/api/compile`, { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ session: opened.session }) })).json();
  for (let i = 0; i < 240 && job.running; i++) {
    await page.sleep(1000);
    job = await (await fetch(`${SERVER}/api/job?id=${job.id}`)).json();
  }
  const report = job.log?.match(/Compile[^\n]*Errors[^\n]*/)?.[0] ?? job.log;
  check("with the generated font in use it compiles with 0 errors", job.ok === true && report.includes(" 0 Errors"), report);
  console.log("     " + report);

  // ---- the Ids view: the firmware's names, the mismatches, the pictures -------------------------------
  await view("ids");
  await page.waitFor("document.querySelector('[data-view=ids]')?.dataset.firmware === 'read'", 15000);
  check("pages carry the firmware's names", JSON.stringify(await q("[...document.querySelectorAll('[data-firmware-page]')].map((n) => n.dataset.firmwarePage)")) === JSON.stringify(["MAIN_PAGE", "PERF1_PAGE", "PERF2_PAGE", "TAP_PAGE"]));
  const firmwareOf = (pageName, name) =>
    q(`(() => { const row = document.querySelector('[data-id-page=${pageName}] [data-id-name=${name}]'); const touch = row?.querySelector('[data-firmware-touch]'); return row ? { name: touch?.dataset.firmwareTouch ?? null, state: touch?.dataset.firmwareState ?? null, sets: [...row.querySelectorAll('[data-firmware-sets]')].map((n) => n.dataset.firmwareSets), unnamed: row.querySelector('[data-firmware-unnamed]') !== null } : null; })()`);
  check("edit: called EDIT, only named", JSON.stringify(await firmwareOf("main", "edit")) === JSON.stringify({ name: "EDIT", state: "named", sets: [], unnamed: false }), await firmwareOf("main", "edit"));
  check("bankUp: called BANK_UP and acted on", JSON.stringify(await firmwareOf("main", "bankUp")) === JSON.stringify({ name: "BANK_UP", state: "handled", sets: [], unnamed: false }), await firmwareOf("main", "bankUp"));
  check("bankUp on performance: acted on only for main", (await firmwareOf("performance", "bankUp"))?.state === "elsewhere", await firmwareOf("performance", "bankUp"));
  check("r3: L3, and the firmware sets its picture", JSON.stringify(await firmwareOf("main", "r3")) === JSON.stringify({ name: "L3", state: "handled", sets: ["picc"], unnamed: false }), await firmwareOf("main", "r3"));
  check("q13 (id 16) reports a touch the firmware has no name for", (await firmwareOf("main", "q13"))?.unnamed === true && (await q("document.querySelector('[data-id-page=main] [data-id-name=q13]').dataset.idRow")) === "16", await firmwareOf("main", "q13"));
  const mismatches = await q("[...document.querySelectorAll('[data-mismatch]')].map((n) => [n.dataset.mismatch, n.dataset.mismatchSeverity, n.textContent.replace(/\\s+/g, ' ').trim()])");
  check("the mismatch list has q13", mismatches.some((m) => m[0] === "unnamedTouch" && m[2].startsWith("q13 (id 16) reports its touch on main, performance and performance2, but the firmware has no name for id 16")), mismatches);
  check("and r%d.picc, which fits only main", mismatches.some((m) => m[0] === "somePages" && m[2].startsWith("r%d.picc=%d: r0 to r8 are on main only; performance and performance2 have no component called r%d") && m[2].endsWith("rack.cpp:8")), mismatches);
  await shot("11-ids");
  await q("(document.querySelector('[data-view=ids]').scrollTop = 1e6, true)");
  await page.sleep(500);
  const pictureRows = await q("[...document.querySelectorAll('[data-picture-row]')].map((n) => [Number(n.dataset.pictureRow), n.dataset.pictureKind, n.querySelector('[data-firmware-sends]') !== null])");
  check("pictures are listed with their ids, and the numbers the firmware sends", JSON.stringify(pictureRows) === JSON.stringify([[0, "picture", false], [1, "picture", false], [2, "picture", true], [3, "generated", true]]), pictureRows);
  await shot("12-ids-pictures");
  await q("(document.querySelector('[data-view=ids]').scrollTop = 0, true)");
  await page.sleep(300);
  await click("[data-action=export-ids]");
  await page.waitFor("document.querySelector('[data-id-export-text]') !== null");
  const exported = await q("document.querySelector('[data-id-export-text]').textContent");
  const now_ = await workingCopy(sid, "assets-now.HMI");
  const theirs = run(["ids", now_, "--format", "c"]).out;
  const tail = (t) => t.slice(t.indexOf("\n") + 1);
  check("the C export has enum NEXTION_PICTURE", exported.includes("enum NEXTION_PICTURE {") && exported.includes("PIC_REUSED = 0") && exported.includes("PIC_GEN_MAIN_SHEET_LIT = 3"), exported.slice(-300));
  check("and is what hmi ids --format c prints for the same file", tail(exported) === tail(theirs), { pane: exported.slice(-200), hmi: theirs.slice(-200) });
  await shot("13-export");
  check("no errors in the page", !page.logs.some((l) => l.startsWith("EXCEPTION")), page.logs.filter((l) => l.startsWith("EXCEPTION")).slice(0, 3));
} catch (error) {
  failed++;
  console.log("FAIL " + (error?.stack ?? error));
  if (shots) await page.shot(`${shots}/failed.png`).catch(() => {});
  console.log(page.logs.slice(-8).join("\n"));
} finally {
  await page.close();
}
console.log(failed === 0 ? "ok   assets and ids in the pane" : `FAIL assets and ids in the pane: ${failed} failed`);
process.exit(failed === 0 ? 0 : 1);
