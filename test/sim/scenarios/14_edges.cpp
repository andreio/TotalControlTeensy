// Corners: things that cross (double tap in the bottom row, a Delay inside
// a Preset message), the longest names, the pass-throughs.

#include "fixtures.h"
#include <cstring>

static void step(Pedal &p, uint8_t id) {
  p.touchDown(id);
  p.touchUp(id);
}

SCENARIO("edges: Double Tap on a switch of the bottom row, with its wait for a neighbour") {
  Pedal p;
  p.storePreset(5, makePreset("TAPS", {cc(PRESS, 1, 20, 1), cc(DOUBLE_TAP, 1, 22, 3)}));
  p.boot();
  // Two quick taps.
  p.press(6, 60);
  p.press(6, 60);
  p.run(500);
  CHECK_EQ(p.din(), "B0 16 03");
  // The second press 280 ms after the first: in time, though it waits 50 ms
  // more for a neighbour before it counts.
  p.mark();
  p.down(6);
  p.run(100);
  p.up(6);
  p.run(180);
  p.down(6);
  p.run(200);
  p.up(6);
  p.run(500);
  CHECK_EQ(p.din(), "B0 16 03");
  // One press alone: after both waits.
  p.mark();
  double start = p.ms();
  p.press(6, 100);
  p.run(500);
  CHECK_EQ(p.din(), "B0 14 01");
  CHECK_BETWEEN(firstDinAfter(p, start), 10 + 50 + 300 - 1, 10 + 50 + 300 + 2);
}

SCENARIO("edges: Double Tap on an On/Off preset leaves it as it is") {
  Pedal p;
  p.factory();
  p.storePreset(0, makePreset("BOOST", {cc(PRESS, 1, 20, 127), cc(SECOND_PRESS, 1, 20, 0),
                                        cc(DOUBLE_TAP, 1, 22, 3)}),
                true);
  p.boot();
  p.press(1);
  p.run(400);
  CHECK_EQ(p.din(), "B0 14 7F");
  p.mark();
  p.press(1);
  p.press(1);
  p.run(400);
  CHECK_EQ(p.din(), "B0 16 03");
  CHECK_EQ(p.display.attr("loop0.picc"), "3");
  p.mark();
  p.press(1);
  p.run(400);
  CHECK_EQ(p.din(), "B0 14 00");
}

SCENARIO("edges: a Delay inside the target of a Preset message holds the caller too") {
  Pedal p;
  p.storePreset(0, makePreset("CALLER", {cc(PRESS, 1, 20, 1), presetMsg(PRESS, 1),
                                         cc(PRESS, 1, 21, 2), loopsMsg(PRESS, "1--------")}));
  p.storePreset(1, makePreset("TARGET", {cc(PRESS, 1, 30, 1), delayMsg(PRESS, 10),
                                         cc(PRESS, 1, 31, 2), loopsMsg(PRESS, "010000000")}));
  p.boot();
  p.down(1);
  p.run(100);
  CHECK_EQ(p.din(), "B0 14 01, B0 1E 01");
  p.run(100);
  // In order, and one CC pair for the rack at the very end.
  CHECK_EQ(p.din(), "B0 14 01, B0 1E 01, B0 1F 02, B0 15 02, " + rackPair("110000000"));
  CHECK_EQ(p.state().activePreset, 1);
  p.up(1);
  p.run(50);
}

SCENARIO("edges: Engage leaves a linked preset alone while its target is on") {
  Pedal p;
  p.factory();
  p.storePreset(0, makePreset("ENGAGE", {presetMsg(PRESS, 1)}));
  p.storePreset(1, makePreset("DRIVE", {cc(PRESS, 1, 20, 127), cc(SECOND_PRESS, 1, 20, 0)}));
  p.storeLink(1, LINK_LOOP, 2);
  p.boot();
  p.press(1);
  CHECK_EQ(p.loops(), "001000000");
  CHECK_EQ(p.din(), "B0 14 7F, " + rackPair("001000000"));
  p.press(1);
  p.press(1);
  CHECK_EQ(p.loops(), "001000000");
  CHECK_EQ(p.din(), "B0 14 7F, " + rackPair("001000000"));
  // The caller is a utility preset, the target a link: nothing is active.
  CHECK_EQ(p.state().hasActivePreset, 0);
}

SCENARIO("edges: more MIDI than the port buffers goes out whole, and in order") {
  Pedal p;
  p.storePreset(0, makePreset("MANY", {pc(PRESS, 1, 1, true), pc(PRESS, 1, 2, true),
                                       pc(PRESS, 1, 3, true), pc(PRESS, 1, 4, true),
                                       pc(PRESS, 1, 5, true), pc(PRESS, 1, 6, true),
                                       pc(PRESS, 1, 7, true), pc(PRESS, 1, 8, true)}));
  p.boot();
  p.press(1, 200);
  std::vector<MidiOut> sent = p.dinMessages();
  CHECK_EQ(sent.size(), 128);
  CHECK_EQ(sent[0].bytes, "C0 01");
  CHECK_EQ(sent[127].bytes, "CF 08");
  // 256 bytes at 31250 baud take 82 ms to leave; they wait in the port's
  // buffer, not in loop().
  CHECK_EQ(sim::din.blockedMicros, 0);
  CHECK_BETWEEN(p.longestLoopMs, 0, 5);
}

SCENARIO("edges: the most MIDI one press can send fits the port's buffer") {
  Pedal p;
  const Message leave = [] {
    Message m = pc(ON_LEAVE, 1, 9, true);
    return m;
  }();
  const Message all = pc(PRESS, 1, 1, true);
  // The scene that is left: 8 On Leave messages on all channels. The one
  // pressed: a Delay, 6 on all channels, and a Preset message whose target
  // has 8 more. Pressed again while its Delay runs, what waited goes first.
  p.storePreset(0, makePreset("LEFT", {leave, leave, leave, leave, leave, leave,
                                       leave, leave}));
  p.storePreset(1, makePreset("PRESSED", {delayMsg(PRESS, 100), all, all, all, all,
                                          all, all, presetMsg(PRESS, 2)}));
  p.storePreset(2, makePreset("TARGET", {all, all, all, all, all, all, all,
                                         loopsMsg(PRESS, "111111111")}));
  p.boot();
  p.press(2);
  p.run(1200);
  p.press(1);
  p.mark();
  p.down(2);
  p.run(150); // its Delay runs
  p.up(2);
  p.run(60);
  p.down(1); // LEFT again: what waited (13 x 16 PCs), then its own
  p.run(90);
  p.down(2); // 8 On Leave, then PRESSED up to its Delay
  p.run(1500);
  p.up(1);
  p.up(2);
  p.run(100);
  CHECK(p.dinMessages().size() > 16 * (13 + 8 + 13));
  CHECK_EQ(sim::din.blockedMicros, 0);
  CHECK_BETWEEN(p.longestLoopMs, 0, 8);
  CHECK(sim::din.maxBacklog > 64);
}

// The longest names, with the characters that need care on the display.
static void storeHardNames(Pedal &p, const char *name) {
  for (uint8_t i = 0; i < 16; i++) {
    p.storePreset(i, makePreset(name, {cc(PRESS, 1, 20, 1), rackMsg(RELEASE, 1),
                                       presetMsg(LONG_PRESS, 9)},
                                name),
                  i % 2);
    p.storeRackPreset(i, name, "101010101");
  }
  for (uint8_t i = 0; i < 9; i++) {
    p.storeLoopName(i, name);
  }
  p.storeBankName(0, name);
  p.storeBankName(1, name);
  memcpy(p.fram() + layout::RACK_BANK_NAMES, name, strlen(name) + 1);
  p.storeLink(2, LINK_LOOP, 8);
  p.storeLink(3, LINK_RACK, 1);
  // View 2 is the user view of the flow: the walk goes through it.
  storeFlow(p, {PRESETS_MODE, VIEW_2_MODE});
  p.storeSlot(1, 0, LINK_PRESET, 9);
  p.storeSlot(1, 1, LINK_RACK, 1);
  p.storeSlot(1, 2, LINK_LOOP, 8);
  p.storeSlot(1, 3, LINK_BANK_PRESET, 7);
  p.storeSlot(1, 4, LINK_FUNCTION, FUNCTION_SAVE);
  p.storeSlot(1, 5, LINK_FUNCTION, FUNCTION_NEXT_VIEW);
}

// Every page that shows a name, with these names. The display model fails
// the scenario for a text it can't read or that doesn't fit its field; the
// sanitizer for a text that doesn't fit its buffer.
static void walkPages(Pedal &p) {
  p.press(1);
  p.press(2);
  p.touch(MAIN_R0);
  p.touch(MAIN_SAVE); // a new Loops message, or a question
  if (p.display.page() == CONFIRM_PAGE) {
    p.touch(CONFIRM_ASK_B0);
  }
  enterLoopsMode(p);
  p.open(PERF_RACK_PAGE);
  p.press(2);
  p.open(PERF_USER_PAGE);
  for (int sw = 1; sw <= 6; sw++) {
    p.press(sw, sw == 5 ? 700 : 30);
    if (p.display.page() == CONFIRM_PAGE) {
      p.touch(CONFIRM_ASK_B0);
    }
  }
  p.open(PERF_USER_PAGE);
  p.touch(PERF_USER_EDIT);
  for (uint8_t slot = 0; slot < 6; slot++) {
    p.touch(PERF_USER_FS0 + slot);
    CHECK_EQ(p.display.page(), ASSIGN_PAGE);
    step(p, ASSIGN_TGT_P);
    step(p, ASSIGN_TGT_M);
    if (p.display.visible("pickBtn")) {
      p.touch(ASSIGN_PICK_BTN);
      CHECK_EQ(p.display.page(), PICK_PAGE);
      step(p, PICK_BANK_P);
      step(p, PICK_BANK_M);
      p.touch(PICK_BACK);
      p.open(ASSIGN_PAGE);
    }
    p.touch(ASSIGN_BACK);
  }
  toPresets(p);
  // The editors.
  p.open(MENU_PAGE);
  p.open(PRESETS_PAGE);
  p.touch(PRESETS_PRE1);
  p.touch(PRESETS_COPY);
  p.touch(PRESETS_PRE2);
  p.touch(PRESETS_PASTE);
  CHECK_EQ(p.display.page(), CONFIRM_PAGE);
  p.touch(CONFIRM_ASK_B0);
  p.open(PRESET_PAGE);
  p.touch(PRESET_LINK);
  p.touch(ASSIGN_K_S1);
  for (int i = 0; i < 9; i++) {
    step(p, ASSIGN_TGT_P);
  }
  p.touch(ASSIGN_K_S2);
  step(p, ASSIGN_TGT_P);
  p.touch(ASSIGN_BACK);
  for (uint8_t message = 1; message <= 2; message++) {
    p.touch(PRESET_MSG0 + message);
    p.open(MESSAGE_PAGE);
    p.touch(MESSAGE_LOOPS_BTN); // PICK
    CHECK_EQ(p.display.page(), PICK_PAGE);
    p.touch(PICK_P3);
    CHECK_EQ(p.display.page(), MESSAGE_PAGE);
    p.touch(MESSAGE_CLEAR);
    p.touch(CONFIRM_ASK_B0);
    p.open(PRESET_PAGE);
  }
  p.touch(PRESET_REVERT);
  p.touch(CONFIRM_ASK_B0);
  p.open(MENU_PAGE); // unsaved edits
  CHECK_EQ(p.display.page(), CONFIRM_PAGE);
  p.touch(CONFIRM_ASK_B1);
  p.open(RACK_PAGE);
  p.open(LOOPS_PAGE);
  p.touch(LOOPS_LS0);
  p.open(RACK_PAGE);
  step(p, RACK_RP_P);
  CHECK_EQ(p.display.page(), CONFIRM_PAGE);
  p.touch(CONFIRM_ASK_B1);
  p.touch(RACK_RP_REVERT);
  p.open(LOOP_NAMES_PAGE);
  p.home();
  p.sysex(REQUEST_CONTROLLER_PRESET_STATE, {2});
  p.sysex(REQUEST_RACK_LOOP_NAMES);
}

SCENARIO("edges: names of 8 quotes on every page") {
  Pedal p;
  p.factory();
  storeHardNames(p, "\"\"\"\"\"\"\"\"");
  p.boot();
  CHECK_EQ(p.display.text("loop0"), "\"\"\"\"\"\"\"\"");
  walkPages(p);
}

SCENARIO("edges: names of 8 backslashes on every page") {
  Pedal p;
  p.factory();
  storeHardNames(p, "\\\\\\\\\\\\\\\\");
  p.boot();
  CHECK_EQ(p.display.text("loop0"), "\\\\\\\\\\\\\\\\");
  walkPages(p);
}

SCENARIO("edges: names of 8 wide capitals on every page") {
  Pedal p;
  p.factory();
  storeHardNames(p, "WWWWWWWW");
  p.boot();
  walkPages(p);
  CHECK_EQ(p.display.text("loop0"), "WWWWWWWW");
}

SCENARIO("edges: a name with characters the display has no font for shows as ?") {
  Pedal p;
  p.storePreset(0, makePreset("CAF\xe9 \x01\x7f", {}));
  p.boot();
  CHECK_EQ(p.display.text("loop0"), "CAF? ??");
}

SCENARIO("edges: copy and paste in the library take the options and the link along") {
  Pedal p;
  p.factory();
  p.storePreset(1, makePreset("SOURCE", {cc(PRESS, 1, 20, 1)}, "ON"), true);
  p.storeLink(1, LINK_RACK, 9);
  p.storePreset(18, makePreset("TARGET", {}));
  p.boot();
  p.open(MENU_PAGE);
  p.open(PRESETS_PAGE);
  p.touch(PRESETS_PRE1);
  p.touch(PRESETS_COPY);
  step(p, PRESETS_BANK_P);
  step(p, PRESETS_BANK_P);
  CHECK_EQ(p.display.text("pre2"), "TARGET");
  p.touch(PRESETS_PRE2);
  p.touch(PRESETS_PASTE);
  CHECK_EQ(p.display.text("askT"), "Paste over B02 C?");
  CHECK_EQ(p.display.text("askD"), "It becomes a copy of SOURCE.");
  p.touch(CONFIRM_ASK_B1);
  CHECK_EQ(p.display.page(), PRESETS_PAGE);
  CHECK_EQ(p.display.text("pre2"), "SOURCE");
  CHECK_EQ(std::string(p.storedPreset(18).presetName), "SOURCE");
  CHECK_EQ(p.storedPreset(18).messages[0].ccNumber, 20);
  CHECK_EQ(p.fram()[layout::OPTIONS + 18], 1);
  CHECK_EQ(p.fram()[layout::LINKS + 36], LINK_RACK);
  CHECK_EQ(p.fram()[layout::LINKS + 37], 9);
  // The bank name is the bank's, set on this page.
  p.keyboard(PRESETS_BANK_NAME, "SET TWO");
  CHECK_EQ(std::string((const char *)p.fram() + layout::BANK_NAMES + 18), "SET TWO");
}

SCENARIO("edges: a factory reset over SysEx redraws main") {
  Pedal p;
  storeEightScenes(p);
  p.boot();
  p.press(1);
  p.display.touch(MAIN_P_INF2, true);
  p.run(400);
  p.display.touch(MAIN_P_INF2, true);
  p.run(100);
  CHECK_EQ(p.display.text("pInf2"), "150");
  p.sysex(RESET);
  p.run(500);
  CHECK_EQ(p.display.text("loop0"), "P0");
  CHECK_EQ(p.display.text("loop7"), "P7");
  CHECK_EQ(p.display.text("pInf1"), "B0");
  CHECK_EQ(p.display.attr("loop0.picc"), "2");
  CHECK_EQ(p.state().hasActivePreset, 0);
  // The tempo is a setting: it is 120 again, as after the next power-on.
  CHECK_EQ(p.settings().beatMs, 500);
  CHECK_EQ(p.display.text("pInf2"), "120");
}

SCENARIO("edges: the display pass-through relays both ways, then the pedal takes the display back") {
  Pedal p;
  storeEightScenes(p);
  p.boot();
  enterLoopsMode(p);
  size_t errors = p.display.errors.size();
  // The host talks to the display through the second USB serial port.
  for (char value : std::string("get dim\xff\xff\xff")) {
    sim::host.rx.push_back((uint8_t)value);
  }
  p.run(50);
  CHECK_EQ(p.display.commands.back().text, "get dim");
  p.display.errors.resize(errors); // the model doesn't know `get`
  p.display.send({0x71, 0x64, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff});
  p.run(50);
  std::vector<uint8_t> toHost;
  for (const sim::TxByte &byte : sim::host.tx) {
    toHost.push_back(byte.value);
  }
  CHECK_EQ(hex(toHost), "71 64 00 00 00 FF FF FF");
  // Meanwhile the pedal leaves the display, and its switches, alone.
  p.mark();
  p.press(1);
  CHECK_EQ(p.loops(), "000000000");
  CHECK_EQ(p.display.log(), "");
  // 15 seconds without a byte from the host: the page of the view again.
  p.run(15500);
  CHECK_EQ(p.display.page(), PERF_LOOPS_PAGE);
  CHECK(p.display.sent("page 13"));
  p.press(1);
  CHECK_EQ(p.loops(), "100000000");
}

SCENARIO("edges: a rack update goes through to the rack and the loops come back") {
  Pedal p;
  p.boot();
  p.touch(MAIN_R0);
  enterRackMode(p);
  p.mark();
  // avrdude on the pass-through port: 57600 baud, and a sync request first.
  sim::host.baud = 57600;
  sim::host.rx.push_back(0x30);
  sim::host.rx.push_back(0x20);
  p.run(300);
  // The rack is told to restart into its bootloader, then the bytes pass.
  CHECK_EQ(p.din(), "BE 09 55, 30, 20");
  CHECK_EQ(sim::din.baud, 57600);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  CHECK_EQ(p.display.text("pInf1"), "UPDATING");
  sim::din.rx.push_back(0x14);
  sim::din.rx.push_back(0x10);
  p.run(50);
  CHECK_EQ(sim::host.tx.size(), 2);
  // 3 seconds after the host's last byte: MIDI again, the rack gets its
  // loops, the display its page.
  p.mark();
  p.run(3200);
  CHECK_EQ(sim::din.baud, 31250);
  CHECK_EQ(p.din(), rackPair("100000000"));
  CHECK_EQ(p.display.page(), PERF_RACK_PAGE);
  CHECK_EQ(p.state().footswitchMode, RACK_MODE);
}

SCENARIO("edges: the rack editor asks before unsaved edits are left for a view page") {
  Pedal p;
  p.boot();
  enterRackMode(p);
  p.open(MENU_PAGE);
  p.open(RACK_PAGE);
  p.keyboard(RACK_RP_NAME, "NEW");
  p.home();
  CHECK_EQ(p.display.page(), CONFIRM_PAGE);
  CHECK_EQ(p.display.text("askD"), "RACK 000 has unsaved changes.");
  p.touch(CONFIRM_ASK_B1);
  CHECK_EQ(std::string(p.storedRackPreset(0).presetName), "NEW");
  CHECK_EQ(p.display.page(), PERF_RACK_PAGE);
  // The rack page shows the new name at once.
  CHECK_EQ(p.display.text("fs0"), "NEW");
}

SCENARIO("edges: Home from pick ends the view's Edit") {
  Pedal p;
  p.boot();
  enterViews(p);
  p.touch(PERF_USER_EDIT);
  p.touch(PERF_USER_FS0);
  p.touch(ASSIGN_K_S2);
  p.touch(ASSIGN_PICK_BTN);
  CHECK_EQ(p.display.page(), PICK_PAGE);
  p.home(); // the display's own Home: the view's page
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
  CHECK_EQ(p.display.attr("edit.picc"), std::to_string(PIC_GEN_PERF_USER_SHEET_NORMAL));
  p.touch(PERF_USER_FS4);
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
  CHECK_EQ(p.loops(), "100000000");
}
