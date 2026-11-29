// The action model: code → actions → code.
import { listCode, setCode } from "@pane/code/context";
import {
  Action,
  actionOf,
  describeAction,
  dropAction,
  insertAction,
  linkToPage,
  phraseText,
  readEvent,
  removeAction,
  replaceAction,
  resolvePage,
  statementFor,
  writeEvent,
} from "@pane/actions";
import { check, done, equal, group, projects } from "./harness";

const all = projects();

group("round trip", () => {
  for (const [name, project] of Object.entries(all)) {
    let events = 0;
    let actions = 0;
    let custom = 0;
    let missedPages = 0;
    for (const unit of listCode(project)) {
      events++;
      const model = readEvent(unit.code);
      const written = writeEvent(model);
      check(`${name} ${unit.title}`, written === unit.code, { written, code: unit.code });
      for (const item of model.items) {
        if (item.kind === "action") {
          actions++;
          // Every action line, regenerated, is the line: the statement is canonical.
          check(`${name} ${unit.title} line ${item.line + 1}`, model.lines[item.line].includes(statementFor(item.action)));
        } else {
          custom += item.statements;
          // No page change hides in custom code.
          for (let l = item.line; l <= item.to; l++) if (/^\s*page\s/.test(model.lines[l])) missedPages++;
        }
      }
      // Items are in order, don't overlap and stay inside the code.
      let previous = -1;
      for (const item of model.items) {
        const last = item.kind === "code" ? item.to : item.line;
        check(`${name} ${unit.title} item order`, item.line > previous && last >= item.line && last < model.lines.length);
        previous = last;
      }
    }
    check(`${name}: page statements all read as actions`, missedPages === 0, missedPages);
    console.log(`     ${name}: ${events} blocks of code, ${actions} actions, ${custom} custom statements`);
  }
});

group("each kind reads and writes", () => {
  const cases: [string, Action, string][] = [
    ["page main", { kind: "page", target: { by: "name", name: "main" } }, "Go to page main"],
    ["page 2", { kind: "page", target: { by: "number", number: 2 } }, "Go to page 2"],
    ["page loadpageid.val", { kind: "page", target: { by: "expression", expression: "loadpageid.val" } }, "Go back to the page that opened this one"],
    ["vis b0,0", { kind: "show", component: "b0", show: false }, "Hide b0"],
    ["vis b0,1", { kind: "show", component: "b0", show: true }, "Show b0"],
    ["vis 255,0", { kind: "show", component: "255", show: false }, "Hide everything on the page"],
    ["tsw b0,0", { kind: "touch", component: "b0", enable: false }, "Stop b0 taking touches"],
    ["click b1,1", { kind: "click", component: "b1", press: true }, "Act as if b1 was pressed"],
    ["click b1,0", { kind: "click", component: "b1", press: false }, "Act as if b1 was released"],
    ['t0.txt="a=b, c"', { kind: "set", target: "t0.txt", operator: "=", value: '"a=b, c"' }, 'Set t0 text to "a=b, c"'],
    ["n0.val=n1.val+3", { kind: "set", target: "n0.val", operator: "=", value: "n1.val+3" }, "Set n0 value to n1.val+3"],
    ["main.n0.val=3", { kind: "set", target: "main.n0.val", operator: "=", value: "3" }, "Set main.n0 value to 3"],
    ["q0.picc=3", { kind: "set", target: "q0.picc", operator: "=", value: "3" }, "Set q0 picture to 3"],
    ["t0.bco=63488", { kind: "set", target: "t0.bco", operator: "=", value: "63488" }, "Set t0 background colour to 63488"],
    ["sys0=1", { kind: "set", target: "sys0", operator: "=", value: "1" }, "Set sys0 to 1"],
    ["n0.val+=13", { kind: "set", target: "n0.val", operator: "+=", value: "13" }, "Add 13 to n0 value"],
    ["n0.val--", { kind: "set", target: "n0.val", operator: "--", value: "" }, "Subtract 1 from n0 value"],
    ["tm0.en=1", { kind: "run", component: "tm0", start: true }, "Start tm0"],
    ["tm0.en=0", { kind: "run", component: "tm0", start: false }, "Stop tm0"],
    ["call blink_all", { kind: "call", macro: "blink_all" }, "Run macro blink_all"],
    ["printh 65 00 01 ff ff ff", { kind: "send", with: "printh", data: "65 00 01 ff ff ff" }, "Send bytes 65 00 01 ff ff ff to the firmware"],
    ["prints t0.txt,0", { kind: "send", with: "prints", data: "t0.txt,0" }, "Send t0.txt to the firmware"],
    ['print "x"', { kind: "send", with: "print", data: '"x"' }, 'Send "x" to the firmware'],
    ["get n0.val", { kind: "send", with: "get", data: "n0.val" }, "Send n0.val to the firmware, as an answer"],
    ["sendme", { kind: "send", with: "sendme", data: "" }, "Tell the firmware which page is showing"],
  ];
  for (const [statement, action, words] of cases) {
    equal(`read ${statement}`, actionOf(statement), action);
    equal(`write ${statement}`, statementFor(action), statement);
    equal(`words ${statement}`, phraseText(describeAction(action)), words);
  }
  equal("its own", phraseText(describeAction({ kind: "set", target: "edit.picc", operator: "=", value: "3" }, { self: "edit" })), "Set its own picture to 3");
});

group("what is not an action stays custom code", () => {
  for (const statement of [
    "page  1", // the compiler: "extra space after instruction"
    "page",
    "vis b0,va0.val",
    "vis b0, 0",
    "t0.txt = \"x\"",
    "p[1].b[2].val=3",
    "covx n0.val,t0.txt,0,0",
    "n0.val==3",
    "if(n0.val==3)",
    "goto done",
    "return",
    "done:",
    "ref t0",
    "n0.val<<=1",
    "int a=1",
  ]) {
    equal(statement, actionOf(statement), null);
  }
  const model = readEvent("covx n0.val,t0.txt,0,0\n// why\nref t0\npage 1\nbaud=9600 // odd\n");
  equal(
    "stretches",
    model.items.map((i) => [i.kind, i.line, i.kind === "code" ? i.to : i.line, i.afterPage]),
    [["code", 0, 2, false], ["action", 3, 3, false], ["action", 4, 4, true]]
  );
});

group("conditional", () => {
  const code = [
    "t0.txt=\"a\"", // 0 always
    "if(sys0==1)", // 1
    "{", // 2
    "  page 1", // 3 conditional
    "}else if(sys0==2)", // 4
    "{", // 5
    "  page 2 // two", // 6 conditional
    "}else", // 7
    "{", // 8
    "  while(n0.val<3)", // 9
    "  {", // 10
    "    n0.val++", // 11 conditional, while
    "  }", // 12
    "  vis b0,0", // 13 conditional, else
    "}", // 14
    "vis b1,1", // 15 always
    "if(sys1==1)", // 16
    "{", // 17
    "  return", // 18 custom
    "}", // 19
    "page main", // 20 conditional: after return
    "vis b2,0", // 21 conditional, but not after an unconditional page
  ].join("\n");
  const model = readEvent(code);
  equal(
    "standing",
    model.items.map((i) => [i.line, i.conditional, i.condition, i.afterPage]),
    [
      [0, false, null, false],
      [3, true, "if(sys0==1)", false],
      [6, true, "else if(sys0==2)", false],
      [11, true, "while(n0.val<3)", false],
      [13, true, "else", false],
      [15, false, null, false],
      [18, true, "if(sys1==1)", false],
      [20, true, "after return", false],
      [21, true, "after return", false],
    ]
  );
  equal("round trip", writeEvent(model), code);
  const after = readEvent("page 1\nvis b0,0\ncovx a,b,0,0");
  equal("after an unconditional page", after.items.map((i) => i.afterPage), [false, true, true]);
});

group("generated and linked regions", () => {
  const code = "//@gen r0\nr0.picc=3\ncovx a,b,0,0\n//@/gen\n//@shared blink\nvis b0,0\n//@end\nvis b1,1";
  const model = readEvent(code);
  equal(
    "regions",
    model.items.map((i) => [i.kind, i.line, i.generated, i.shared]),
    [["action", 1, "r0", null], ["code", 2, "r0", null], ["action", 5, null, "blink"], ["action", 7, null, null]]
  );
  equal("round trip", writeEvent(model), code);
  equal("a generated line is not removed", removeAction(code, 1), code);
  equal("nor changed", replaceAction(code, 1, { kind: "show", component: "b0", show: true }), code);
  equal(
    "a new action stays out of the generated lines",
    insertAction("//@gen nav\npage main\n//@/gen", { kind: "show", component: "b0", show: false }),
    { code: "vis b0,0\n//@gen nav\npage main\n//@/gen", line: 0 }
  );
});

group("edits touch one line", () => {
  const code = "  t0.txt=\"a\"   // keep\n\tif(sys0==1)\n\t{\n\t\tpage 1 // go\n\t}\nref t0\n";
  equal("remove", removeAction(code, 3), "  t0.txt=\"a\"   // keep\n\tif(sys0==1)\n\t{\n\t}\nref t0\n");
  equal("remove custom code: no", removeAction(code, 5), code);
  equal(
    "replace keeps indent and comment",
    replaceAction(code, 3, { kind: "page", target: { by: "name", name: "main" } }),
    "  t0.txt=\"a\"   // keep\n\tif(sys0==1)\n\t{\n\t\tpage main // go\n\t}\nref t0\n"
  );
  equal("insert at the end, before trailing blank lines", insertAction(code, { kind: "show", component: "b0", show: false }), {
    code: "  t0.txt=\"a\"   // keep\n\tif(sys0==1)\n\t{\n\t\tpage 1 // go\n\t}\nref t0\nvis b0,0\n",
    line: 6,
  });
  equal("insert into nothing", insertAction("", { kind: "page", target: { by: "name", name: "main" } }), { code: "page main", line: 0 });
  equal(
    "anything but a page change goes before one that always runs",
    insertAction("vis b0,0\npage main", { kind: "run", component: "tm0", start: true }),
    { code: "vis b0,0\ntm0.en=1\npage main", line: 1 }
  );
  equal(
    "a page change goes last",
    insertAction("vis b0,0\n//@shared x\nvis b1,0\n//@end", { kind: "page", target: { by: "name", name: "main" } }),
    { code: "vis b0,0\n//@shared x\nvis b1,0\n//@end\npage main", line: 4 }
  );
  equal("insert after a line", insertAction("vis b0,0\n  vis b1,0\nvis b2,0", { kind: "call", macro: "m" }, { after: 1 }), {
    code: "vis b0,0\n  vis b1,0\n  call m\nvis b2,0",
    line: 2,
  });
});

group("a long press: the block's closing region", () => {
  // What blocks/plan.ts writes into the release event of a block with a long press.
  const top = "//@gen save\nif(lp.en==1)\n{\n  lp.en=0\n  save.picc=4\n//@/gen";
  const bottom = "//@gen save.end\n}\n//@/gen";
  const wrap = `${top}\n${bottom}`;
  const show: Action = { kind: "show", component: "b0", show: false };
  const go: Action = { kind: "page", target: { by: "name", name: "main" } };

  equal("an appended statement goes before the closing region", insertAction(wrap, show), {
    code: `${top}\nvis b0,0\n${bottom}`,
    line: 6,
  });
  equal("so does a page change", insertAction(wrap, go), { code: `${top}\npage main\n${bottom}`, line: 6 });
  equal("with trailing blank lines too", insertAction(`${wrap}\n\n`, show).code, `${top}\nvis b0,0\n${bottom}\n\n`);
  const one = insertAction(wrap, show).code;
  equal("a second one goes after the first, still inside", insertAction(one, { kind: "call", macro: "m" }), {
    code: `${top}\nvis b0,0\ncall m\n${bottom}`,
    line: 7,
  });
  const linked = insertAction(one, go).code;
  equal("a page change goes last, inside", linked, `${top}\nvis b0,0\npage main\n${bottom}`);
  equal("and what is added later goes before it", insertAction(linked, { kind: "call", macro: "m" }).code, `${top}\nvis b0,0\ncall m\npage main\n${bottom}`);

  const model = readEvent(linked);
  equal(
    "the short press is read as always running, inside the block",
    model.items.filter((i) => i.generated === null).map((i) => [i.line, i.conditional, i.condition, i.within]),
    [[6, false, null, "save"], [7, false, null, "save"]]
  );
  equal(
    "the block's own lines are as before",
    model.items.filter((i) => i.generated !== null).map((i) => [i.line, i.generated, i.conditional, i.condition]),
    [[3, "save", true, "if(lp.en==1)"], [4, "save", true, "if(lp.en==1)"]]
  );
  equal("round trip", writeEvent(model), linked);
  equal("after the closing region nothing is inside", readEvent(`${wrap}\nvis b0,0`).items.at(-1)!.within, null);
  equal("an if of the user's inside it is still a condition", readEvent(`${top}\nif(sys0==1)\n{\nvis b0,0\n}\n${bottom}`).items.at(-1), {
    kind: "action", line: 8, action: show, conditional: true, condition: "if(sys0==1)", afterPage: false, generated: null, shared: null, within: "save",
  });
  equal("removing the statement leaves the regions", removeAction(linked, 6), `${top}\npage main\n${bottom}`);
  equal("the closing brace is the block's", removeAction(linked, 9), linked);

  // A region at the end that closes nothing is no reason to go before it.
  equal(
    "after a trailing region that is not a closing one",
    insertAction("vis b1,1\n//@gen save\nsave.picc=4\n//@/gen", show),
    { code: "vis b1,1\n//@gen save\nsave.picc=4\n//@/gen\nvis b0,0", line: 4 }
  );
  equal("an unclosed region is not a region", insertAction("//@gen save.end\n}", show), { code: "//@gen save.end\n}\nvis b0,0", line: 2 });
  equal(
    "user code after the closing region: the end is the end",
    insertAction(`${wrap}\ncovx a,b,0,0`, show),
    { code: `${wrap}\ncovx a,b,0,0\nvis b0,0`, line: 10 }
  );

  // In a document: a link from the flow view lands inside, and a second link retargets it.
  const real = all.real ?? Object.values(all)[0];
  const main = real.pages.findIndex((p) => p.name === "main");
  const edit = real.pages[main].components.findIndex((c) => c.attributes.some((a) => a.name === "objname" && a.value === "edit"));
  const place = { kind: "event" as const, page: main, component: edit, section: "codesup" };
  const doc = setCode(real, place, wrap);
  const first = linkToPage(doc, { page: main, component: edit }, 1)!;
  const codeOf = (d: typeof doc) => d.pages[main].components[edit].events.find((e) => e.section === "codesup")!.code;
  equal("linkToPage writes inside the wrap", [first.outcome, codeOf(first.doc)], ["added", `${top}\npage ${real.pages[1].name}\n${bottom}`]);
  const second = linkToPage(first.doc, { page: main, component: edit }, 2)!;
  equal("a second link retargets the one statement", [second.outcome, codeOf(second.doc)], ["retargeted", `${top}\npage ${real.pages[2].name}\n${bottom}`]);
  equal("removing the link leaves the block's code", codeOf(dropAction(first.doc, first.place, first.line)), wrap);
});

group("marker lines", () => {
  const markers = [
    '//@page {"sheets":{"lit":5,"normal":4}}',
    '//@block edit button {"art":"wrap","parts":{"state":"edit","touch":"edit"},"pictures":{"normal":2',
    '//@+ ,"pressed":3},"report":"both"}',
    '//@block loop%d tile {"art":"wrap","repeat":{"count":8}}',
  ];
  const head = markers.join("\n");
  const show: Action = { kind: "show", component: "b0", show: false };
  equal("no items", readEvent(head).items, []);
  equal("the startup script's too", readEvent('//@theme {"name":"stage"}\n//@layout shared {"pages":["main"]}\n//@+ more').items, []);
  equal("a new action goes below them", insertAction(head, show), { code: `${head}\nvis b0,0`, line: 4 });
  const code = `${head}\ncovx a,b,0,0\nvis b1,1\npage main`;
  equal(
    "they are no part of a row of custom code",
    readEvent(code).items.map((i) => [i.kind, i.line, i.kind === "code" ? i.to : i.line]),
    [["code", 4, 4], ["action", 5, 5], ["action", 6, 6]]
  );
  // A marker in the middle of custom code (moved there by hand) splits the row instead of hiding in it.
  equal(
    "a marker between custom statements ends the row",
    readEvent(`covx a,b,0,0\n${markers[3]}\ncovx c,d,0,0`).items.map((i) => [i.kind, i.line, i.kind === "code" ? i.to : null]),
    [["code", 0, 0], ["code", 2, 2]]
  );
  equal("an ordinary comment does not", readEvent("covx a,b,0,0\n// note\ncovx c,d,0,0").items.map((i) => [i.line, i.kind === "code" ? i.to : null]), [[0, 2]]);
  for (let line = 0; line < markers.length; line++) {
    equal(`line ${line + 1} is not removed`, removeAction(code, line), code);
    equal(`line ${line + 1} is not replaced`, replaceAction(code, line, show), code);
  }
  const kept = (next: string) => next.split("\n").slice(0, markers.length).join("\n") === head;
  check("insert at the end keeps them on top", kept(insertAction(code, show).code));
  check("insert before the first statement keeps them on top", kept(insertAction(code, show, { before: 4 }).code));
  equal("insert before the first line does not part a marker from its continuation", insertAction(code, show, { after: 1 }), {
    code: [...markers.slice(0, 3), "vis b0,0", markers[3], "covx a,b,0,0", "vis b1,1", "page main"].join("\n"),
    line: 3,
  });
  check("remove keeps them", kept(removeAction(code, 5)));
  check("replace keeps them", kept(replaceAction(code, 6, { kind: "page", target: { by: "number", number: 1 } })));
  equal("round trip", writeEvent(readEvent(code)), code);
  equal("//@+ needs nothing after it to be one", readEvent("//@+").items, []);
  equal("//@blocks is not a marker, just a comment", readEvent("covx a,b,0,0\n//@blocks\ncovx c,d,0,0").items.length, 1);
});

group("linking in a document", () => {
  const real = all.real ?? Object.values(all)[0];
  const main = real.pages.findIndex((p) => p.name === "main");
  const performance = real.pages.findIndex((p) => p.name === "performance");
  const pageLeft = real.pages[main].components.findIndex((c) => c.attributes.some((a) => a.name === "objname" && a.value === "pageLeft"));
  check("the real project has main.pageLeft", main >= 0 && performance >= 0 && pageLeft > 0);
  const before = real.pages[main].components[pageLeft].events.find((e) => e.section === "codesup")!.code;
  const linked = linkToPage(real, { page: main, component: pageLeft }, performance)!;
  equal("outcome", linked.outcome, "added");
  const codeNow = linked.doc.pages[main].components[pageLeft].events.find((e) => e.section === "codesup")!.code;
  equal("adds one line at the end", codeNow, `${before}\npage performance`);
  // Nothing else in the document changed: same objects everywhere else.
  check("other pages untouched", linked.doc.pages.every((p, i) => i === main || p === real.pages[i]));
  check(
    "other components untouched",
    linked.doc.pages[main].components.every((c, i) => i === pageLeft || c === real.pages[main].components[i])
  );
  equal("again: unchanged", linkToPage(linked.doc, { page: main, component: pageLeft }, performance)!.outcome, "unchanged");
  const moved = linkToPage(linked.doc, { page: main, component: pageLeft }, 2)!;
  equal("another page: retargeted", [moved.outcome, moved.was], ["retargeted", "page performance"]);
  equal(
    "retargeted code",
    moved.doc.pages[main].components[pageLeft].events.find((e) => e.section === "codesup")!.code,
    `${before}\npage ${real.pages[2].name}`
  );
  const removed = dropAction(linked.doc, linked.place, linked.line);
  equal("removing the link removes that one statement", removed.pages[main].components[pageLeft].events.find((e) => e.section === "codesup")!.code, before);
  equal("no release event: no link", linkToPage(real, { page: main, component: 1 }, performance), null);

  equal("resolve by name", resolvePage({ by: "name", name: "performance" }, real), { kind: "page", index: performance });
  equal("resolve a number past the end", resolvePage({ by: "number", number: 9 }, real), { kind: "missing", label: "9" });
  equal("resolve a global", resolvePage({ by: "name", name: "sys0" }, real), { kind: "computed", expression: "sys0" });
  equal("resolve a wrong name", resolvePage({ by: "name", name: "nosuch" }, real), { kind: "missing", label: "nosuch" });
  equal("resolve the caller", resolvePage({ by: "expression", expression: "loadpageid.val" }, real), { kind: "caller" });

  // A linked block: the other copies follow an action edit, as they follow typing.
  const place = { kind: "event" as const, page: main, component: pageLeft, section: "codesup" };
  const other = { kind: "event" as const, page: performance, component: pageLeft, section: "codesup" };
  let doc = setCode(real, place, "//@shared nav\nvis edit,0\n//@end");
  doc = setCode(doc, other, "//@shared nav\nvis edit,0\n//@end");
  const changed = dropAction(doc, place, 1);
  equal("linked copy follows", changed.pages[performance].components[pageLeft].events.find((e) => e.section === "codesup")!.code, "//@shared nav\n//@end");
});

done("actions");
