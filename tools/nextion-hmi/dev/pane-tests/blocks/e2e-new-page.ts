// End to end: a new page built from blocks only (no hand-placed component, no
// typed code), with stand-in art: a button, toggles, a grid of tiles that
// blink, live labels, long press, repeat while held, a meter and a field.
// Pictures are made and uploaded as the pane will do at save time, the page
// is saved through the test server, compiled, and opened and saved by the
// official editor. Run through e2e.sh.
import { copyFileSync } from "node:fs";
import type { DisplayProject } from "@pane/api";
import { docOf, newPage } from "@pane/document";
import { componentName } from "@pane/model";
import {
  addBlock,
  assertIdsStable,
  checkPage,
  DEFAULT_BLINK,
  materialise,
  pageInterface,
  pictureIdViolations,
  planPictures,
  readPageBlocks,
  setBlink,
  setTheme,
} from "@pane/blocks";
import { compile, download, editorRoundTrip, finish, getCatalog, idsDiff, openFile, pictureIo, save, say } from "./e2e";
import { context } from "./harness";
import { BLOCKS, withUserCode } from "./new-page-blocks";

const [original, work] = process.argv.slice(2);

async function main() {
  let project: DisplayProject = await openFile(original, "new-page.HMI");
  const catalog = await getCatalog(project.session);
  const ctx = () => ({ ...context(project, project.pictures), catalog });
  const before = docOf(project);

  let doc = { ...before, pages: [...before.pages, newPage(before, catalog, "blank")] };
  const P = doc.pages.length - 1;
  doc = setTheme(doc, { name: "stage" });
  doc = setBlink(doc, P, DEFAULT_BLINK, ctx());
  for (const [spec, rect] of BLOCKS) doc = addBlock(doc, P, spec, rect, ctx());
  doc = withUserCode(doc, P);
  assertIdsStable(before, doc);
  const page = doc.pages[P];
  console.log(`     page ${page.name}: ${readPageBlocks(page).blocks.length} blocks, ${page.components.length - 1} components: ${page.components.slice(1).map(componentName).join(" ")}`);
  say("before the pictures exist the blocks are pending", checkPage(doc, P, ctx()).every((s) => s.state === "pending" || s.state === "ok"), checkPage(doc, P, ctx()).filter((s) => s.state !== "pending" && s.state !== "ok"));

  const plan = planPictures(doc, ctx());
  console.log(plan.jobs.map((j) => `     ${j.fileName}  ${j.width}x${j.height}  ${j.replaceId === null ? "add" : `replace ${j.replaceId}`}`).join("\n"));
  say("the picture plan touches no existing picture", pictureIdViolations(project.pictures, plan.jobs).length === 0);
  const pictures = project.pictures.length;
  const made = await materialise(doc, ctx(), pictureIo(project.session, (p) => (project = p)));
  say(`${made.put.length} pictures added after the project's ${pictures}`, made.put.every((p, i) => p.id === pictures + i && !p.replaced), made.put);
  say("the server lists them under their file names", made.put.every((p) => project.pictures.find((x) => x.id === p.id)?.fileName === p.fileName), project.pictures.slice(pictures));
  doc = made.doc;
  say("with the pictures every block is what it describes", checkPage(doc, P, ctx()).every((s) => s.state === "ok"), checkPage(doc, P, ctx()).filter((s) => s.state !== "ok"));

  const answer = await save(project, doc, catalog);
  say("saved without any id change", (answer.idChanges ?? []).length === 0, answer.idChanges);
  project = answer.project;
  const result = `${work}/new-page.HMI`;
  await download(project.session, result);
  const diff = idsDiff(original, result);
  say("hmi ids --diff: only additions", diff.ok && !/^(removed|CHANGED)/m.test(diff.out), diff.out);
  console.log(diff.out.trim().split("\n").slice(-3).map((l) => "     " + l).join("\n"));

  const job = await compile(project.session);
  say("compiles with 0 errors and 0 warnings", job.ok === true && /0 Errors, 0 Warnings/.test(job.log), job.log);
  console.log("     " + job.log.trim().split("\n").filter((l) => /Page:page0|Compile/.test(l)).join("\n     "));

  let saved = docOf(project);
  say("read back: blocks the same and in order", JSON.stringify(readPageBlocks(saved.pages[P])) === JSON.stringify(readPageBlocks(doc.pages[P])) && checkPage(saved, P, ctx()).every((s) => s.state === "ok"), checkPage(saved, P, ctx()).filter((s) => s.state !== "ok"));
  const again = await materialise(saved, ctx(), pictureIo(project.session, (p) => (project = p)));
  say("a second save makes no picture and changes nothing", again.put.length === 0 && again.doc === saved, again.put);

  const face = pageInterface(saved, P)!;
  console.log(face.lines.filter((l) => ["fx1", "slot5", "bank", "level", "led", "rec"].includes(l.instance)).map((l) => `     ${l.instance.padEnd(6)} id ${String(l.id).padEnd(3)} ${l.text}`).join("\n"));

  const edited = `${work}/new-page-in-editor.HMI`;
  copyFileSync(result, edited);
  // On the new page, in the editor: the opacity of the first block's component to 126 and back, with a save after each.
  const firstBlock = doc.pages[P].components.findIndex((c) => componentName(c) === BLOCKS[0][0].name);
  const round = editorRoundTrip(edited, P, firstBlock);
  say("the official editor opened and saved it", round.ok, round.log);
  project = await openFile(edited, "new-page-edited.HMI");
  saved = docOf(project);
  say("after the official editor: blocks unchanged", JSON.stringify(readPageBlocks(saved.pages[P])) === JSON.stringify(readPageBlocks(doc.pages[P])));
  say("and every block still what it describes", checkPage(saved, P, ctx()).every((s) => s.state === "ok"), checkPage(saved, P, ctx()).filter((s) => s.state !== "ok"));
  const final = await compile(project.session);
  say("the editor's version compiles with 0 errors too", final.ok === true && /0 Errors/.test(final.log), final.log);
  finish("a new page from blocks");
}

main().catch((error) => {
  console.error(error);
  process.exit(1);
});
