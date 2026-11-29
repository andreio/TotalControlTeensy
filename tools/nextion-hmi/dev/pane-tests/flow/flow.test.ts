// The flow graph: what it reads out of a project and the firmware sources,
// what it says is wrong, and that the layout and the lines hold together.
import type { DisplayProject, FirmwareInfo } from "@pane/api";
import { setCode } from "@pane/code/context";
import { linkToPage, setAttributes } from "@pane/actions";
import { buildFlow, computedNode, FIRMWARE, FlowGraph, pageNode, startPage, storyOf } from "@pane/flow/graph";
import { autoLayout, Box, readingOrder } from "@pane/flow/layout";
import { drawLinks, linksOf } from "@pane/flow/wires";
import { knowledgeWords, touchKnowledge } from "@pane/flow/firmwareFacts";
import { check, done, equal, firmware, group, projects } from "./harness";

const all = projects();
const info = firmware();
const real = all.real;
if (!real) throw new Error("the tests need the real project as real.json");

const names = (project: DisplayProject, graph: FlowGraph) =>
  graph.links.map((l) => {
    const name = (id: string) => (id.startsWith("page:") ? project.pages[Number(id.slice(5))].name : id);
    return `${l.kind} ${name(l.from)}>${name(l.to)}${l.conditional ? "?" : ""} ${l.label}`;
  });
const pageIndex = (project: DisplayProject, name: string) => project.pages.findIndex((p) => p.name === name);
const componentIndex = (project: DisplayProject, page: number, name: string) =>
  project.pages[page].components.findIndex((c) => c.attributes.some((a) => a.name === "objname" && a.value === name));
const event = (page: number, component: number, section = "codesup") => ({ kind: "event" as const, page, component, section });
const boxesOf = (graph: FlowGraph, pages: number) => {
  const size = (id: string) => (id === FIRMWARE ? { w: 900, h: 240 } : id.startsWith("page:") ? { w: 256, h: 230 } : { w: 168, h: 54 });
  const positions = autoLayout(graph, pages, size);
  const boxes: Record<string, Box> = {};
  for (const id of Object.keys(positions)) boxes[id] = { ...positions[id], ...size(id) };
  return boxes;
};

group("the real project", () => {
  const graph = buildFlow(real, info);
  equal("starts on main", real.pages[graph.start].name, "main");
  equal("links", names(real, graph), [
    "swipe main>performance swipe left",
    "swipe main>performance2 swipe right",
    "swipe performance>performance2 swipe left",
    "swipe performance>main swipe right",
    "swipe performance2>main swipe left",
    "swipe performance2>performance swipe right",
    "return keybdA> on release",
    "return keybdA> on release",
    "report main>firmware 27 touches",
    "report performance>firmware 27 touches",
    "report performance2>firmware 27 touches",
    "firmware firmware>main? page %d",
    "firmware firmware>performance? page %d",
    "firmware firmware>performance2? page %d",
    "firmware firmware>keybdA? page %d",
  ]);
  equal("no ghosts", graph.ghosts, []);
  const fw = graph.firmware!;
  check("the firmware is there", fw.available);
  const row = (name: string) => fw.touches.find((t) => t.touch.name === name)!;
  equal("PAGE_LEFT = 8 is pageLeft on the three pages", [row("PAGE_LEFT").touch.value, row("PAGE_LEFT").handled, row("PAGE_LEFT").on.map((o) => `${real.pages[o.page].name}:${o.name}:${o.state}`)], [
    8,
    true,
    ["main:pageLeft:reports", "performance:pageLeft:reports", "performance2:pageLeft:reports"],
  ]);
  equal("BANK_UP is limited to MAIN_PAGE", row("BANK_UP").on.map((o) => real.pages[o.page].name), ["main"]);
  equal("L0 = 11 is r0 on main and q8 on the others", row("L0").on.map((o) => o.name), ["r0", "q8", "q8"]);
  equal("handled", fw.touches.filter((t) => t.handled).map((t) => t.touch.name), ["BANK_UP", "BANK_DOWN", "PAGE_LEFT", "PAGE_RIGHT", "L0", "L1", "L2", "L3", "L4", "L5", "L6", "L7", "L8", "TAP_BTN"]);
  check("every named touch has a component that reports it", fw.touches.every((t) => !t.unmatched));
  equal("id 16 is reported without a name", fw.unnamed.map((u) => [u.id, u.on.map((o) => o.name)]), [[16, ["q13", "q13", "q13"]]]);
  equal("page names by number", fw.pages.map((p) => [p.id.name, p.page === null ? null : real.pages[p.page].name]), [
    ["MAIN_PAGE", "main"],
    ["PERF1_PAGE", "performance"],
    ["PERF2_PAGE", "performance2"],
    ["TAP_PAGE", "keybdA"],
  ]);
  equal("page %d can open the four pages it names", fw.opens.map((o) => [o.command.format, o.computed, o.pages]), [["page %d", true, [0, 1, 2, 3]]]);
  const set = (key: string) => fw.sets.find((s) => `${s.target}.${s.attribute}` === key)!;
  equal("r%d.picc matches r0..r8 on main only", set("r%d.picc").matches.map((m) => [real.pages[m.page].name, m.names]), [["main", ["r0", "r1", "r2", "r3", "r4", "r5", "r6", "r7", "r8"]]]);
  equal("loop%d.txt matches eight texts on three pages", set("loop%d.txt").matches.map((m) => [real.pages[m.page].name, m.names.length]), [["main", 8], ["performance", 8], ["performance2", 8]]);
  equal("loop%d.txt is sent from two places", set("loop%d.txt").commands.length, 2);
  equal(
    "problems",
    graph.problems.map((p) => `${p.severity} ${p.kind}: ${p.text}`),
    [
      "info unnamedTouch: q13 (id 16) reports its touch on 3 pages, but the firmware has no name for id 16.",
      "info firmwareOnly: Only the firmware can open keybdA.",
    ]
  );
  equal(
    "the story",
    storyOf(real, graph).join(" "),
    "4 pages. The display starts on main. 81 touches on 3 pages are reported to the firmware, which changes the page itself with page %d. No control changes the page by its own code. Swiping also changes the page on main, performance and performance2."
  );
  equal("reading order", readingOrder(graph, real.pages.length).map((p) => real.pages[p].name), ["main", "performance", "performance2", "keybdA"]);

  equal("what the firmware makes of main.pageLeft", knowledgeWords(touchKnowledge(info, 0, 8)), "The firmware calls it PAGE_LEFT and acts on it (nextion_main.cpp:84).");
  equal("of main.edit", knowledgeWords(touchKnowledge(info, 0, 3)), "The firmware calls it EDIT and does nothing with it yet.");
  equal("of performance.bankUp", knowledgeWords(touchKnowledge(info, 1, 6)), "The firmware calls it BANK_UP, but acts on it only on MAIN_PAGE.");
  equal("of q13", knowledgeWords(touchKnowledge(info, 0, 16)), "The firmware has no name for this id.");
  equal("without sources", knowledgeWords(touchKnowledge(null, 0, 16)), null);
});

group("without firmware sources", () => {
  for (const none of [null, { available: false, pages: [], touches: [], commands: [] } as FirmwareInfo]) {
    const graph = buildFlow(real, none);
    check("the firmware is still a node, because touches go there", graph.firmware !== null && !graph.firmware.available);
    equal("reports are links", graph.links.filter((l) => l.kind === "report").length, 3);
    equal("nothing is said to open pages", graph.links.filter((l) => l.kind === "firmware").length, 0);
    equal("keybdA: nothing leads to it", graph.problems.map((p) => p.kind), ["unreachable"]);
  }
  const synth = all.synth_f973ae2;
  if (synth) equal("a project that reports nothing has no firmware node", buildFlow(synth, null).firmware, null);
});

group("links in code", () => {
  const main = pageIndex(real, "main");
  const performance = pageIndex(real, "performance");
  const pageLeft = componentIndex(real, main, "pageLeft");
  const edit = componentIndex(real, main, "edit");
  const linked = linkToPage(real, { page: main, component: pageLeft }, performance)!.doc;
  let graph = buildFlow(linked, info);
  const link = graph.links.find((l) => l.kind === "page")!;
  equal("a link by name", [link.from, link.to, link.conditional, link.removable, link.line, link.place], [pageNode(main), pageNode(performance), false, true, 1, event(main, pageLeft)]);
  equal("it starts at the control", graph.controls[main][pageLeft].links, [link.id]);
  check("the story counts it", storyOf(linked, graph).join(" ").includes("1 control changes the page by its own code."));
  check("its lines: its own and its page's report", linksOf(graph, { control: { page: main, component: pageLeft } }).size === 2);

  let doc = setCode(real, event(main, edit), "if(sys0==1)\n{\n  page 2\n}else\n{\n  page nosuch\n}\npage 9\npage sys1");
  graph = buildFlow(doc, info);
  equal(
    "conditional, missing by name, missing by number, computed",
    graph.links.filter((l) => l.kind === "page").map((l) => [l.to, l.conditional, l.condition]),
    [
      [pageNode(2), true, "if(sys0==1)"],
      ["missing:page nosuch", true, "else"],
      ["missing:page 9", false, null],
      [computedNode("sys1"), true, "page sys1"],
    ]
  );
  equal("missing targets are drawn", graph.ghosts.map((g) => g.label), ["page nosuch", "page 9"]);
  equal("and flagged", graph.problems.filter((p) => p.kind === "missingPage").map((p) => p.text), [
    "main.edit goes to page nosuch, which does not exist.",
    "main.edit goes to page 9, which does not exist.",
  ]);

  // Through a macro, and from a timer.
  doc = { ...real, macros: [{ name: "home", code: "page main" }, { name: "maybe", code: "if(sys0==1)\n{\n  call home\n}" }] };
  doc = setCode(doc, event(performance, componentIndex(real, performance, "edit")), "call maybe");
  doc = setCode(doc, event(performance, componentIndex(real, performance, "tap_timer"), "codestimer"), "page 2");
  graph = buildFlow(doc, info);
  equal(
    "macro and timer",
    graph.links.filter((l) => l.kind === "page").map((l) => [l.from, l.to, l.conditional, l.via ?? null, l.removable, l.label]),
    [
      [pageNode(performance), pageNode(main), true, "home", false, "on release"],
      [pageNode(performance), pageNode(2), false, null, true, "on its interval"],
    ]
  );

  // Generated lines are read, and not offered for removal.
  doc = setCode(real, event(main, edit), "//@gen edit\npage 1\n//@/gen");
  equal("generated", buildFlow(doc, info).links.filter((l) => l.kind === "page").map((l) => l.removable), [false]);

  // The startup script decides where the display starts.
  equal("start by name", startPage({ ...real, program: "page performance2" }), 2);
  equal("start by default", startPage({ ...real, program: "baud=9600" }), 0);
});

group("keyboards", () => {
  const main = pageIndex(real, "main");
  const keyboard = pageIndex(real, "keybdA");
  const loop0 = componentIndex(real, main, "loop0");
  let doc = setAttributes(real, main, loop0, { key: 1, vscope: 1 });
  let graph = buildFlow(doc, info);
  equal(
    "a field opens the keyboard, which returns to it",
    graph.links.filter((l) => l.kind === "keyboard" || l.kind === "return").map((l) => [l.kind, l.from, l.to]),
    [["keyboard", pageNode(main), pageNode(keyboard)], ["return", pageNode(keyboard), pageNode(main)], ["return", pageNode(keyboard), pageNode(main)]]
  );
  equal("keybdA is reached from the display now", graph.problems.filter((p) => p.node === pageNode(keyboard)), []);
  // A keyboard page is a tool many pages borrow: the way to it does not decide where it stands on the map.
  equal("on the map it comes last, though the first page leads to it", readingOrder(graph, doc.pages.length).map((p) => doc.pages[p].name), ["main", "performance", "performance2", "keybdA"]);
  doc = setAttributes(real, main, loop0, { key: 2 });
  graph = buildFlow(doc, info);
  equal("a keyboard page that is not in the project", graph.problems.filter((p) => p.kind === "noKeyboardPage").map((p) => p.text), [
    "main.loop0 opens the keyboard keybdB, but the project has no such page.",
  ]);
});

group("what is wrong", () => {
  const main = pageIndex(real, "main");
  // A swipe to a page that is not there.
  let graph = buildFlow(setAttributes(real, main, 0, { left: 7 }), info);
  equal("swipe to nowhere", graph.problems.filter((p) => p.kind === "missingPage").map((p) => p.text), ["Swiping left on main leads to page 7, which does not exist."]);

  // The component the firmware handles is gone: a free slot, or silent.
  const pageLeft = componentIndex(real, main, "pageLeft");
  const freed = {
    ...real,
    pages: real.pages.map((page) =>
      page.name === "keybdA"
        ? page
        : {
            ...page,
            components: page.components.map((c, i) =>
              i !== pageLeft
                ? c
                : { ...page.components[2], attributes: page.components[2].attributes.map((a) => (a.name === "objname" ? { ...a, value: `_free${i}` } : a)) }
            ),
          }
    ),
  };
  graph = buildFlow(freed, info);
  equal("an enum entry that matches only a free slot", graph.problems.filter((p) => p.kind === "unmatchedTouch").map((p) => [p.severity, p.text]), [
    ["warn", "The firmware expects touch PAGE_LEFT (id 8), but no page has a component with that id."],
  ]);
  check("and the touch is marked", graph.firmware!.touches.find((t) => t.touch.name === "PAGE_LEFT")!.unmatched);
  graph = buildFlow(setAttributes(real, main, pageLeft, { sendkey: 0 }), info);
  equal("a handled touch that is not reported", graph.problems.filter((p) => p.kind === "silentTouch").map((p) => p.text), [
    "The firmware handles touch PAGE_LEFT (id 8), but main.pageLeft does not report touches.",
  ]);

  // Firmware that names a page the project lacks, sets a name nobody has, opens a missing page.
  const odd: FirmwareInfo = {
    ...info,
    pages: [...info.pages, { name: "EXTRA_PAGE", value: 9, at: { file: "x.h", line: 1 } }],
    commands: [
      ...info.commands,
      { at: { file: "x.cpp", line: 2 }, format: "gone%d.txt=\"%s\"", kind: "set", target: "gone%d", attribute: "txt", args: "" },
      { at: { file: "x.cpp", line: 3 }, format: "page settings", kind: "page", args: "" },
    ],
  };
  graph = buildFlow(real, odd);
  equal(
    "firmware that expects what is not there",
    graph.problems.filter((p) => p.node === FIRMWARE).map((p) => p.text),
    [
      "The firmware sets gone%d.txt, but no page has a component named gone%d.",
      "The firmware sends page settings, but there is no page settings.",
      "The firmware calls page 9 EXTRA_PAGE, but the project has only 4 pages.",
    ]
  );

  // A page with no way in and none out.
  const island = { ...real, pages: [...real.pages, { ...real.pages[3], name: "island", key: null, components: [real.pages[3].components[0], real.pages[3].components[1]] }] };
  graph = buildFlow(island, info);
  equal("an island", graph.problems.filter((p) => p.node === pageNode(4)).map((p) => p.kind), ["unreachable", "deadEnd"]);

  const synth = all.synth_f973ae2;
  if (synth) {
    graph = buildFlow(synth, null);
    equal("the sample: what it flags", graph.problems.map((p) => p.text), ["Nothing leads to Error.", "Error has no way out.", "USB_FW_Update has no way out."]);
    equal("the sample: computed targets are not nodes", graph.ghosts, []);
    check("the sample: `page origin.val` is a way out", graph.links.some((l) => l.to === computedNode("origin.val")));
  }
});

group("layout and lines", () => {
  for (const [name, project] of Object.entries(all)) {
    const graph = buildFlow(project, name === "real" ? info : null);
    const boxes = boxesOf(graph, project.pages.length);
    const list = Object.entries(boxes);
    check(`${name}: every page has a place`, project.pages.every((_, p) => boxes[pageNode(p)] !== undefined));
    let overlaps = 0;
    for (let i = 0; i < list.length; i++) {
      for (let j = i + 1; j < list.length; j++) {
        const [a, b] = [list[i][1], list[j][1]];
        if (a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h) overlaps++;
      }
    }
    equal(`${name}: no two nodes overlap`, overlaps, 0);
    const drawn = drawLinks(graph, boxes, project);
    const drawable = graph.links.filter((l) => boxes[l.from] && boxes[l.to]);
    const twins = drawn.filter((d) => d.twin !== undefined).length;
    equal(`${name}: every link between two nodes is drawn once`, drawn.length + twins, drawable.length);
    check(`${name}: lines are finite`, drawn.every((d) => !/NaN|Infinity/.test(d.wire.d)));
    // A line ends on its target's top or bottom edge.
    check(
      `${name}: lines end on their target`,
      drawn.every((d) => {
        const box = boxes[d.link.to];
        return d.wire.end.x >= box.x - 0.5 && d.wire.end.x <= box.x + box.w + 0.5 && (Math.abs(d.wire.end.y - box.y) < 0.5 || Math.abs(d.wire.end.y - box.y - box.h) < 0.5);
      })
    );
  }
  const graph = buildFlow(real, info);
  const drawn = drawLinks(graph, boxesOf(graph, real.pages.length), real);
  equal("the real project: three swipe lines, each with its way back", drawn.filter((d) => d.link.kind === "swipe").map((d) => d.twin !== undefined), [true, true, true]);
  equal("strokes", [...new Set(drawn.map((d) => `${d.link.kind}:${d.tone}:${d.stroke}`))], ["swipe:sky:dotted", "report:emerald:solid", "firmware:emerald:dashed"]);
});

done("flow");
