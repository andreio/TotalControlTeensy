// The Ids view's data: the C export against `hmi ids --format c`, and what the
// firmware calls each id and where it and the project disagree.
import { existsSync, readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import type { DisplayComponent, DisplayPage, FirmwareInfo, Picture } from "@pane/api";
// (The pure modules, not the folder's index: that one brings the view and with it the browser.)
import { firmwareFacts, namePattern } from "@pane/idmap/firmware";
import { cEnums, cIdentifier, cPictureName, idPictures } from "@pane/idmap/ids";
import { check, done, equal, group, projects } from "./harness";

const all = projects();
const folder = process.env.FLOW_JSON!;
// What hmi-server answered for the controller's sources on 2026-11-29 (GET /api/firmware).
const firmware: FirmwareInfo = JSON.parse(readFileSync(join(dirname(process.env.FLOW_FIRMWARE!), "firmware.server.json"), "utf8"));

/** Everything after the first line, which names the generator. */
const body = (text: string) => text.slice(text.indexOf("\n") + 1);

group("C export is what hmi ids --format c prints", () => {
  let compared = 0;
  for (const [name, project] of Object.entries(all)) {
    for (const [suffix, nonVisual] of [["ids", false], ["ids-all", true]] as const) {
      const file = join(folder, `${name}.${suffix}.c`);
      if (!existsSync(file)) continue;
      compared++;
      const theirs = readFileSync(file, "utf8");
      const ours = cEnums(project.pages, { nonVisual, pictures: project.pictures, projectName: "X" });
      check(`${name} ${suffix}`, body(ours) === body(theirs), firstDifference(body(ours), body(theirs)));
    }
  }
  check("some were compared (run through run.sh without FLOW_JSON)", compared > 0 || process.env.FLOW_IDS_OPTIONAL === "1");
  console.log(`     ${compared} listings compared`);
});

function firstDifference(a: string, b: string) {
  const x = a.split("\n");
  const y = b.split("\n");
  for (let i = 0; i < Math.max(x.length, y.length); i++) if (x[i] !== y[i]) return `line ${i + 2}: pane ${JSON.stringify(x[i])}, hmi ${JSON.stringify(y[i])}`;
  return undefined;
}

group("names", () => {
  equal("identifiers", ["bankUp", "pInf0", "tap_timer", "loop0", "HTTPServer", "2nd", "a-b c", ""].map(cIdentifier), [
    "BANK_UP", "P_INF0", "TAP_TIMER", "LOOP0", "HTTP_SERVER", "_2ND", "A_B_C", "_",
  ]);
  equal(
    "pictures",
    [
      { id: 2 },
      { id: 3, name: "lit.png" },
      { id: 4, name: "_gen.main.sheet.lit.9f3a.png" },
      { id: 5, name: "_gen.toggle.ab12cd.png" },
      { id: 6, name: "2x.png" },
      { id: 7, name: "---.png" },
    ].map(cPictureName),
    ["PIC_2", "PIC_LIT", "PIC_GEN_MAIN_SHEET_LIT", "PIC_GEN_TOGGLE", "PIC_2X", "PIC_7"]
  );
  const pictures: Picture[] = [
    { id: 0, entry: "0.i", width: 480, height: 272, available: true },
    { id: 1, entry: "1.i", width: 1, height: 1, available: true, free: true, fileName: "_free.png" },
    { id: 2, entry: "2.i", width: 100, height: 44, available: true, fileName: "_gen.main.save.pressed.ab.png" },
    { id: 3, entry: "3.i", width: 100, height: 44, available: true, fileName: "_gen.main.save.pressed.cd.png" },
  ];
  equal("picture rows", idPictures(pictures).map((row) => [row.id, row.name ?? null, row.size, row.free, row.generated]), [
    [0, null, "480 × 272", false, false],
    [1, null, "", true, false],
    [2, "_gen.main.save.pressed.ab.png", "100 × 44", false, true],
    [3, "_gen.main.save.pressed.cd.png", "100 × 44", false, true],
  ]);
  const text = cEnums([], { pictures });
  check("free ids are left out, and a name used twice is told apart by its id", text.endsWith("enum NEXTION_PICTURE {\n  PIC_0 = 0,\n  PIC_GEN_MAIN_SAVE_PRESSED = 2,\n  PIC_GEN_MAIN_SAVE_PRESSED_3 = 3\n};\n"), text);
  check("no pictures: said so", cEnums([], { pictures: [] }).endsWith("// The project has no pictures.\n"));
  check("pictures not given: no picture enum", !cEnums([], {}).includes("NEXTION_PICTURE"));
  equal("name patterns", ["r%d", "loop%02d", "pInf0", "main.t0", "n%s", "a b"].map((t) => namePattern(t)?.source ?? null), [
    "^r\\d+$", "^loop\\d+$", "^pInf0$", null, "^n.+$", null,
  ]);
});

const real = all.real ?? all.total;
const named = (page: DisplayPage, name: string) =>
  page.components.findIndex((c) => c.attributes.some((a) => a.name === "objname" && a.value === name));
const withAttribute = (component: DisplayComponent, name: string, value: number): DisplayComponent => ({
  ...component,
  attributes: component.attributes.map((a) => (a.name === name && a.kind === "int" ? { ...a, value } : a)),
});
const change = (pages: DisplayPage[], page: number, index: number, to: (c: DisplayComponent) => DisplayComponent) =>
  pages.map((p, i) => (i !== page ? p : { ...p, components: p.components.map((c, j) => (j === index ? to(c) : c)) }));

group("the real project and its firmware", () => {
  const facts = firmwareFacts(real.pages, real.pictures, firmware)!;
  check("there is something to say", facts !== null);
  equal("counts", facts.counts, { pages: 4, touches: 26, commands: 9 });
  equal("page names", facts.pages.map((p) => p.names.map((n) => n.name)), [["MAIN_PAGE"], ["PERF1_PAGE"], ["PERF2_PAGE"], ["TAP_PAGE"]]);
  equal("pages that report", facts.pages.map((p) => p.reports), [true, true, true, false]);
  const main = real.pages[0];
  const at = (name: string) => facts.pages[0].components[named(main, name)];
  equal("edit: named, nothing reacts", [at("edit")?.touch?.touch.name, at("edit")?.touch?.state], ["EDIT", "named"]);
  equal("bankUp: acted on, on main", [at("bankUp")?.touch?.touch.name, at("bankUp")?.touch?.state], ["BANK_UP", "handled"]);
  equal("bankUp on performance: acted on only for main", facts.pages[1].components[named(real.pages[1], "bankUp")]?.touch?.state, "elsewhere");
  equal("r3: touch L3 and its picture is set", [at("r3")?.touch?.touch.name, at("r3")?.sets.map((s) => `${s.attribute}=${s.values.join("|")}`)], ["L3", ["picc=3|2"]]);
  equal("loop2: text is set (two commands)", at("loop2")?.sets.map((s) => s.attribute), ["txt", "txt"]);
  equal("q13 reports and has no name", [at("q13")?.unnamed, at("q13")?.touch], [true, undefined]);
  equal("blink, a variable: set, no touch", [at("blink")?.sets.map((s) => s.attribute), at("blink")?.touch], [["val"], undefined]);
  check("the keyboard page's keys get no touch names", facts.pages[3].components.every((c) => !c?.touch && !c?.unnamed));
  equal("pictures the firmware sends", [...facts.pictures.keys()].sort(), [2, 3]);
  equal(
    "the known mismatches, and only those",
    facts.mismatches.map((m) => [m.kind, m.severity, m.text]),
    [
      ["unnamedTouch", "note", "q13 (id 16) reports its touch on main, performance and performance2, but the firmware has no name for id 16"],
      ["somePages", "note", "r%d.picc=%d: r0 to r8 are on main only; performance and performance2 have no component called r%d"],
    ]
  );
  equal("where to look", facts.mismatches.map((m) => [m.page, m.component ?? null, m.at ? `${m.at.file}:${m.at.line}` : null]), [
    [0, 16, null],
    [1, null, "rack.cpp:8"],
  ]);
  equal("no sources: nothing", firmwareFacts(real.pages, real.pictures, { available: false, pages: [], touches: [], commands: [] }), null);
  equal("no answer: nothing", firmwareFacts(real.pages, real.pictures, null), null);
});

group("what the firmware expects and the project lacks", () => {
  const texts = (pages: DisplayPage[], pictures: Picture[] | undefined, info: FirmwareInfo = firmware) =>
    firmwareFacts(pages, pictures, info)!.mismatches.filter((m) => m.severity === "expects").map((m) => `${m.at ? `${m.at.file}:${m.at.line}: ` : ""}${m.text}`);
  equal("the real project: nothing", texts(real.pages, real.pictures), []);

  // A deleted component leaves a placeholder: the enum entry names a free id.
  const main = real.pages[0];
  const edit = named(main, "edit");
  const placeholder: DisplayComponent = {
    type: 52,
    typeName: "variable",
    attributes: [{ name: "objname", kind: "text", value: `_free${edit}` }],
    events: [],
  };
  equal("a free id", texts(change(real.pages, 0, edit, () => placeholder), real.pictures), [
    "nextion_main.h:37: EDIT = 3: id 3 is free on page main (its component was deleted)",
  ]);
  // The firmware's TAP_BTN is 36: a page with fewer components has nothing there.
  const short = real.pages.map((p, i) => (i === 1 ? { ...p, components: p.components.slice(0, 30) } : p));
  check(
    "no component with that id",
    texts(short, real.pictures).includes("nextion_main.h:62: TAP_BTN = 36: page performance has no component with id 36"),
    texts(short, real.pictures)
  );
  // A timer where the firmware expects a touch.
  const timer = main.components.find((c) => c.typeName === "timer")!;
  const timed = texts(change(real.pages, 0, edit, () => timer), real.pictures);
  check("a component that never reports", timed.length === 1 && /^nextion_main\.h:37: EDIT = 3: on page main id 3 is \w+, a timer, which never reports a touch$/.test(timed[0]), timed);
  // A handled touch whose component keeps quiet.
  const bankUp = named(main, "bankUp");
  equal("a handled touch that is not reported", texts(change(real.pages, 0, bankUp, (c) => withAttribute(c, "sendkey", 0)), real.pictures), [
    "nextion_main.cpp:73: BANK_UP = 6: the firmware acts on this touch, but main.bankUp does not report its touch",
  ]);
  // Pictures: the firmware sends 3 and 2.
  equal("a picture number past the end", texts(real.pages, real.pictures.slice(0, 3)), ["rack.cpp:8: r%d.picc=%d: there is no picture 3 (the project has 0 to 2)"]);
  equal(
    "a picture number that is a free id",
    texts(real.pages, real.pictures.map((p) => (p.id === 2 ? { ...p, free: true, width: 1, height: 1, fileName: "_free.png" } : p))),
    ["rack.cpp:8: r%d.picc=%d: picture 2 is a free id (the picture was deleted)"]
  );
  equal("pictures not given: not looked at", texts(real.pages, undefined), []);
  // A page id past the end, and a name nothing has.
  const more: FirmwareInfo = {
    ...firmware,
    pages: [...firmware.pages, { name: "SETUP_PAGE", value: 7, at: { file: "nextion_main.h", line: 27 } }],
    commands: [...firmware.commands, { at: { file: "ui.cpp", line: 99 }, format: 'title%d.txt="%s"', kind: "set", target: "title%d", attribute: "txt", args: "i, name", values: [] }],
  };
  equal("a page id and a name the project lacks", texts(real.pages, real.pictures, more), [
    "nextion_main.h:27: SETUP_PAGE = 7: the project has no page 7 (it has 0 to 3)",
    'ui.cpp:99: title%d.txt="%s": no page has a component called title%d',
  ]);
});

done("ids");
