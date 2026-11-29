// Storage: blocks as marker comment lines. Round trips, the 200-character
// limit, lines that survive the official editor's trimming, and that every
// other line of code stays byte for byte.
import { parseShared } from "@pane/code/shared";
import { docOf } from "@pane/document";
import {
  BlockSpec,
  genBody,
  genRegions,
  Layout,
  LINE_LIMIT,
  markerLines,
  readPageBlocks,
  readProjectBlocks,
  removeGen,
  setGen,
  setTheme,
  stableJson,
  updatePageBlocks,
  userCode,
  writePageBlocks,
  writeProjectBlocks,
} from "@pane/blocks";
import { check, done, equal, group, realProject } from "./harness";

const doc = docOf(realProject());
const main = doc.pages[0];

const NASTY: BlockSpec = {
  name: "r%d",
  kind: "toggle",
  art: "wrap",
  parts: { touch: "r%d", state: "r%d" },
  repeat: { count: 9 },
  pictures: { normal: 2, on: 3 },
  look: {
    label: 'He said "hi" \\ // /* */ ; = \' {x} [y] <z> %d, a\tb  two  spaces é µ €',
    caption: " ".repeat(40) + "x" + " ".repeat(40),
    options: ["{}[]:,\"\\//;=()'!@#$%^&*~`|<>?", "//@end", "//@shared x", "//@+ y"],
  },
  firmware: ["state"],
};
const TILE: BlockSpec = {
  name: "loop%d",
  kind: "tile",
  art: "wrap",
  parts: { label: "loop%d", touch: "loop%d" },
  repeat: { count: 8 },
  behaviours: { blink: { bit: 0 } },
};

group("stable JSON", () => {
  equal("sorted keys, no spaces", stableJson({ b: 1, a: { d: [1, { z: 1, y: 2 }], c: "x" } }), '{"a":{"c":"x","d":[1,{"y":2,"z":1}]},"b":1}');
  check("ASCII only", /^[\x20-\x7e]*$/.test(stableJson(NASTY)));
  equal("reads back", JSON.parse(stableJson(NASTY)), JSON.parse(JSON.stringify(NASTY)));
  equal("undefined members are left out", stableJson({ a: undefined, b: 1 }), '{"b":1}');
});

group("marker lines", () => {
  const json = stableJson(NASTY.look);
  const lines = markerLines("//@block r%d toggle", json);
  check("several lines", lines.length > 1);
  check("none over the limit", lines.every((line) => line.length <= LINE_LIMIT), lines.map((l) => l.length));
  check("first lines are full", lines.slice(0, -1).every((line) => line.length >= LINE_LIMIT - 60));
  check("no line ends in a space", lines.every((line) => !line.endsWith(" ")));
  check("no continuation starts with a space", lines.slice(1).every((line) => line.startsWith("//@+ ") && line[5] !== " "));
  const joined = lines[0].slice("//@block r%d toggle ".length) + lines.slice(1).map((l) => l.slice(5)).join("");
  equal("joined again they are the JSON", joined, json);
});

group("a page's blocks", () => {
  const record = { sheets: { normal: 4, lit: 5 } };
  const written = writePageBlocks(main, { record, blocks: [NASTY, TILE] });
  check("a new page object", written !== main);
  const read = readPageBlocks(written);
  equal("no problems", read.problems, []);
  equal("the record", read.record, record);
  equal("the blocks", read.blocks, [NASTY, TILE]);
  check("writing the same again changes nothing", writePageBlocks(written, read) === written);
  check("every other component is the same object", written.components.every((c, i) => i === 0 || c === main.components[i]));
  const code = written.components[0].events[0].code;
  check("all lines within the limit", code.split("\n").every((line) => line.length <= LINE_LIMIT));
  equal("the shared-code markers see nothing", parseShared(code), { blocks: [], problems: [] });
  equal("other events untouched", written.components[0].events.slice(1), main.components[0].events.slice(1));

  // What Nextion Editor does to lines: trims both ends, drops blank ones.
  const trimmed = code.split("\n").map((line) => "   " + line + "  ").map((line) => line.trim()).filter(Boolean).join("\n");
  equal("survives the official editor's trimming", trimmed, code);

  const none = writePageBlocks(written, { record: {}, blocks: [] });
  equal("removing everything restores the code", none.components[0].events[0].code, main.components[0].events[0].code);
});

group("code around the markers", () => {
  const user = ["  //my note", "sys0=1", "//@shared tap", "  tap.val=1", "//@end", "", "page 1  "].join("\n");
  const page = { ...main, components: main.components.map((c, i) => (i === 0 ? { ...c, events: c.events.map((e, j) => (j === 0 ? { ...e, code: user } : e)) } : c)) };
  const written = writePageBlocks(page, { blocks: [TILE] });
  const code = written.components[0].events[0].code;
  check("markers on top", code.startsWith("//@block loop%d tile "));
  check("the user's lines follow, byte for byte", code.endsWith("\n" + user));
  equal("userCode gives them back", userCode(code), user);
  equal("the linked block is still read", parseShared(code).blocks.map((b) => b.name), ["tap"]);
  const changed = writePageBlocks(written, { blocks: [{ ...TILE, repeat: { count: 4 } }, NASTY] });
  check("after a change too", changed.components[0].events[0].code.endsWith("\n" + user));
  equal("and after removing", writePageBlocks(changed, { blocks: [] }).components[0].events[0].code, user);

  // Markers the user moved below their own code are found, and left where they are if nothing changes.
  const moved = ["sys0=1", ...code.split("\n").filter((l) => l.startsWith("//@block") || l.startsWith("//@+"))].join("\n");
  const movedPage = { ...page, components: page.components.map((c, i) => (i === 0 ? { ...c, events: c.events.map((e, j) => (j === 0 ? { ...e, code: moved } : e)) } : c)) };
  equal("found anywhere in the event", readPageBlocks(movedPage).blocks, [TILE]);
  check("not rewritten when equal", writePageBlocks(movedPage, { blocks: [TILE] }) === movedPage);
});

group("damaged lines", () => {
  const bad = ['//@block r0 toggle {"art":"wrap","parts":{"touch":"r0"', "//@block loop0", '//@block q7 button {"art":"wrap","parts":{"touch":"q7"}}', '//@block q7 button {"art":"wrap","parts":{"touch":"q7"}}', "sys0=1"].join("\n");
  const page = { ...main, components: main.components.map((c, i) => (i === 0 ? { ...c, events: c.events.map((e, j) => (j === 0 ? { ...e, code: bad } : e)) } : c)) };
  const read = readPageBlocks(page);
  equal("the readable one is read", read.blocks.map((b) => b.name), ["q7"]);
  equal("problems name their lines", read.problems.map((p) => p.line), [1, 2, 4]);
  const written = writePageBlocks(page, { blocks: [...read.blocks, TILE] });
  const lines = written.components[0].events[0].code.split("\n");
  check("damaged lines stay", lines.includes(bad.split("\n")[0]) && lines.includes("//@block loop0"));
  check("user code stays", lines[lines.length - 1] === "sys0=1");
});

group("the project's theme and layouts", () => {
  const theme = { name: "stage", accent: "#ff8800", radius: 8 };
  const layout: Layout = { name: "perf", pages: ["main", "performance", "performance2"], shared: ["edit", "copy"], vary: { blink: ["vscope"] } };
  const written = writeProjectBlocks(doc, { theme, layouts: [layout] });
  check("the script keeps its own lines at the end", written.program.endsWith(doc.program));
  const read = readProjectBlocks(written);
  equal("theme", read.theme, theme);
  equal("layouts", read.layouts, [layout]);
  check("writing the same again changes nothing", writeProjectBlocks(written, read) === written);
  equal("taking them away restores the script", writeProjectBlocks(written, { theme: null, layouts: [] }).program, doc.program);
  equal("setTheme keeps the layouts", readProjectBlocks(setTheme(written, { name: "other" })).layouts, [layout]);
  const crlf = { program: doc.program.replace(/\n/g, "\r\n") };
  const w2 = writeProjectBlocks(crlf, { theme, layouts: [] });
  check("CRLF scripts stay CRLF", !/[^\r]\n/.test(w2.program) && w2.program.endsWith(crlf.program));
  equal("pages are not touched", updatePageBlocks(doc, 0, (c) => c), doc);
});

group("generated regions", () => {
  const code = "//my line\nedit.picc=3";
  const a = setGen(code, "edit", ["edit.picc=5"]);
  equal("added at the top", a, "//@gen edit\nedit.picc=5\n//@/gen\n//my line\nedit.picc=3");
  equal("read back", genBody(a, "edit"), ["edit.picc=5"]);
  const b = setGen(a, "edit", ["edit.picc=6", "x.val=1"]);
  equal("rewritten in place", b, "//@gen edit\nedit.picc=6\nx.val=1\n//@/gen\n//my line\nedit.picc=3");
  check("unchanged when the same", setGen(b, "edit", ["edit.picc=6", "x.val=1"]) === b);
  const c = setGen(b, "edit.end", ["}"], "bottom");
  equal("a second one at the bottom", genRegions(c).map((r) => r.name), ["edit", "edit.end"]);
  equal("removed", setGen(setGen(c, "edit", null), "edit.end", null), code);
  equal("removeGen", removeGen(c, () => true), code);
  equal("the shared-code markers see nothing", parseShared(c), { blocks: [], problems: [] });
  const withMarker = writePageBlocks(main, { blocks: [TILE] }).components[0].events[0].code;
  check("goes below the block markers", setGen(withMarker, "x", ["sys0=1"]).startsWith("//@block loop%d"));
});

done("storage");
