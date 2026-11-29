// The Pictures and fonts view's reckoning: what a delete does where picture
// ids are kept and where they are not, what closing the gaps moves, which
// firmware lines send picture numbers, and which pictures the editor drew.
import { readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import type { DisplayPage, FirmwareInfo, Picture } from "@pane/api";
import { compactEffect, deleteEffect, firmwarePictureUses, usageOf, usageOfId } from "@pane/assets/usage";
import { generatedName, generatedOwners, isFreePicture, isGeneratedPicture, pictureLabel } from "@pane/assets/generated";
import { setCode } from "@pane/code/context";
import { docOf } from "@pane/document";
import { check, done, equal, group, projects } from "./harness";

const all = projects();
const real = all.real ?? all.total;
const doc = docOf(real);
const usage = usageOf(doc, "picture");
const firmware: FirmwareInfo = JSON.parse(readFileSync(join(dirname(process.env.FLOW_FIRMWARE!), "firmware.server.json"), "utf8"));

group("deleting a picture", () => {
  const count = real.pictures.length;
  check("the real project has four pictures, and 2 and 3 are used", count === 4 && usageOfId(usage, 2).shown.length > 0 && usageOfId(usage, 3).code.length > 0);

  const kept = deleteEffect(usage, 2, count, true);
  equal("ids kept: nothing moves and nothing follows", [kept.moved, kept.followed], [[], []]);
  check("what said 2 still says 2", kept.left.length > 0 && kept.left.every((use) => use.id === 2));
  check("only code that names 2 itself is listed", kept.code.length > 0 && kept.code.every((use) => use.id === 2));

  const moving = deleteEffect(usage, 2, count);
  equal("an older server: later pictures move down", moving.moved, [{ from: 3, to: 2 }]);
  check("attributes above it follow", moving.followed.every((use) => use.id === 3));
  check("code that names 2 or 3 is listed", moving.code.some((use) => use.id === 3) && moving.code.some((use) => use.id === 2));
  equal("the same for a font, always", deleteEffect(usageOf(doc, "font"), 0, real.fonts.length).moved.length, real.fonts.length - 1);
});

group("closing the gaps", () => {
  // Picture 1 deleted: 2 and 3 would move down.
  const effect = compactEffect(usage, [{ from: 2, to: 1 }, { from: 3, to: 2 }], [1]);
  check("attributes that name a moving picture follow it", effect.followed.length > 0 && effect.followed.every((use) => use.to === use.id - 1));
  equal("attributes that still name the free id are stale", effect.stale.map((use) => `${use.page}.${use.component}.${use.attribute}`), usage.attributes.filter((use) => use.id === 1).map((use) => `${use.page}.${use.component}.${use.attribute}`));
  check("there are such attributes in the real project", effect.stale.length === 2, effect.stale.length);
  check("code that names 2 or 3 must be changed by hand", effect.code.length === usage.code.filter((use) => use.id === 2 || use.id === 3).length && effect.code.every((use) => use.to === use.id - 1));
  equal("code that names the free id is listed too", compactEffect({ attributes: [], code: [{ id: 1, where: "Program.s", line: 3, text: "pic 0,0,1" }] }, [], [1]).code.map((use) => use.to), [null]);
  equal("nothing free: nothing", compactEffect(usage, [], []), { followed: [], stale: [], code: [] });
});

group("picture numbers in the firmware", () => {
  equal(
    "one entry per command and number",
    firmwarePictureUses(firmware).map((use) => [use.id, use.command.format, `${use.command.at.file}:${use.command.at.line}`]),
    [[3, "r%d.picc=%d", "rack.cpp:8"], [2, "r%d.picc=%d", "rack.cpp:8"]]
  );
  equal("texts and other attributes are not picture numbers", firmwarePictureUses({ ...firmware, commands: firmware.commands.filter((c) => c.attribute !== "picc") }), []);
  equal("no sources: none", firmwarePictureUses({ available: false, pages: [], touches: [], commands: [] }), []);
  equal("no answer: none", firmwarePictureUses(null), []);
  equal(
    "a server that sends no values: none",
    firmwarePictureUses({ ...firmware, commands: firmware.commands.map(({ values: _values, ...command }) => command) }),
    []
  );
});

group("pictures the editor drew", () => {
  equal("a page's sheet", generatedName("_gen.main.sheet.lit.9f3a1c.png"), { page: "main", block: null, state: "lit" });
  equal("a block's own picture", generatedName("_gen.main.save.pressed.ab12.png"), { page: "main", block: "save", state: "pressed" });
  equal("a repeater's (%d is written N)", generatedName("_gen.setup.slotN.normal.0f.png"), { page: "setup", block: "slotN", state: "normal" });
  equal("another shape is still a generated picture", generatedName("_gen.toggle.ab12.png"), { page: null, block: null, state: null });
  equal("any other name is not", [generatedName("lit.png"), generatedName(undefined), generatedName("_free.png")], [null, null, null]);

  const pictures: Picture[] = [
    { id: 0, entry: "0.i", width: 480, height: 272, available: true },
    { id: 1, entry: "1.i", width: 1, height: 1, available: true, free: true, fileName: "_free.png" },
    { id: 2, entry: "2.i", width: 480, height: 272, available: true, fileName: "art.png" },
    { id: 3, entry: "3.i", width: 480, height: 272, available: true, fileName: "_gen.main.sheet.normal.aa.png" },
    { id: 4, entry: "4.i", width: 480, height: 272, available: true, fileName: "_gen.main.sheet.lit.bb.png" },
    { id: 5, entry: "5.i", width: 100, height: 44, available: true, fileName: "_gen.main.save.pressed.cc.png" },
    { id: 6, entry: "6.i", width: 100, height: 44, available: true, fileName: "_gen.main.gone.normal.dd.png" },
  ];
  equal("which are free, which generated", pictures.map((p) => [isFreePicture(p), isGeneratedPicture(p)]), [
    [false, false], [true, false], [false, false], [false, true], [false, true], [false, true], [false, true],
  ]);
  equal("labels: the file name, or the size", pictures.slice(0, 3).map(pictureLabel), ["480x272", "_free.png", "art.png"]);

  // Page main remembers its sheets, and its block `save` its own pressed picture.
  const main = real.pages.findIndex((p) => p.name === "main");
  const marked = setCode(doc, { kind: "event", page: main, component: 0, section: "codesload" }, [
    '//@page {"sheets":{"lit":4,"normal":3}}',
    '//@block save button {"art":"own","parts":{"touch":"save"},"pictures":{"normal":9,"pressed":5}}',
    '//@block edit button {"art":"wrap","parts":{"touch":"edit"},"pictures":{"normal":2,"pressed":6}}',
  ].join("\n"));
  const owners = generatedOwners(marked.pages as DisplayPage[], pictures);
  equal("only generated pictures have an owner", [...owners.keys()], [3, 4, 5, 6]);
  equal("the sheets", [owners.get(3), owners.get(4)].map((o) => [o!.remembered, o!.block, o!.state]), [[true, null, "normal"], [true, null, "lit"]]);
  check("in words", owners.get(4)!.words === "the lit sheet of page main: all of its blocks in their lit look", owners.get(4)!.words);
  equal("a block's own picture", [owners.get(5)!.remembered, owners.get(5)!.words], [true, "the pressed look of the block save on page main"]);
  // Picture 6 is named as generated, but only a wrapped block points at it: that block draws nothing.
  equal("one no block draws any more", [owners.get(6)!.remembered, owners.get(6)!.block], [false, "gone"]);
  equal("without markers nothing is remembered", [...generatedOwners(real.pages, pictures).values()].map((o) => o.remembered), [false, false, false, false]);
});

done("assets");
