// User views: page perfUser, the slot types, the functions (CONTRACT-LINKS
// 2.2, 3.3, 10.1, 10.3, 11.2.3, 12.2).

#include "fixtures.h"

static std::string pic(int number) { return std::to_string(number); }

SCENARIO("views: the default View 1 is presets 1-4 of the bank over loops L1-L4") {
  Pedal p;
  storeEightScenes(p);
  storeEightScenes(p, 1);
  p.storeBankName(0, "SONG");
  p.boot();
  enterViews(p);
  CHECK_EQ(p.state().footswitchMode, VIEW_1_MODE);
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
  CHECK_EQ(p.display.text("fs0"), "A");
  CHECK_EQ(p.display.text("fs3"), "D");
  CHECK_EQ(p.display.attr("fs0.picc"), pic(PIC_GEN_PERF_USER_SHEET_NORMAL));
  CHECK_EQ(p.display.text("fs4"), "L1");
  CHECK_EQ(p.display.attr("fs4.picc"), pic(PIC_VIEW_LOOP));
  CHECK_EQ(p.display.text("bankT"), "00 SONG");
  CHECK_EQ(p.display.text("loopsT"), "-");
  // A preset of the bank, and a loop.
  p.mark();
  p.press(2);
  CHECK_EQ(p.din(), sceneCc(2));
  CHECK_EQ(p.state().activePreset, 1);
  CHECK_EQ(p.display.attr("fs1.picc"), pic(PIC_GEN_PERF_USER_SHEET_LIT));
  p.mark();
  p.press(6);
  CHECK_EQ(p.loops(), "010000000");
  CHECK_EQ(p.din(), rackPair("010000000"));
  CHECK_EQ(p.display.attr("fs5.picc"), pic(PIC_VIEW_LOOP_LIT));
  CHECK_EQ(p.display.text("loopsT"), "2");
  // The bank presets follow the bank: 6+7 is bank up here too.
  p.pressPair(2, 3);
  CHECK_EQ(p.state().bank, 1);
  CHECK_EQ(p.display.text("bankT"), "01 ");
  // The active preset is in the bank that was left: the bank is drawn quiet.
  CHECK_EQ(p.display.attr("bankT.pco"), "42161");
  p.mark();
  p.press(2);
  CHECK_EQ(p.din(), sceneCc(2) + ", " + rackPair("000000000"));
  CHECK_EQ(p.state().activePreset, 9);
  CHECK_EQ(p.display.attr("bankT.pco"), "64325");
}

static void storeMixedView(Pedal &p) {
  p.storeRackPreset(5, "CRUNCH", "110000000");
  storeEightScenes(p, 5);
  // View 2: a rack preset, a fixed preset of bank 5, nothing, a momentary
  // loop; then the functions bank down, bank up, swap, tap.
  p.storeSlot(1, 0, LINK_RACK, 5);
  p.storeSlot(1, 1, LINK_PRESET, 5 * 8 + 2);
  p.storeSlot(1, 2, LINK_NONE, 0);
  p.storeSlot(1, 3, LINK_LOOP, 8, true);
  p.storeSlot(1, 4, LINK_FUNCTION, FUNCTION_BANK_DOWN);
  p.storeSlot(1, 5, LINK_FUNCTION, FUNCTION_BANK_UP);
  p.storeSlot(1, 6, LINK_FUNCTION, FUNCTION_NEXT_VIEW);
  p.storeSlot(1, 7, LINK_FUNCTION, FUNCTION_TAP);
}

static void enterView2(Pedal &p) {
  enterViews(p);
}

SCENARIO("views: every slot type shows its target on its tile") {
  Pedal p;
  p.factory();
  storeMixedView(p);
  storeFlow(p, {PRESETS_MODE, VIEW_2_MODE});
  p.boot();
  enterView2(p);
  CHECK_EQ(p.state().footswitchMode, VIEW_2_MODE);
  CHECK_EQ(p.display.text("fs0"), "CRUNCH");
  CHECK_EQ(p.display.attr("fs0.picc"), pic(PIC_VIEW_RACK));
  CHECK_EQ(p.display.text("fs1"), "C");
  CHECK_EQ(p.display.attr("fs1.picc"), pic(PIC_GEN_PERF_USER_SHEET_NORMAL));
  CHECK_EQ(p.display.text("fs2"), "");
  CHECK_EQ(p.display.attr("fs2.picc"), pic(PIC_GEN_PERF_USER_SHEET_NORMAL));
  CHECK_EQ(p.display.text("fs3"), "S2");
  CHECK_EQ(p.display.attr("fs3.picc"), pic(PIC_VIEW_LOOP));
  CHECK_EQ(p.display.text("fs4"), "BANK -");
  CHECK_EQ(p.display.text("fs5"), "BANK +");
  // Next view: the tile names the view it goes to.
  CHECK_EQ(p.display.text("fs6"), "PRESETS");
  CHECK_EQ(p.display.text("fs7"), "TAP 120");
  CHECK_EQ(p.display.attr("fs7.picc"), pic(PIC_GEN_PERF_USER_SHEET_NORMAL));
}

SCENARIO("views: a rack slot, a fixed preset, an empty slot, a momentary loop") {
  Pedal p;
  p.factory();
  storeMixedView(p);
  storeFlow(p, {PRESETS_MODE, VIEW_2_MODE});
  p.boot();
  enterView2(p);
  p.mark();
  p.press(1);
  CHECK_EQ(p.loops(), "110000000");
  CHECK_EQ(p.state().rackToggle, 6);
  CHECK_EQ(p.din(), rackPair("110000000"));
  CHECK_EQ(p.display.attr("fs0.picc"), pic(PIC_VIEW_RACK_LIT));
  // The preset of bank 5, while bank 0 is shown. It is a Scene without loop
  // messages: the loops go off, and the rack toggle with them.
  p.mark();
  p.press(2);
  CHECK_EQ(p.din(), sceneCc(3) + ", " + rackPair("000000000"));
  CHECK_EQ(p.state().activePreset, 42);
  CHECK_EQ(p.state().bank, 0);
  CHECK_EQ(p.display.attr("fs1.picc"), pic(PIC_GEN_PERF_USER_SHEET_LIT));
  CHECK_EQ(p.display.attr("fs0.picc"), pic(PIC_VIEW_RACK));
  CHECK_EQ(p.display.attr("bankT.pco"), "42161");
  p.mark();
  p.press(3);
  CHECK_EQ(p.din(), "");
  // Momentary: on while the switch is down.
  p.down(4);
  p.run(100);
  CHECK_EQ(p.loops(), "000000001");
  CHECK_EQ(p.display.attr("fs3.picc"), pic(PIC_VIEW_LOOP_LIT));
  p.up(4);
  p.run(100);
  CHECK_EQ(p.loops(), "000000000");
  CHECK_EQ(p.din(), rackPair("000000001") + ", " + rackPair("000000000"));
}

SCENARIO("views: the bank functions step at once and repeat while held") {
  Pedal p;
  p.factory();
  storeMixedView(p);
  storeFlow(p, {PRESETS_MODE, VIEW_2_MODE});
  p.boot();
  enterView2(p);
  p.press(6);
  CHECK_EQ(p.state().bank, 1);
  CHECK_EQ(p.display.text("bankT"), "01 ");
  p.press(5);
  CHECK_EQ(p.state().bank, 0);
  // Held: after the wait for a neighbour, then every 400 ms.
  p.down(5);
  p.run(55);
  CHECK_EQ(p.state().bank, 0);
  p.run(10);
  CHECK_EQ(p.state().bank, 15);
  CHECK_EQ(p.display.attr("fs4.picc"), pic(PIC_GEN_PERF_USER_SHEET_LIT));
  p.run(400);
  CHECK_EQ(p.state().bank, 14);
  p.run(400);
  CHECK_EQ(p.state().bank, 13);
  p.up(5);
  p.run(600);
  CHECK_EQ(p.state().bank, 13);
  CHECK_EQ(p.display.attr("fs4.picc"), pic(PIC_GEN_PERF_USER_SHEET_NORMAL));
  CHECK_EQ(p.din(), "");
}

SCENARIO("views: the tap function taps the tempo and shows it") {
  Pedal p;
  p.factory();
  storeMixedView(p);
  storeFlow(p, {PRESETS_MODE, VIEW_2_MODE});
  p.boot();
  enterView2(p);
  p.down(8);
  p.run(100);
  CHECK_EQ(p.display.attr("fs7.picc"), pic(PIC_GEN_PERF_USER_SHEET_LIT));
  p.up(8);
  p.run(300);
  CHECK_EQ(p.display.attr("fs7.picc"), pic(PIC_GEN_PERF_USER_SHEET_NORMAL));
  p.down(8);
  p.run(100);
  p.up(8);
  p.run(100);
  // Two taps 400 ms apart: 150 BPM.
  CHECK_EQ(p.settings().beatMs, 400);
  CHECK_EQ(p.display.text("fs7"), "TAP 150");
}

static void storeSaveView(Pedal &p) {
  p.storePreset(0, makePreset("SCENE", {loopsMsg(PRESS, "110000000")}));
  p.storeSlot(1, 0, LINK_BANK_PRESET, 0);
  p.storeSlot(1, 1, LINK_LOOP, 2);
  p.storeSlot(1, 3, LINK_FUNCTION, FUNCTION_SAVE);
}

SCENARIO("views: the save function names its target and saves when held") {
  Pedal p;
  p.factory();
  storeSaveView(p);
  storeFlow(p, {PRESETS_MODE, VIEW_2_MODE});
  p.boot();
  enterView2(p);
  // Nothing to save yet.
  CHECK_EQ(p.display.text("fs3"), "SAVE");
  p.press(1);
  CHECK_EQ(p.display.text("fs3"), "SAVE");
  p.press(2);
  CHECK_EQ(p.loops(), "111000000");
  // Two lines: SAVE over the preset it would write to.
  CHECK_EQ(p.display.text("fs3"), centredLines("SAVE", "B00 A"));
  // A short press does nothing.
  p.mark();
  p.press(4, 200);
  CHECK_EQ(p.framWrites(), "");
  CHECK_EQ(p.storedPreset(0).messages[0].loops[2], UNSET);
  // Held for the long-press time: saved.
  p.down(4);
  p.run(400);
  CHECK_EQ(p.display.attr("fs3.picc"), pic(PIC_GEN_PERF_USER_SHEET_LIT));
  CHECK_EQ(p.framWrites(), "");
  p.run(200);
  CHECK(p.wroteFram(layout::PRESETS, sizeof(ControllerPreset)));
  CHECK_EQ(p.storedPreset(0).messages[0].loops[2], SET);
  CHECK_EQ(p.display.text("fs3"), "SAVED");
  p.up(4);
  p.run(100);
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
  CHECK_EQ(p.display.attr("fs3.picc"), pic(PIC_GEN_PERF_USER_SHEET_NORMAL));
  p.run(1500);
  CHECK_EQ(p.display.text("fs3"), "SAVE");
  // The Scene now has L3: pressed again, the loops stay.
  p.press(1);
  CHECK_EQ(p.loops(), "111000000");
}

SCENARIO("views: holding the save function is the Yes to a full scene") {
  Pedal p;
  p.factory();
  p.storePreset(0, makePreset("PART", {loopsMsg(PRESS, "1-t------")}));
  p.storeSlot(1, 0, LINK_BANK_PRESET, 0);
  p.storeSlot(1, 1, LINK_LOOP, 4);
  p.storeSlot(1, 3, LINK_FUNCTION, FUNCTION_SAVE);
  storeFlow(p, {PRESETS_MODE, VIEW_2_MODE});
  p.boot();
  enterView2(p);
  p.press(1);
  p.press(2);
  p.press(4, 700);
  // No question: the touch on Save would have asked.
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
  CHECK_EQ(p.storedPreset(0).messages[0].loops[1], UNSET);
  CHECK_EQ(p.storedPreset(0).messages[0].loops[2], SET);
  CHECK_EQ(p.storedPreset(0).messages[0].loops[4], SET);
  CHECK_EQ(p.display.text("fs3"), "SAVED");
}

SCENARIO("views: the save function asks when other presets would change too") {
  Pedal p;
  p.factory();
  p.storeRackPreset(7, "SHARED", "110000000");
  p.storePreset(0, makePreset("SCENE", {rackMsg(PRESS, 7)}));
  p.storePreset(1, makePreset("OTHER", {rackMsg(PRESS, 7)}));
  p.storeSlot(1, 0, LINK_BANK_PRESET, 0);
  p.storeSlot(1, 1, LINK_LOOP, 2);
  p.storeSlot(1, 3, LINK_FUNCTION, FUNCTION_SAVE);
  storeFlow(p, {PRESETS_MODE, VIEW_2_MODE});
  p.boot();
  enterView2(p);
  p.press(1);
  p.press(2);
  p.mark();
  p.down(4);
  p.run(700);
  p.up(4);
  p.run(100);
  // The question of the touch, and nothing saved.
  CHECK_EQ(p.display.page(), CONFIRM_PAGE);
  CHECK_EQ(p.display.text("askT"), "Save rack preset 007?");
  CHECK_EQ(p.display.text("askD"), "Also changes 1 preset");
  CHECK_EQ(p.storedRackPreset(7).loops[2], UNSET);
  p.touch(CONFIRM_ASK_B1);
  CHECK_EQ(p.storedRackPreset(7).loops[2], SET);
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
  CHECK_EQ(p.state().footswitchMode, VIEW_2_MODE);
}

SCENARIO("views: Edit assigns a slot, stays on over assign and pick, and is stored") {
  Pedal p;
  p.factory();
  p.storeRackPreset(9, "LEAD", "000000011");
  p.boot();
  enterViews(p);
  p.touch(PERF_USER_EDIT);
  CHECK_EQ(p.display.attr("edit.picc"), pic(PIC_GEN_PERF_USER_SHEET_LIT));
  p.mark();
  p.touch(PERF_USER_FS4); // switch 5: L1
  CHECK_EQ(p.display.page(), ASSIGN_PAGE);
  CHECK_EQ(p.loops(), "000000000");
  CHECK_EQ(p.display.text("topF0"), "VIEW 1 SW 5");
  CHECK_EQ(p.display.attr("kS1.picc"), pic(PIC_GEN_ASSIGN_SHEET_LIT));
  CHECK_EQ(p.display.text("tgtT"), "L1");
  CHECK(!p.display.visible("pickBtn"));
  CHECK(p.display.visible("mom"));
  // A rack preset, chosen on the pick page.
  p.touch(ASSIGN_K_S2);
  CHECK_EQ(p.display.text("tgtT"), "000");
  CHECK(p.display.visible("pickBtn"));
  p.touch(ASSIGN_PICK_BTN);
  CHECK_EQ(p.display.page(), PICK_PAGE);
  CHECK_EQ(p.display.sys(2), ASSIGN_PAGE);
  CHECK_EQ(p.display.text("bankT"), "000-007");
  p.touchDown(PICK_BANK_P);
  p.touchUp(PICK_BANK_P);
  CHECK_EQ(p.display.text("p1"), "LEAD");
  p.touch(PICK_P1);
  CHECK_EQ(p.display.page(), ASSIGN_PAGE);
  CHECK_EQ(p.display.text("tgtT"), "009 LEAD");
  p.touch(ASSIGN_MOM);
  CHECK_EQ(p.display.attr("mom.picc"), pic(PIC_GEN_ASSIGN_SHEET_LIT));
  // Stored on every change: type with the momentary bit, target.
  CHECK_EQ(p.fram()[layout::VIEWS + 8], LINK_RACK | 0x40);
  CHECK_EQ(p.fram()[layout::VIEWS + 9], 9);
  p.touch(ASSIGN_BACK);
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
  CHECK_EQ(p.display.text("fs4"), "LEAD");
  CHECK_EQ(p.display.attr("fs4.picc"), pic(PIC_VIEW_RACK));
  // Edit is still on: the next tile opens assign again.
  CHECK_EQ(p.display.attr("edit.picc"), pic(PIC_GEN_PERF_USER_SHEET_LIT));
  p.touch(PERF_USER_FS5);
  CHECK_EQ(p.display.page(), ASSIGN_PAGE);
  CHECK_EQ(p.display.text("topF0"), "VIEW 1 SW 6");
  // The functions, by name.
  p.touch(ASSIGN_K_S5);
  CHECK_EQ(p.display.text("tgtT"), "BANK DOWN");
  p.touchDown(ASSIGN_TGT_M);
  p.touchUp(ASSIGN_TGT_M);
  CHECK_EQ(p.display.text("tgtT"), "SAVE");
  CHECK(!p.display.visible("mom"));
  p.touch(ASSIGN_BACK);
  p.touch(PERF_USER_EDIT);
  CHECK_EQ(p.display.attr("edit.picc"), pic(PIC_GEN_PERF_USER_SHEET_NORMAL));
  // Edit off: the tile does its job. The footswitches never stopped.
  p.touch(PERF_USER_FS4);
  CHECK_EQ(p.loops(), "000000011");
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
}

SCENARIO("views: Edit ends when the view is left for another page") {
  Pedal p;
  p.boot();
  enterViews(p);
  p.touch(PERF_USER_EDIT);
  p.open(MENU_PAGE);
  p.open(PERF_USER_PAGE); // Back on the menu
  CHECK_EQ(p.display.attr("edit.picc"), pic(PIC_GEN_PERF_USER_SHEET_NORMAL));
  p.touch(PERF_USER_FS4);
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
  CHECK_EQ(p.loops(), "100000000");
}

SCENARIO("views: a momentary slot leaves its target alone if something else changed it") {
  Pedal p;
  p.factory();
  p.storeRackPreset(5, "CRUNCH", "110000000");
  p.storePreset(0, makePreset("SCENE", {loopsMsg(PRESS, "000000010")}));
  p.storeSlot(1, 0, LINK_LOOP, 4, true);
  p.storeSlot(1, 1, LINK_RACK, 5, true);
  p.storeSlot(1, 2, LINK_BANK_PRESET, 0);
  p.storeSlot(1, 3, LINK_LOOP, 4);
  storeFlow(p, {PRESETS_MODE, VIEW_2_MODE});
  p.boot();
  enterView2(p);
  // The loop: turned off by another switch while it is held.
  p.down(1);
  p.run(100);
  CHECK_EQ(p.loops(), "000010000");
  p.press(4);
  CHECK_EQ(p.loops(), "000000000");
  p.mark();
  p.up(1);
  p.run(100);
  CHECK_EQ(p.loops(), "000000000");
  CHECK_EQ(p.din(), "");
  CHECK_EQ(p.display.attr("fs0.picc"), pic(PIC_VIEW_LOOP));
  // The rack preset: a Scene takes the loops while it is held.
  p.down(2);
  p.run(100);
  CHECK_EQ(p.loops(), "110000000");
  CHECK_EQ(p.state().rackToggle, 6);
  p.press(3);
  CHECK_EQ(p.loops(), "000000010");
  p.mark();
  p.up(2);
  p.run(100);
  CHECK_EQ(p.loops(), "000000010");
  CHECK_EQ(p.state().rackToggle, 0);
  CHECK_EQ(p.din(), "");
  // Undisturbed, both go back on the release. (One after the other: 1+2
  // together are the bank pair.)
  p.down(1);
  p.run(100);
  p.down(2);
  p.run(100);
  CHECK_EQ(p.loops(), "110000000");
  p.up(2);
  p.run(100);
  CHECK_EQ(p.loops(), "000010010");
  p.up(1);
  p.run(100);
  CHECK_EQ(p.loops(), "000000010");
}

SCENARIO("views: the Next view function goes on in the flow, on the press") {
  Pedal p;
  p.factory();
  storeMixedView(p);
  storeFlow(p, {PRESETS_MODE, VIEW_2_MODE, VIEW_1_MODE});
  p.boot();
  enterView2(p);
  CHECK_EQ(p.state().footswitchMode, VIEW_2_MODE);
  CHECK_EQ(p.display.text("fs6"), "VIEW 1");
  p.down(7);
  p.run(100);
  CHECK_EQ(p.state().footswitchMode, VIEW_1_MODE);
  p.up(7);
  p.run(100);
  // The release is not a press in the view it came to (L3 there).
  CHECK_EQ(p.loops(), "000000000");
  CHECK_EQ(p.state().footswitchMode, VIEW_1_MODE);
}

SCENARIO("views: with no user view in the flow the page shows View 1, empty as it is") {
  Pedal p;
  p.factory();
  p.clearView(0);
  p.storeSlot(2, 0, LINK_LOOP, 0);
  p.boot();
  enterViews(p);
  CHECK_EQ(p.state().footswitchMode, VIEW_1_MODE);
  CHECK_EQ(p.display.text("viewT"), "VIEW 1");
  CHECK_EQ(p.display.text("fs0"), "");
  CHECK_EQ(p.display.attr("fs0.picc"), pic(PIC_GEN_PERF_USER_SHEET_NORMAL));
}
