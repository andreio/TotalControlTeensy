// End to end on a copy of the real project: adopt the buttons, toggles, tiles
// and the blink of `main` as blocks, record the shared layout, save through
// the test server, and show that nothing moved, that it compiles to the very
// same .tft, and that the blocks read back unchanged after the official
// editor opened and saved the file. Run through e2e.sh.
import { copyFileSync } from "node:fs";
import { docOf } from "@pane/document";
import {
  adoptPage,
  assertIdsStable,
  checkPage,
  layoutStatus,
  materialise,
  pageInterface,
  updateBlock,
  readPageBlocks,
  readProjectBlocks,
  setLayout,
  setTheme,
  suggestBlocks,
  suggestLayouts,
  syncLayout,
} from "@pane/blocks";
import { compile, download, editorRoundTrip, finish, getCatalog, getFirmware, idsDiff, openFile, pictureIo, save, say, status, tftHash } from "./e2e";
import { context } from "./harness";

const [original, work] = process.argv.slice(2);

async function main() {
  const features = await status();
  say("the server can compile", features.canCompile);
  const project = await openFile(original, "adopt.HMI");
  const catalog = await getCatalog(project.session);
  const firmware = features.firmware ? await getFirmware() : undefined;
  console.log(`     firmware sources: ${firmware?.available ? `read from ${firmware.root}` : "not available, guessing from the page"}`);
  const ctx = { ...context(project), catalog };
  const before = docOf(project);

  // The untouched project compiles to this.
  const plain = await compile(project.session);
  say("the original compiles", plain.ok === true && /0 Errors/.test(plain.log), plain.log);
  const plainTft = await tftHash(project.session);

  const found = suggestBlocks(before, 0, firmware);
  console.log(found.blocks.map((s) => `     ${s.spec.kind.padEnd(7)} ${s.spec.name.padEnd(10)} ${s.why}`).join("\n"));
  console.log(`     blink   ${found.blink?.why}`);
  let doc = adoptPage(before, 0, found);
  const [layout] = suggestLayouts(doc);
  doc = setLayout(doc, layout.name, layout);
  doc = syncLayout(doc, layout.name, "main");
  doc = setTheme(doc, { name: "stage" });
  assertIdsStable(before, doc);
  say("ids-never-move helper: nothing moved in the document", true);
  const kinds = readPageBlocks(doc.pages[0]).blocks.map((b) => b.kind);
  say("main: 10 buttons, 1 toggle block (r0…r8), 2 tile blocks (loop0…7, pInf0…2), blink", kinds.filter((k) => k === "button").length === 10 && kinds.filter((k) => k === "toggle").length === 1 && kinds.filter((k) => k === "tile").length === 2 && found.blink?.equivalent === true, kinds);
  say("every component of main is the same object as before", doc.pages[0].components.every((c, i) => i === 0 || c === before.pages[0].components[i]));

  const answer = await save(project, doc, catalog);
  say("saved without any id change", (answer.idChanges ?? []).length === 0, answer.idChanges);
  console.log(`     the save changed: ${answer.changes.join(", ")}`);
  const result = `${work}/adopted.HMI`;
  await download(project.session, result);
  const diff = idsDiff(original, result);
  say("hmi ids --diff ORIGINAL RESULT: nothing moved, no name changed", diff.ok && !/^(removed|added|CHANGED)/m.test(diff.out), diff.out);
  console.log(diff.out.trim().split("\n").map((l) => "     " + l).join("\n"));

  const job = await compile(project.session);
  say("compiles with 0 errors", job.ok === true && /0 Errors/.test(job.log), job.log);
  say("the .tft is byte for byte the one of the original (blocks cost nothing on the display)", (await tftHash(project.session)) === plainTft);

  const saved = docOf(answer.project);
  say("read back from the server: the blocks are the same", JSON.stringify(readPageBlocks(saved.pages[0])) === JSON.stringify(readPageBlocks(doc.pages[0])));
  say("and all in order", checkPage(saved, 0, ctx).every((s) => s.state === "ok"), checkPage(saved, 0, ctx));

  // Now the official editor opens the file, changes something and saves.
  const edited = `${work}/adopted-in-editor.HMI`;
  copyFileSync(result, edited);
  // On main, in the editor: the opacity of `edit` (id 3) to 126 and back, with a save after each.
  const round = editorRoundTrip(edited, 0, 3);
  say("the official editor opened and saved it", round.ok, round.log);
  const reopened = docOf(await openFile(edited, "adopt-edited.HMI"));
  for (const index of [0, 1, 2]) {
    say(`after the official editor: blocks of ${reopened.pages[index].name} unchanged`, JSON.stringify(readPageBlocks(reopened.pages[index])) === JSON.stringify(readPageBlocks(doc.pages[index])));
  }
  say("main's components are what they were (the editor's change was taken back)", JSON.stringify(reopened.pages[0].components.slice(1).map((c) => [c.type, c.attributes.map((x) => x.value), c.events.map((e) => e.code)])) === JSON.stringify(saved.pages[0].components.slice(1).map((c) => [c.type, c.attributes.map((x) => x.value), c.events.map((e) => e.code)])));
  say("theme and layout unchanged", JSON.stringify(readProjectBlocks(reopened)) === JSON.stringify(readProjectBlocks(doc)));
  say("every block still in order", [0, 1, 2].every((i) => checkPage(reopened, i, ctx).every((s) => s.state === "ok")));
  say("the layout still holds", layoutStatus(reopened, layout).ok);
  const diff2 = idsDiff(original, edited);
  say("ids still where they were", diff2.ok, diff2.out);
  // Second part: two adopted blocks are redrawn by the editor (stand-in art), in place.
  let project2 = answer.project;
  const ctx2 = () => ({ ...context(project2, project2.pictures), catalog });
  let redrawn = updateBlock(saved, 0, "edit", { art: "sheet", look: { label: "Edit" } }, ctx2());
  redrawn = updateBlock(redrawn, 0, "r%d", { art: "sheet" }, ctx2());
  assertIdsStable(saved, redrawn);
  const made = await materialise(redrawn, ctx2(), pictureIo(project2.session, (p) => (project2 = p)));
  say("redrawing edit and r0…r8: two sheets added after the project's four, drawn over pictures 2 and 3", made.put.map((p) => p.id).join() === "4,5" && JSON.stringify(readPageBlocks(made.doc.pages[0]).record.backdrop) === JSON.stringify({ lit: 3, normal: 2 }), made.put);
  const answer2 = await save(project2, made.doc, catalog);
  say("saved without any id change", (answer2.idChanges ?? []).length === 0, answer2.idChanges);
  const result2 = `${work}/adopted-redrawn.HMI`;
  await download(project2.session, result2);
  const diff3 = idsDiff(original, result2);
  say("hmi ids --diff: edit is still id 3, r0 still id 11; only the two pictures were added", diff3.ok && !/^(removed|CHANGED)/m.test(diff3.out) && (diff3.out.match(/^added/gm) ?? []).length === 2, diff3.out);
  const job2 = await compile(project2.session);
  say("compiles with 0 errors and 0 warnings", job2.ok === true && /0 Errors, 0 Warnings/.test(job2.log), job2.log);
  const after = docOf(answer2.project);
  say("every block in order", checkPage(after, 0, { ...ctx2(), pictures: answer2.project.pictures }).every((s) => s.state === "ok"), checkPage(after, 0, ctx2()).filter((s) => s.state !== "ok"));
  const problems = pageInterface(after, 0, firmware)?.lines.filter((l) => l.problem) ?? [];
  if (firmware?.available) {
    say("the firmware line that has to change is named", problems.length === 9 && problems.every((l) => /rack\.cpp:\d+ sends r%d\.picc=%d with 3 or 2; this block is lit with 5 and dark with 4/.test(l.problem ?? "")), problems.map((l) => l.problem));
    console.log(`     ${problems[0]?.problem}`);
  }
  finish("adopt the real project");
}

main().catch((error) => {
  console.error(error);
  process.exit(1);
});
