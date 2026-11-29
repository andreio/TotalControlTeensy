// Runs in headless Chrome (see e2e-browser.mjs): the test page built from
// blocks with the real art code, its pictures drawn on a canvas and put on
// the server exactly as the pane will do at save time.
import { getCatalog, getProjectFile, openProject, saveProject } from "@pane/api";
import { docOf, newPage, pagesToSave } from "@pane/document";
import { addBlock, assertIdsStable, checkPage, DEFAULT_BLINK, planPictures, setBlink, setTheme } from "@pane/blocks";
import { blockContext, materialiseOnServer } from "@pane/blocks/browser";
import { THEME_STAGE } from "@pane/blocks/art";
import { BLOCKS, withUserCode } from "./new-page-blocks";

declare global {
  interface Window {
    runBlocks: (session: string) => Promise<unknown>;
  }
}

window.runBlocks = async (session: string) => {
  // The file was opened by the test driver; take the same bytes into a session of our own.
  let project = await openProject("browser.HMI", await getProjectFile(session));
  const catalog = await getCatalog(project.session, { canCompile: true, canUpload: false, structural: true });
  if (!catalog) throw new Error("no catalog");
  const had = project.pictures.length;
  const before = docOf(project);
  let doc = { ...before, pages: [...before.pages, newPage(before, catalog.catalog, "blank")] };
  const P = doc.pages.length - 1;
  doc = setTheme(doc, THEME_STAGE);
  const ctx = () => blockContext(project, catalog.catalog, doc);
  doc = setBlink(doc, P, DEFAULT_BLINK, ctx());
  for (const [spec, rect] of BLOCKS) doc = addBlock(doc, P, spec, rect, ctx());
  doc = withUserCode(doc, P);
  assertIdsStable(before, doc);
  const jobs = planPictures(doc, ctx()).jobs.map((job) => `${job.fileName} ${job.width}x${job.height}`);
  const made = await materialiseOnServer(doc, project, catalog.catalog);
  project = made.project;
  doc = made.doc;
  const states = checkPage(doc, P, ctx()).map((s) => `${s.name}:${s.state}${s.differences.map((d) => ` (${d.text})`).join("")}`);
  const again = await materialiseOnServer(doc, project, catalog.catalog);
  const answer = await saveProject(project.session, pagesToSave(doc, catalog.catalog), doc.program, doc.macros);
  return {
    session: answer.project.session,
    page: P,
    components: doc.pages[P].components.length - 1,
    jobs,
    put: made.put,
    states,
    secondSave: again.put.length,
    idChanges: answer.idChanges ?? [],
    pictures: answer.project.pictures.slice(had).map((p) => `${p.id} ${p.fileName} ${p.width}x${p.height}`),
  };
};
