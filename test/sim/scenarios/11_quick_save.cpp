// Quick Save: the live loops into the active Scene (FIRMWARE-INTERFACE
// "Quick Save", CONTRACT-LINKS 11.1.4, 11.2.1, 11.2.4).

#include "fixtures.h"

static std::string storedLoops(const LOOP_TOGGLE *loops) {
  std::string text;
  for (int i = 0; i < 9; i++) {
    text += loops[i] == SET ? '1' : loops[i] == UNSET ? '0' : loops[i] == TOGGLE ? 't' : '-';
  }
  return text;
}

static const uint32_t PRESET_0 = layout::PRESETS;
static const uint32_t PRESET_SIZE = sizeof(ControllerPreset);

SCENARIO("quick save: the live loops go into the Scene's Loops message") {
  Pedal p;
  p.storePreset(0, makePreset("SCENE", {cc(PRESS, 1, 20, 1), loopsMsg(PRESS, "110000000")}));
  p.boot();
  p.press(1);
  CHECK_EQ(p.display.attr("save.picc"), "2");
  CHECK_EQ(p.display.attr("blink.val"), "0");
  p.touch(MAIN_R2);
  p.touch(MAIN_R0);
  // Dirty: the loops that differ are orange, Save is lit, the Scene pulses.
  CHECK_EQ(p.display.attr("r2.pco"), "64325");
  CHECK_EQ(p.display.attr("r0.pco"), "64325");
  CHECK_EQ(p.display.attr("r1.pco"), "50580");
  CHECK_EQ(p.display.attr("save.picc"), "3");
  CHECK_EQ(p.display.attr("blink.val"), "1");
  p.mark();
  p.touch(MAIN_SAVE);
  // The preset and the pedal state, nothing else; nothing over MIDI.
  CHECK_EQ(p.framWrites(), "1000+154 21200+42");
  CHECK_EQ(p.din(), "");
  ControllerPreset stored = p.storedPreset(0);
  CHECK_EQ(storedLoops(stored.messages[1].loops), "011000000");
  CHECK_EQ(stored.messages[0].type, CC);
  CHECK_EQ(stored.messages[0].ccNumber, 20);
  CHECK_EQ(std::string(stored.presetName), "SCENE");
  CHECK_EQ(p.display.attr("r2.pco"), "50580");
  CHECK_EQ(p.display.attr("r0.pco"), "50580");
  CHECK_EQ(p.display.attr("save.picc"), "2");
  CHECK_EQ(p.display.attr("blink.val"), "0");
  // Clean: Save does nothing more.
  p.mark();
  p.touch(MAIN_SAVE);
  CHECK_EQ(p.framWrites(), "");
  // The Scene is what was saved, also after a power cycle.
  p.touch(MAIN_R5);
  p.press(1);
  CHECK_EQ(p.loops(), "011000000");
  p.powerCycle();
  p.press(1);
  CHECK_EQ(p.loops(), "011000000");
}

SCENARIO("quick save: a Loops message that kept loops asks before it becomes a full scene") {
  Pedal p;
  p.storePreset(0, makePreset("PART", {loopsMsg(PRESS, "1-t------")}));
  p.boot();
  p.press(1);
  p.touch(MAIN_R4);
  p.mark();
  p.touch(MAIN_SAVE);
  CHECK_EQ(p.display.page(), CONFIRM_PAGE);
  CHECK_EQ(p.display.text("askT"), "Save as a full scene?");
  CHECK_EQ(p.display.text("askD"), "B00 A will set all 9 loops on or off.");
  p.touch(CONFIRM_ASK_B0);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  CHECK_EQ(p.framWrites(), "");
  CHECK_EQ(p.display.attr("save.picc"), "3");
  p.touch(MAIN_SAVE);
  p.touch(CONFIRM_ASK_B1);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  CHECK_EQ(storedLoops(p.storedPreset(0).messages[0].loops), "101010000");
  CHECK_EQ(p.display.attr("save.picc"), "2");
}

SCENARIO("quick save: a Scene with a Rack message saves into its rack preset") {
  Pedal p;
  p.storeRackPreset(7, "CRUNCH", "110000000");
  p.storePreset(0, makePreset("SCENE", {rackMsg(PRESS, 7)}));
  p.boot();
  p.press(1);
  p.touch(MAIN_R8);
  p.mark();
  p.touch(MAIN_SAVE);
  // Nobody else uses it: no question. Rack preset 7 is at 50000 + 7 x 18.
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  CHECK_EQ(p.framWrites(), "50126+18 21200+42");
  CHECK_EQ(storedLoops(p.storedRackPreset(7).loops), "110000001");
  CHECK_EQ(std::string(p.storedRackPreset(7).presetName), "CRUNCH");
}

SCENARIO("quick save: the count of what else changes has presets, links and slots") {
  Pedal p;
  p.factory();
  p.storeRackPreset(7, "CRUNCH", "110000000");
  p.storePreset(0, makePreset("SCENE", {rackMsg(PRESS, 7)}));
  // Two more presets with a Rack message for it (on any action), one of
  // them linked to it as well; a preset that is only linked; two slots.
  p.storePreset(1, makePreset("B", {rackMsg(PRESS, 7, true)}));
  p.storePreset(100, makePreset("FAR", {rackMsg(RELEASE, 7)}));
  p.storeLink(100, LINK_RACK, 7);
  p.storePreset(50, makePreset("LINKED", {}));
  p.storeLink(50, LINK_RACK, 7);
  p.storeSlot(1, 2, LINK_RACK, 7);
  p.storeSlot(2, 7, LINK_RACK, 7, true);
  // These don't count: another rack preset, a loop with the same number.
  p.storePreset(2, makePreset("C", {rackMsg(PRESS, 8)}));
  p.storeLink(3, LINK_LOOP, 7);
  p.storeSlot(0, 0, LINK_PRESET, 7);
  p.boot();
  p.press(1);
  p.touch(MAIN_R8);
  p.mark();
  p.touch(MAIN_SAVE);
  CHECK_EQ(p.display.page(), CONFIRM_PAGE);
  CHECK_EQ(p.display.text("askT"), "Save rack preset 007?");
  CHECK_EQ(p.display.text("askD"), "Also changes 5 presets");
  CHECK_EQ(p.framWrites(), "");
  p.touch(CONFIRM_ASK_B1);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  CHECK_EQ(storedLoops(p.storedRackPreset(7).loops), "110000001");
}

SCENARIO("quick save: a Scene without loops gets a Loops message in its first free slot") {
  Pedal p;
  p.storePreset(0, makePreset("SCENE", {cc(PRESS, 1, 20, 1), tapMsg(1, 64),
                                        cc(NONE_ACTION, 1, 21, 1)}));
  p.boot();
  p.press(1);
  p.touch(MAIN_R3);
  p.mark();
  p.touch(MAIN_SAVE);
  ControllerPreset stored = p.storedPreset(0);
  // Slot 2 holds a message that is off, slot 1 the Tap message: slot 3.
  CHECK_EQ(stored.messages[3].type, TCCC);
  CHECK_EQ(stored.messages[3].action, PRESS);
  CHECK_EQ(storedLoops(stored.messages[3].loops), "000100000");
  CHECK_EQ(stored.messages[1].action, TAP);
  CHECK_EQ(stored.messages[2].type, CC);
  p.touch(MAIN_R0);
  p.press(1);
  CHECK_EQ(p.loops(), "000100000");
}

SCENARIO("quick save: with all 8 messages in use it says so, and saves nothing") {
  Pedal p;
  p.storePreset(0, makePreset("FULL", {cc(PRESS, 1, 20, 1), cc(PRESS, 1, 21, 1),
                                       cc(PRESS, 1, 22, 1), cc(PRESS, 1, 23, 1),
                                       cc(PRESS, 1, 24, 1), cc(PRESS, 1, 25, 1),
                                       cc(PRESS, 1, 26, 1), cc(PRESS, 1, 27, 1)}));
  p.boot();
  p.press(1);
  p.touch(MAIN_R3);
  p.mark();
  p.touch(MAIN_SAVE);
  CHECK_EQ(p.display.page(), CONFIRM_PAGE);
  CHECK_EQ(p.display.text("askT"), "No free message on B00 A");
  CHECK(!p.display.visible("askB1"));
  p.touch(CONFIRM_ASK_B1); // where Yes was
  CHECK_EQ(p.display.page(), CONFIRM_PAGE);
  p.touch(CONFIRM_ASK_B0);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  CHECK_EQ(p.framWrites(), "");
}

SCENARIO("quick save: the loops of an On/Off preset that is on are not baked in") {
  Pedal p;
  p.factory();
  p.storePreset(0, makePreset("SCENE", {loopsMsg(PRESS, "110000000")}));
  p.storePreset(1, makePreset("BOOST", {loopsMsg(PRESS, "-0--1----")}), true);
  p.boot();
  p.press(1);
  p.press(2); // L2 off, L5 on: the overlay's
  p.touch(MAIN_R2);
  CHECK_EQ(p.loops(), "101010000");
  // Only L3 is the Scene's to save.
  CHECK_EQ(p.display.attr("r2.pco"), "64325");
  CHECK_EQ(p.display.attr("r1.pco"), "50580");
  CHECK_EQ(p.display.attr("r4.pco"), "50580");
  // The Scene stays the target and pulses, though the overlay came after it.
  CHECK_EQ(p.display.attr("blink.val"), "1");
  p.touch(MAIN_SAVE);
  CHECK_EQ(storedLoops(p.storedPreset(0).messages[0].loops), "111000000");
  CHECK_EQ(p.display.attr("save.picc"), "2");
  // The overlay is still on, and puts its loops back when it turns off.
  CHECK_EQ(p.display.attr("loop1.picc"), "3");
  p.press(2);
  CHECK_EQ(p.loops(), "111000000");
  CHECK_EQ(p.display.attr("save.picc"), "2");
}

SCENARIO("quick save: no target while the active preset is in another bank") {
  Pedal p;
  p.storePreset(0, makePreset("SCENE", {loopsMsg(PRESS, "110000000")}));
  p.boot();
  p.press(1);
  p.touch(MAIN_R2);
  p.touch(MAIN_BANK_UP);
  CHECK_EQ(p.state().bank, 1);
  CHECK_EQ(p.display.attr("save.picc"), "2");
  CHECK_EQ(p.display.attr("blink.val"), "0");
  // The bank is drawn quiet: what sounds is not among these tiles.
  CHECK_EQ(p.display.attr("pInf0.pco"), "42161");
  CHECK_EQ(p.display.attr("pInf1.pco"), "42161");
  p.mark();
  p.touch(MAIN_SAVE);
  CHECK_EQ(p.framWrites(), "");
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  p.touch(MAIN_BANK_DOWN);
  CHECK_EQ(p.display.attr("save.picc"), "3");
  CHECK_EQ(p.display.attr("pInf0.pco"), "63322");
  CHECK_EQ(p.display.attr("pInf1.pco"), "64325");
}

SCENARIO("quick save: on perfLoops dirty loops are orange and Save works") {
  Pedal p;
  p.storePreset(0, makePreset("PART", {loopsMsg(PRESS, "11-------")}));
  p.boot();
  p.press(1);
  enterLoopsMode(p);
  CHECK_EQ(p.display.attr("save.picc"), std::to_string(PIC_GEN_PERF_LOOPS_SHEET_NORMAL));
  p.press(3);
  p.press(8, 700); // S2
  CHECK_EQ(p.display.attr("fs2.pco"), "64325");
  CHECK_EQ(p.display.attr("fs7s2.pco"), "64325");
  CHECK_EQ(p.display.attr("fs0.pco"), "50580");
  CHECK_EQ(p.display.attr("save.picc"), std::to_string(PIC_GEN_PERF_LOOPS_SHEET_LIT));
  p.touch(PERF_LOOPS_SAVE);
  CHECK_EQ(p.display.page(), CONFIRM_PAGE);
  p.touch(CONFIRM_ASK_B1);
  // Back on the page Save was touched on.
  CHECK_EQ(p.display.page(), PERF_LOOPS_PAGE);
  CHECK_EQ(p.state().footswitchMode, LOOPS_MODE);
  CHECK_EQ(storedLoops(p.storedPreset(0).messages[0].loops), "111000001");
  CHECK_EQ(p.display.attr("fs2.pco"), "50580");
  CHECK_EQ(p.display.attr("save.picc"), std::to_string(PIC_GEN_PERF_LOOPS_SHEET_NORMAL));
}

// The question of Quick Save for the Scene on switch 1, and its answer No.
static std::string askedCount(Pedal &p) {
  p.touch(MAIN_SAVE);
  if (p.display.page() != CONFIRM_PAGE) {
    return "not asked";
  }
  std::string detail = p.display.text("askD");
  p.touch(CONFIRM_ASK_B0);
  return detail;
}

SCENARIO("quick save: the count follows every write of a preset, a link or a view") {
  Pedal p;
  p.factory();
  p.storeRackPreset(7, "CRUNCH", "110000000");
  p.storePreset(0, makePreset("SCENE", {rackMsg(PRESS, 7)}));
  p.storePreset(1, makePreset("B", {rackMsg(PRESS, 7)}));
  p.storePreset(90, makePreset("FAR", {cc(PRESS, 1, 20, 1), rackMsg(LONG_PRESS, 7)}));
  p.boot();
  p.press(1);
  p.touch(MAIN_R8);
  p.mark();
  CHECK_EQ(askedCount(p), "Also changes 2 presets");
  // Counting never keeps the loop waiting.
  CHECK_BETWEEN(p.longestLoopMs, 0, 15);
  // The editor writes a preset that uses it too, then one that no longer
  // does. (The pedal follows the editor's bank: back to bank 0.)
  ControllerState state;
  state.index = 40;
  state.preset = makePreset("NEW", {rackMsg(RELEASE, 7, true)});
  std::vector<uint8_t> bytes((const uint8_t *)&state, (const uint8_t *)&state + sizeof(state));
  p.sysex(SEND_CONTROLLER_PRESET_STATE, bytes);
  p.sysex(REQUEST_CONTROLLER_PRESET_STATE, {0});
  CHECK_EQ(askedCount(p), "Also changes 3 presets");
  state.index = 90;
  state.preset = makePreset("FAR", {rackMsg(PRESS, 8)});
  bytes.assign((const uint8_t *)&state, (const uint8_t *)&state + sizeof(state));
  p.sysex(SEND_CONTROLLER_PRESET_STATE, bytes);
  p.sysex(REQUEST_CONTROLLER_PRESET_STATE, {0});
  CHECK_EQ(askedCount(p), "Also changes 2 presets");
  // A link and a slot from the editor.
  state.index = 41;
  state.preset = makePreset("LINKED", {});
  bytes.assign((const uint8_t *)&state, (const uint8_t *)&state + sizeof(state));
  bytes.insert(bytes.end(), {0, LINK_RACK, 7});
  p.sysex(SEND_CONTROLLER_PRESET_STATE, bytes);
  p.sysex(REQUEST_CONTROLLER_PRESET_STATE, {0});
  p.sysex(SEND_VIEW_STATE, {2, LINK_RACK, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
  CHECK_EQ(askedCount(p), "Also changes 4 presets");
  // The preset page: B loses its Rack message.
  p.open(MENU_PAGE);
  p.open(PRESETS_PAGE);
  p.touch(PRESETS_PRE1);
  p.open(PRESET_PAGE);
  p.touch(PRESET_MSG0);
  p.open(MESSAGE_PAGE);
  p.touch(MESSAGE_MTYPE_S1);
  p.open(PRESET_PAGE);
  p.touch(PRESET_SAVE);
  // The library: B pasted over H brings nothing, SCENE pasted over H does.
  p.open(PRESETS_PAGE);
  p.touch(PRESETS_PRE0);
  p.touch(PRESETS_COPY);
  p.touch(PRESETS_PRE7);
  p.touch(PRESETS_PASTE);
  p.touch(CONFIRM_ASK_B1);
  p.home();
  CHECK_EQ(askedCount(p), "Also changes 4 presets");
  // The same after a power cycle: the count is built again from the FRAM.
  // (S2 is still on, and still differs from the Scene.)
  p.powerCycle();
  p.mark();
  CHECK_EQ(askedCount(p), "Also changes 4 presets");
  CHECK_BETWEEN(p.longestLoopMs, 0, 15);
  // Quick Save itself, with Yes: the Scene keeps its Rack message.
  p.touch(MAIN_SAVE);
  p.touch(CONFIRM_ASK_B1);
  CHECK_EQ(p.storedRackPreset(7).loops[8], SET);
  // After a factory reset nobody uses anything.
  p.sysex(RESET);
  p.run(500);
  state.index = 0;
  state.preset = makePreset("SCENE", {rackMsg(PRESS, 7)});
  bytes.assign((const uint8_t *)&state, (const uint8_t *)&state + sizeof(state));
  p.sysex(SEND_CONTROLLER_PRESET_STATE, bytes);
  p.press(1);
  p.touch(MAIN_R0);
  CHECK_EQ(askedCount(p), "not asked");
}
