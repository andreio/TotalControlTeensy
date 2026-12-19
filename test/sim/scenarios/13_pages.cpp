// The setup pages, as far as the spec's revisions touch them: Home keeps the
// view, the preset and message editors, numbering, factory reset
// (CONTRACT-LINKS 11.1.2, 11.1.3, 11.1.6, 11.2.8, 11.2.10, 11.2.11, 12.1).

#include "fixtures.h"
#include <cstring>

static void step(Pedal &p, uint8_t id) {
  p.touchDown(id);
  p.touchUp(id);
}

SCENARIO("pages: Home on a setup page comes back to the view the switches are in") {
  Pedal p;
  p.boot();
  enterLoopsMode(p);
  p.open(MENU_PAGE);
  p.open(DEVICE_PAGE);
  // The display's Home runs `page sys1`: the view's page.
  CHECK_EQ(p.display.sys(1), PERF_LOOPS_PAGE);
  p.home();
  CHECK_EQ(p.display.page(), PERF_LOOPS_PAGE);
  CHECK_EQ(p.state().footswitchMode, LOOPS_MODE);
  CHECK_EQ(p.display.text("fs0"), "L1");
  // A display whose Home still opens main is sent on.
  p.open(MENU_PAGE);
  p.open(MAIN_PAGE);
  CHECK_EQ(p.display.page(), PERF_LOOPS_PAGE);
  CHECK_EQ(p.state().footswitchMode, LOOPS_MODE);
  CHECK_EQ(p.state().flowPosition, PRESETS_MODE);
  // The same from a user view: it shows the view it was.
  p.open(PERF_USER_PAGE);
  p.open(MENU_PAGE);
  p.touch(PERF_USER_FS0); // a touch from the page before: old news
  p.open(MIDI_PAGE);
  p.home();
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
  CHECK_EQ(p.state().footswitchMode, VIEW_1_MODE);
  CHECK_EQ(p.display.text("fs4"), "L1");
  // The firmware's own Home (assign, pick, tae, types) does the same.
  p.open(MIDI_PAGE);
  p.touch(MIDI_TAE_BTN);
  p.touch(TAE_HOME);
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
}

SCENARIO("pages: a footswitch works while a setup page shows") {
  Pedal p;
  storeEightScenes(p);
  p.boot();
  p.open(MENU_PAGE);
  p.open(DEVICE_PAGE);
  p.mark();
  p.press(2);
  CHECK_EQ(p.din(), sceneCc(2));
  // Nothing of main was sent to the page that shows.
  CHECK_EQ(p.display.log(), "");
  CHECK_EQ(p.display.page(), DEVICE_PAGE);
  p.home();
  CHECK_EQ(p.display.attr("loop1.picc"), "3");
}

SCENARIO("pages: the preset page edits, saves, and asks before unsaved edits are left") {
  Pedal p;
  p.storePreset(1, makePreset("VERSE", {cc(PRESS, 1, 20, 1), rackMsg(PRESS, 12),
                                        rackMsg(PRESS, 12, true),
                                        modeMsg(LONG_PRESS, LOOPS_MODE),
                                        modeMsg(NONE_ACTION, VIEW_1_MODE)}));
  p.boot();
  p.press(2);
  // Edit on main opens the active preset.
  p.open(PRESET_PAGE);
  CHECK_EQ(p.display.text("topF0"), "B00 B");
  CHECK_EQ(p.display.text("topF1"), "");
  CHECK_EQ(p.display.text("pname"), "VERSE");
  CHECK_EQ(p.display.text("msg0"), "CC 20=1");
  // Rack presets by the pedal's number, three digits, from 0.
  CHECK_EQ(p.display.text("msg1"), "RACK 012");
  CHECK_EQ(p.display.text("msg2"), "RACK 012 T");
  // What the footswitches do is a view.
  CHECK_EQ(p.display.text("msg3"), "VIEW LOOPS");
  CHECK_EQ(p.display.text("msg4"), "VIEW 1");
  CHECK_EQ(p.display.text("msg5"), "-");
  // A message that is off is drawn quiet.
  CHECK_EQ(p.display.attr("msg3.pco"), "63322");
  CHECK_EQ(p.display.attr("msg4.pco"), "42161");
  CHECK_EQ(p.display.text("link"), "NO LINK");
  CHECK_EQ(p.display.attr("pmode.picc"), std::to_string(PIC_GEN_PRESET_SHEET_NORMAL));
  p.keyboard(PRESET_PNAME, "CHORUS");
  CHECK_EQ(p.display.text("pname"), "CHORUS");
  CHECK_EQ(p.display.text("topF1"), "EDITED");
  p.touch(PRESET_PMODE);
  CHECK_EQ(p.display.attr("pmode.picc"), std::to_string(PIC_GEN_PRESET_SHEET_LIT));
  // Nothing is stored before Save.
  CHECK_EQ(std::string(p.storedPreset(1).presetName), "VERSE");
  // Home with unsaved edits: asked first; Cancel goes back to the editor.
  p.home();
  CHECK_EQ(p.display.page(), CONFIRM_PAGE);
  CHECK_EQ(p.display.text("askT"), "Save changes?");
  CHECK_EQ(p.display.text("askD"), "B00 B has unsaved changes.");
  p.touch(CONFIRM_ASK_B0);
  CHECK_EQ(p.display.page(), PRESET_PAGE);
  CHECK_EQ(p.display.text("pname"), "CHORUS");
  CHECK_EQ(p.display.text("topF1"), "EDITED");
  p.touch(PRESET_SAVE);
  CHECK_EQ(p.display.text("topF1"), "");
  CHECK_EQ(std::string(p.storedPreset(1).presetName), "CHORUS");
  CHECK_EQ(p.fram()[layout::OPTIONS + 1], 1);
  // It is an On/Off preset now: no longer the active one.
  CHECK_EQ(p.state().hasActivePreset, 0);
  // Back lands in the library on this preset's bank, with it chosen.
  p.open(PRESETS_PAGE);
  CHECK_EQ(p.display.text("bankT"), "00");
  CHECK_EQ(p.display.attr("pre1.picc"), std::to_string(PIC_GEN_PRESETS_SHEET_LIT));
  CHECK_EQ(p.display.text("pre1"), "CHORUS");
  p.home();
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  CHECK_EQ(p.display.text("loop1"), "CHORUS");
}

SCENARIO("pages: unsaved edits are asked about when a view page comes after the editor") {
  Pedal p;
  p.storePreset(0, makePreset("A", {}));
  p.boot();
  enterLoopsMode(p);
  p.open(MENU_PAGE);
  p.open(PRESETS_PAGE);
  p.open(PRESET_PAGE);
  p.keyboard(PRESET_PNAME, "NEW");
  // Home: the display opens perfLoops itself.
  p.home();
  CHECK_EQ(p.display.page(), CONFIRM_PAGE);
  CHECK_EQ(p.display.text("askD"), "B00 A has unsaved changes.");
  p.touch(CONFIRM_ASK_B1);
  CHECK_EQ(std::string(p.storedPreset(0).presetName), "NEW");
  // Saved, and on to where Home was going.
  CHECK_EQ(p.display.page(), PERF_LOOPS_PAGE);
  CHECK_EQ(p.state().footswitchMode, LOOPS_MODE);
  CHECK_EQ(p.display.text("fs0"), "L1");
  // The editor is closed: the next visit loads the preset anew.
  p.open(MENU_PAGE);
  p.open(PRESETS_PAGE);
  p.open(PRESET_PAGE);
  CHECK_EQ(p.display.text("pname"), "NEW");
  CHECK_EQ(p.display.text("topF1"), "");
}

SCENARIO("pages: Back from a preset opened with main's Edit lands on its bank") {
  Pedal p;
  storeEightScenes(p, 3);
  p.boot();
  // The library was used on bank 9 before.
  p.open(MENU_PAGE);
  p.open(PRESETS_PAGE);
  for (int i = 0; i < 9; i++) {
    step(p, PRESETS_BANK_P);
  }
  CHECK_EQ(p.display.text("bankT"), "09");
  p.home();
  p.pressPair(2, 3);
  p.pressPair(2, 3);
  p.pressPair(2, 3);
  p.press(3);
  p.open(PRESET_PAGE);
  CHECK_EQ(p.display.text("topF0"), "B03 C");
  p.open(PRESETS_PAGE);
  CHECK_EQ(p.display.text("bankT"), "03");
  CHECK_EQ(p.display.attr("pre2.picc"), std::to_string(PIC_GEN_PRESETS_SHEET_LIT));
  CHECK_EQ(p.display.attr("pre0.picc"), std::to_string(PIC_GEN_PRESETS_SHEET_NORMAL));
}

SCENARIO("pages: a message whose type is set while it is off gets Press; steppers wrap") {
  Pedal p;
  p.storePreset(0, makePreset("A", {}));
  p.boot();
  p.open(PRESET_PAGE);
  p.touch(PRESET_MSG2);
  p.open(MESSAGE_PAGE);
  CHECK_EQ(p.display.text("topF0"), "B00 A M3");
  CHECK_EQ(p.display.attr("actS0.picc"), std::to_string(PIC_GEN_MESSAGE_SHEET_LIT));
  CHECK_EQ(p.display.attr("mtypeS0.picc"), std::to_string(PIC_GEN_MESSAGE_SHEET_LIT));
  CHECK_EQ(p.display.text("mtypeX"), "MORE");
  p.touch(MESSAGE_MTYPE_S1); // CC
  CHECK_EQ(p.display.attr("actS1.picc"), std::to_string(PIC_GEN_MESSAGE_SHEET_LIT));
  CHECK_EQ(p.display.attr("actS0.picc"), std::to_string(PIC_GEN_MESSAGE_SHEET_NORMAL));
  CHECK_EQ(p.display.text("numT"), "0");
  CHECK_EQ(p.display.text("chanT"), "1");
  CHECK(!p.display.visible("omni"));
  CHECK(!p.display.visible("loopsBtn"));
  // Round and round.
  step(p, MESSAGE_NUM_M);
  CHECK_EQ(p.display.text("numT"), "127");
  step(p, MESSAGE_NUM_P);
  CHECK_EQ(p.display.text("numT"), "0");
  step(p, MESSAGE_VAL_M);
  CHECK_EQ(p.display.text("valT"), "127");
  step(p, MESSAGE_CHAN_M);
  CHECK_EQ(p.display.text("chanT"), "16");
  step(p, MESSAGE_CHAN_P);
  CHECK_EQ(p.display.text("chanT"), "1");
  // Every other type is on the types page; it comes with its defaults.
  p.touch(MESSAGE_MTYPE_X);
  CHECK_EQ(p.display.page(), TYPES_PAGE);
  CHECK_EQ(p.display.attr("t1.picc"), std::to_string(PIC_GEN_TYPES_SHEET_LIT));
  p.touch(TYPES_T6); // TAE
  CHECK_EQ(p.display.page(), MESSAGE_PAGE);
  CHECK_EQ(p.display.text("mtypeX"), "TAE");
  CHECK_EQ(p.display.text("numL"), "FUNCTION");
  CHECK_EQ(p.display.text("numT"), "DELAY");
  CHECK_EQ(p.display.text("valT"), "-");
  CHECK_EQ(p.display.attr("valT.pco"), "42161");
  CHECK_EQ(p.display.text("omniT"), "TOGGLE");
  CHECK(p.display.visible("omni"));
  // The action chosen before stays.
  p.touch(MESSAGE_ACT_S7);
  p.touch(MESSAGE_MTYPE_X);
  p.touch(TYPES_T7); // View
  CHECK_EQ(p.display.text("mtypeX"), "VIEW");
  CHECK_EQ(p.display.text("omniT"), "PRESETS");
  for (int i = 0; i < 4; i++) {
    p.touch(MESSAGE_OMNI);
  }
  CHECK_EQ(p.display.text("omniT"), "VIEW 2");
  CHECK_EQ(p.display.attr("actS7.picc"), std::to_string(PIC_GEN_MESSAGE_SHEET_LIT));
  p.open(PRESET_PAGE);
  CHECK_EQ(p.display.text("msg2"), "VIEW 2");
  p.touch(PRESET_SAVE);
  Message stored = p.storedPreset(0).messages[2];
  CHECK_EQ(stored.type, MODE_TYPE);
  CHECK_EQ(stored.action, DOUBLE_TAP);
  CHECK_EQ(stored.omni, VIEW_2_MODE);
}

SCENARIO("pages: a preset's link is set on assign and stored with Save") {
  Pedal p;
  p.storePreset(0, makePreset("A", {}));
  p.storeLoopName(1, "DRIVE");
  p.boot();
  p.open(PRESET_PAGE);
  p.touch(PRESET_LINK);
  CHECK_EQ(p.display.page(), ASSIGN_PAGE);
  CHECK_EQ(p.display.text("topF0"), "B00 A");
  // A link is none, a loop or a rack preset.
  CHECK(!p.display.visible("kS3"));
  CHECK(!p.display.visible("kS4"));
  CHECK(!p.display.visible("kS5"));
  CHECK(!p.display.visible("mom"));
  CHECK_EQ(p.display.attr("kS0.picc"), std::to_string(PIC_GEN_ASSIGN_SHEET_LIT));
  p.touch(ASSIGN_K_S3);
  CHECK_EQ(p.display.attr("kS0.picc"), std::to_string(PIC_GEN_ASSIGN_SHEET_LIT));
  p.touch(ASSIGN_K_S1);
  step(p, ASSIGN_TGT_P);
  CHECK_EQ(p.display.text("tgtT"), "2 DRIVE");
  step(p, ASSIGN_TGT_M);
  step(p, ASSIGN_TGT_M);
  CHECK_EQ(p.display.text("tgtT"), "S2");
  step(p, ASSIGN_TGT_P);
  step(p, ASSIGN_TGT_P);
  p.touch(ASSIGN_MOM);
  p.touch(ASSIGN_BACK);
  CHECK_EQ(p.display.page(), PRESET_PAGE);
  CHECK_EQ(p.display.text("link"), "LOOP 2 DRIVE");
  CHECK_EQ(p.display.text("topF1"), "EDITED");
  // The working copy only, until Save.
  CHECK_EQ(p.fram()[layout::LINKS], 0);
  p.touch(PRESET_SAVE);
  CHECK_EQ(p.fram()[layout::LINKS], LINK_LOOP | LINK_MOMENTARY);
  CHECK_EQ(p.fram()[layout::LINKS + 1], 1);
  // Revert drops an edit of the link.
  p.touch(PRESET_LINK);
  p.touch(ASSIGN_K_S0);
  p.touch(ASSIGN_BACK);
  CHECK_EQ(p.display.text("link"), "NO LINK");
  p.touch(PRESET_REVERT);
  p.touch(CONFIRM_ASK_B1);
  CHECK_EQ(p.display.page(), PRESET_PAGE);
  CHECK_EQ(p.display.text("link"), "LOOP 2 DRIVE");
  p.home();
  CHECK_EQ(p.display.text("loop0"), "DRIVE");
  CHECK_EQ(p.display.attr("loop0.picc"), std::to_string(PIC_MAIN_LOOP));
}

SCENARIO("pages: the rack page edits a rack preset; numbers are from 000") {
  Pedal p;
  p.storeRackPreset(0, "CLEAN", "100000000");
  p.boot();
  p.open(MENU_PAGE);
  p.open(RACK_PAGE);
  CHECK_EQ(p.display.text("rpT"), "000");
  CHECK_EQ(p.display.text("rpName"), "CLEAN");
  CHECK_EQ(p.display.text("rpLoops"), "1");
  step(p, RACK_RP_M);
  CHECK_EQ(p.display.text("rpT"), "127");
  step(p, RACK_RP_P);
  // Its loops, on the loops page: on > off.
  p.open(LOOPS_PAGE);
  CHECK_EQ(p.display.text("topF0"), "RACK 000");
  CHECK_EQ(p.display.text("hint"), "Tap a loop: on > off");
  CHECK_EQ(p.display.attr("ls0.picc"), std::to_string(PIC_GEN_LOOPS_SHEET_LIT));
  p.touch(LOOPS_LS0);
  p.touch(LOOPS_LS8);
  CHECK_EQ(p.display.attr("ls0.picc"), std::to_string(PIC_GEN_LOOPS_SHEET_NORMAL));
  CHECK_EQ(p.display.attr("ls8.picc"), std::to_string(PIC_GEN_LOOPS_SHEET_LIT));
  p.open(RACK_PAGE);
  CHECK_EQ(p.display.text("rpLoops"), "S2");
  // Send tries it on the rack; Save stores it.
  p.mark();
  p.touch(RACK_RP_SEND);
  CHECK_EQ(p.din(), rackPair("000000001"));
  CHECK_EQ(p.storedRackPreset(0).loops[8], UNSET);
  p.touch(RACK_RP_SAVE);
  CHECK_EQ(p.storedRackPreset(0).loops[8], SET);
  CHECK_EQ(p.storedRackPreset(0).loops[0], UNSET);
}

SCENARIO("pages: a Loops message's loops show Keep with its own picture") {
  Pedal p;
  p.storePreset(0, makePreset("A", {loopsMsg(PRESS, "10-t-----")}));
  p.boot();
  p.open(PRESET_PAGE);
  p.touch(PRESET_MSG0);
  p.open(MESSAGE_PAGE);
  CHECK_EQ(p.display.text("loopsT"), "LOOPS");
  p.touch(MESSAGE_LOOPS_BTN);
  CHECK_EQ(p.display.page(), LOOPS_PAGE);
  CHECK_EQ(p.display.sys(0), MESSAGE_PAGE);
  CHECK_EQ(p.display.text("hint"), "Tap a loop: keep > on > off");
  CHECK_EQ(p.display.attr("ls0.picc"), std::to_string(PIC_GEN_LOOPS_SHEET_LIT));
  CHECK_EQ(p.display.attr("ls1.picc"), std::to_string(PIC_GEN_LOOPS_SHEET_NORMAL));
  CHECK_EQ(p.display.attr("ls2.picc"), std::to_string(PIC_LOOPS_KEEP));
  // keep > on > off > keep
  p.touch(LOOPS_LS2);
  CHECK_EQ(p.display.attr("ls2.picc"), std::to_string(PIC_GEN_LOOPS_SHEET_LIT));
  p.touch(LOOPS_LS2);
  CHECK_EQ(p.display.attr("ls2.picc"), std::to_string(PIC_GEN_LOOPS_SHEET_NORMAL));
  p.touch(LOOPS_LS2);
  CHECK_EQ(p.display.attr("ls2.picc"), std::to_string(PIC_LOOPS_KEEP));
}

SCENARIO("pages: factory reset, after a question") {
  Pedal p;
  p.factory();
  p.storeLoopName(0, "COMP");
  p.storePreset(9, makePreset("MINE", {cc(PRESS, 1, 20, 1)}, "MINE ON"), true);
  p.storeLink(10, LINK_LOOP, 3);
  p.storeSlot(1, 0, LINK_RACK, 3);
  p.boot();
  p.pressPair(2, 3);
  p.press(2);
  p.open(MENU_PAGE);
  p.open(DEVICE_PAGE);
  step(p, DEVICE_LPRESS_P);
  p.touch(DEVICE_RESET);
  CHECK_EQ(p.display.page(), CONFIRM_PAGE);
  CHECK_EQ(p.display.text("askT"), "Factory reset?");
  p.touch(CONFIRM_ASK_B0);
  CHECK_EQ(p.display.page(), DEVICE_PAGE);
  CHECK_EQ(std::string(p.storedPreset(9).presetName), "MINE");
  p.touch(DEVICE_RESET);
  p.touch(CONFIRM_ASK_B1);
  CHECK_EQ(p.display.page(), DEVICE_PAGE);
  CHECK_EQ(p.display.text("lpressT"), "500");
  ControllerPreset preset = p.storedPreset(9);
  CHECK_EQ(std::string(preset.presetName), "P1");
  // No toggle name: an On/Off preset that is on shows its name.
  CHECK_EQ(std::string(preset.toggleName), "");
  CHECK_EQ(preset.messages[0].type, NONE_TYPE);
  CHECK_EQ(std::string(p.storedRackPreset(127).presetName), "RP7");
  CHECK_EQ(p.storedRackPreset(127).loops[0], UNSET);
  CHECK_EQ(std::string((const char *)p.fram() + layout::BANK_NAMES + 9 * 15), "B15");
  CHECK_EQ(p.fram()[layout::OPTIONS + 9], 0);
  CHECK_EQ(p.fram()[layout::LINKS + 20], 0);
  CHECK_EQ(p.fram()[layout::VIEWS + 16], 0);
  CHECK_EQ(p.fram()[layout::VIEWS], LINK_BANK_PRESET);
  CHECK_EQ(p.settings().longPressMs, 500);
  CHECK_EQ(p.state().hasActivePreset, 0);
  // The loop names stay, and so does the bank that shows.
  CHECK_EQ(std::string((const char *)p.fram() + layout::LOOP_NAMES), "COMP");
  p.home();
  CHECK_EQ(p.display.text("pInf0"), "01");
  CHECK_EQ(p.display.text("pInf1"), "B1");
  CHECK_EQ(p.display.text("loop1"), "P1");
  CHECK_EQ(p.display.attr("loop1.picc"), "2");
}

SCENARIO("pages: every page can be opened from every view and filled without a miss") {
  Pedal p;
  storeEightScenes(p);
  p.boot();
  const uint8_t views[] = {MAIN_PAGE, PERF_LOOPS_PAGE, PERF_RACK_PAGE, PERF_USER_PAGE};
  const uint8_t setup[] = {PRESETS_PAGE, PRESET_PAGE, MESSAGE_PAGE, PRESET_PAGE,
                           PRESETS_PAGE, MENU_PAGE, RACK_PAGE, LOOPS_PAGE, RACK_PAGE,
                           MENU_PAGE, LOOP_NAMES_PAGE, MENU_PAGE, MIDI_PAGE, MENU_PAGE,
                           TEMPO_PAGE, MENU_PAGE, DEVICE_PAGE};
  for (uint8_t view : views) {
    p.open(view);
    CHECK_EQ(p.display.page(), view);
    p.open(MENU_PAGE);
    for (uint8_t page : setup) {
      p.open(page);
      CHECK_EQ(p.display.page(), page);
      CHECK_EQ(p.page(), page);
    }
    p.home();
    CHECK_EQ(p.display.page(), view);
  }
  // The longest redraw fits the display port's buffer: the loop never waits.
  CHECK_EQ(sim::display.blockedMicros, 0);
  CHECK(sim::display.maxBacklog < 2048);
}

// Every part of a page that the firmware ever hides is shown or hidden
// outright after each load: the firmware doesn't count on how the page comes
// up.
static void checkVisSaid(Pedal &p, std::initializer_list<const char *> parts) {
  for (const char *part : parts) {
    if (!p.display.visSaid(part)) {
      simFail(__FILE__, __LINE__, std::string("no vis for ") + part + " on page " +
                                      std::to_string(p.display.page()));
    }
  }
}

SCENARIO("pages: what can be hidden is shown or hidden outright after every load") {
  Pedal p;
  p.storePreset(0, makePreset("A", {cc(PRESS, 1, 20, 1), pc(PRESS, 1, 5),
                                    loopsMsg(PRESS, "1--------")}));
  p.boot();
  // assign, for a link: the three types of a slot are hidden.
  p.open(PRESET_PAGE);
  p.touch(PRESET_LINK);
  checkVisSaid(p, {"kS3", "kS4", "kS5", "pickBtn", "mom"});
  CHECK(!p.display.visible("kS3"));
  CHECK(!p.display.visible("pickBtn"));
  CHECK(!p.display.visible("mom"));
  // And every text and state, so that nothing is left as the page loads it.
  CHECK_EQ(p.display.attr("topF0.txt"), "\"B00 A\"");
  CHECK_EQ(p.display.attr("tgtT.txt"), "\"-\"");
  CHECK_EQ(p.display.attr("kS0.picc"), std::to_string(PIC_GEN_ASSIGN_SHEET_LIT));
  CHECK_EQ(p.display.attr("kS1.picc"), std::to_string(PIC_GEN_ASSIGN_SHEET_NORMAL));
  CHECK_EQ(p.display.attr("kS2.picc"), std::to_string(PIC_GEN_ASSIGN_SHEET_NORMAL));
  p.touch(ASSIGN_K_S2);
  CHECK(p.display.visible("pickBtn"));
  CHECK(p.display.visible("mom"));
  CHECK_EQ(p.display.attr("mom.picc"), std::to_string(PIC_GEN_ASSIGN_SHEET_NORMAL));
  // Again after the page comes back from pick.
  p.touch(ASSIGN_PICK_BTN);
  p.touch(PICK_P1);
  CHECK_EQ(p.display.page(), ASSIGN_PAGE);
  checkVisSaid(p, {"kS3", "kS4", "kS5", "pickBtn", "mom"});
  CHECK(p.display.visible("pickBtn"));
  CHECK(!p.display.visible("kS5"));
  CHECK_EQ(p.display.attr("topF0.txt"), "\"B00 A\"");
  CHECK_EQ(p.display.attr("tgtT.txt"), "\"001\"");
  CHECK_EQ(p.display.attr("kS2.picc"), std::to_string(PIC_GEN_ASSIGN_SHEET_LIT));
  CHECK_EQ(p.display.attr("kS0.picc"), std::to_string(PIC_GEN_ASSIGN_SHEET_NORMAL));
  CHECK_EQ(p.display.attr("mom.picc"), std::to_string(PIC_GEN_ASSIGN_SHEET_NORMAL));
  p.touch(ASSIGN_BACK);
  // message: a CC has neither option nor button, a PC has the option, a
  // Loops message the button.
  p.touch(PRESET_MSG0);
  p.open(MESSAGE_PAGE);
  checkVisSaid(p, {"omni", "omniT", "loopsBtn", "loopsT", "numS", "valS", "numT",
                   "valT"});
  CHECK(!p.display.visible("omni"));
  CHECK(!p.display.visible("omniT"));
  CHECK(!p.display.visible("loopsBtn"));
  CHECK(!p.display.visible("loopsT"));
  CHECK_EQ(p.display.attr("numL.txt"), "\"NUMBER\"");
  CHECK_EQ(p.display.attr("numT.txt"), "\"20\"");
  // A CC's value is an amount: its slider, the caption carrying the value.
  CHECK(!p.display.visible("numS"));
  CHECK(p.display.visible("valS"));
  CHECK(!p.display.visible("valT"));
  CHECK_EQ(p.display.attr("valL.txt"), "\"VALUE 1\"");
  CHECK_EQ(p.display.attr("valS.val"), "1");
  CHECK_EQ(p.display.attr("valT.txt"), "\"1\"");
  CHECK_EQ(p.display.attr("chanL.txt"), "\"CHANNEL\"");
  CHECK_EQ(p.display.attr("chanT.txt"), "\"1\"");
  CHECK_EQ(p.display.attr("mtypeX.txt"), "\"MORE\"");
  CHECK(p.display.sent("chanL.txt=\"CHANNEL\""));
  CHECK(p.display.sent("mtypeX.txt=\"MORE\""));
  p.open(PRESET_PAGE);
  p.touch(PRESET_MSG1);
  p.open(MESSAGE_PAGE);
  checkVisSaid(p, {"omni", "omniT", "loopsBtn", "loopsT"});
  CHECK(p.display.visible("omni"));
  CHECK(p.display.visible("omniT"));
  CHECK_EQ(p.display.text("omniT"), "ALL CH");
  CHECK_EQ(p.display.attr("omni.picc"), std::to_string(PIC_GEN_MESSAGE_SHEET_NORMAL));
  CHECK(!p.display.visible("loopsBtn"));
  p.open(PRESET_PAGE);
  p.touch(PRESET_MSG2);
  p.open(MESSAGE_PAGE);
  checkVisSaid(p, {"omni", "omniT", "loopsBtn", "loopsT"});
  CHECK(!p.display.visible("omni"));
  CHECK(p.display.visible("loopsBtn"));
  CHECK(p.display.visible("loopsT"));
  CHECK_EQ(p.display.text("loopsT"), "LOOPS");
  // A stepper the message doesn't use says so, each time.
  CHECK_EQ(p.display.attr("numT.txt"), "\"-\"");
  CHECK_EQ(p.display.attr("valT.txt"), "\"-\"");
  CHECK_EQ(p.display.attr("chanT.txt"), "\"-\"");
  // confirm: Yes is there for a question, and not for a message.
  p.touch(MESSAGE_CLEAR);
  CHECK_EQ(p.display.page(), CONFIRM_PAGE);
  checkVisSaid(p, {"askB1"});
  CHECK(p.display.visible("askB1"));
  p.touch(CONFIRM_ASK_B0);
  // Home with the link edited: the question, with its Yes.
  p.home();
  CHECK_EQ(p.display.page(), CONFIRM_PAGE);
  checkVisSaid(p, {"askB1"});
  CHECK(p.display.visible("askB1"));
  p.touch(CONFIRM_ASK_B1);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  // assign, for a slot of a view: all six types.
  enterViews(p);
  p.touch(PERF_USER_EDIT);
  p.touch(PERF_USER_FS0);
  checkVisSaid(p, {"kS3", "kS4", "kS5", "pickBtn", "mom"});
  CHECK(p.display.visible("kS3"));
  CHECK(p.display.visible("kS4"));
  CHECK(p.display.visible("kS5"));
  CHECK(!p.display.visible("pickBtn"));
  CHECK(!p.display.visible("mom"));
  CHECK_EQ(p.display.attr("kS4.picc"), std::to_string(PIC_GEN_ASSIGN_SHEET_LIT));
  CHECK_EQ(p.display.attr("kS3.picc"), std::to_string(PIC_GEN_ASSIGN_SHEET_NORMAL));
}
