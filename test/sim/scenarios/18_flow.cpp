// The view flow and the pairs (CONTRACT-LINKS 13, revisions 6 and 6b):
// 7+8 forward in the flow, held the flow editor; 5+6 back, held Presets;
// 1+2 and 2+3 the bank or rack page; 6+7 no pair.

#include "fixtures.h"

static const double SLACK = 1.5;

static double latency(Pedal &p, int sw, uint32_t holdMs = 200) {
  p.mark();
  double start = p.ms();
  p.down(sw);
  p.run(holdMs);
  p.up(sw);
  p.run(150);
  return firstDinAfter(p, start);
}

// The flow as the FRAM has it: "03 00 01 00".
static std::string storedFlow(Pedal &p) {
  const uint8_t *flow = p.fram() + layout::FLOW;
  return hex(std::vector<uint8_t>(flow, flow + 1 + flow[0]));
}

// The blocks the editor shows: "PRESETS LOOPS []", the lit one in
// brackets; the empty block has no text.
static std::string blocks(Pedal &p) {
  std::string text;
  for (int i = 0; i < 8; i++) {
    std::string name = "b" + std::to_string(i);
    if (!p.display.visible(name)) {
      continue;
    }
    bool lit = p.display.attr(name + ".picc") == std::to_string(PIC_GEN_FLOW_SHEET_LIT);
    text += (text.empty() ? "" : " ") + std::string(lit ? "[" : "") +
            p.display.text(name) + (lit ? "]" : "");
  }
  return text;
}

static void openEditor(Pedal &p) {
  p.pressPair(7, 8, 1100);
  p.run(100);
}

SCENARIO("pairs: which switches wait for a neighbour, in each view") {
  Pedal p;
  storeEightScenes(p);
  storeFlow(p, {PRESETS_MODE, LOOPS_MODE, RACK_MODE});
  p.boot();
  // Presets: only switch 4 is in no pair.
  for (int sw = 1; sw <= 8; sw++) {
    double expected = sw == 4 ? 10 : 60;
    CHECK_BETWEEN(latency(p, sw), expected - 1, expected + SLACK);
    CHECK_EQ(p.din(), sceneCc(sw) + (sw == 1 ? "" : ""));
  }
  // A quick release ends the wait: the press counts with it.
  CHECK_BETWEEN(latency(p, 2, 45), 55 - 1, 55 + SLACK);
  // Loops: the bank pairs have no job, 1-4 act at once, 5-8 wait.
  enterLoopsMode(p);
  for (int sw = 1; sw <= 7; sw++) {
    double expected = sw <= 4 ? 10 : 60;
    CHECK_BETWEEN(latency(p, sw), expected - 1, expected + SLACK);
  }
  CHECK_EQ(p.loops(), "111111100");
  // Pairs off: nobody waits.
  toPresets(p);
  p.open(DEVICE_PAGE);
  p.touch(DEVICE_PAIRS);
  p.home();
  for (int sw = 1; sw <= 8; sw++) {
    CHECK_BETWEEN(latency(p, sw), 9, 10 + SLACK);
  }
}

SCENARIO("pairs: 1+2 and 2+3 step the bank, or the rack page, and repeat") {
  Pedal p;
  storeEightScenes(p);
  p.boot();
  p.pressPair(1, 2);
  CHECK_EQ(p.state().bank, 15);
  CHECK_EQ(p.display.text("pInf0"), "15");
  p.pressPair(3, 2);
  CHECK_EQ(p.state().bank, 0);
  p.down(2);
  p.down(3);
  p.run(1000); // at once, then every 400 ms
  p.up(2);
  p.up(3);
  p.run(100);
  CHECK_EQ(p.state().bank, 3);
  CHECK_EQ(p.din(), "");
  CHECK_EQ(p.state().hasActivePreset, 0);
  enterRackMode(p);
  p.pressPair(1, 2);
  CHECK_EQ(p.state().rackPage, 15);
  CHECK_EQ(p.display.text("pageT"), "120-127");
  p.pressPair(2, 3);
  p.pressPair(2, 3);
  CHECK_EQ(p.state().rackPage, 1);
  CHECK_EQ(p.state().rackToggle, 0);
  CHECK_EQ(p.state().bank, 3);
  // In a user view they are the bank again; in Loops mode two loops.
  p.open(PERF_USER_PAGE);
  p.pressPair(2, 3);
  CHECK_EQ(p.state().bank, 4);
  p.open(PERF_LOOPS_PAGE);
  p.pressPair(1, 2);
  CHECK_EQ(p.loops(), "110000000");
  CHECK_EQ(p.state().bank, 4);
}

SCENARIO("pairs: 6+7 is no pair, 3+4 and 4+5 neither") {
  Pedal p;
  storeEightScenes(p);
  p.boot();
  p.pressPair(6, 7, 100);
  CHECK_EQ(p.din(), sceneCc(6) + ", " + sceneCc(7));
  CHECK_EQ(p.state().bank, 0);
  p.mark();
  p.pressPair(3, 4, 100);
  CHECK_EQ(p.din(), sceneCc(4) + ", " + sceneCc(3));
  p.mark();
  p.pressPair(4, 5, 100);
  CHECK_EQ(p.din(), sceneCc(4) + ", " + sceneCc(5));
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
  // Later than 50 ms is two presses too.
  p.mark();
  p.pressPair(1, 2, 100, 70);
  CHECK_EQ(p.din(), sceneCc(1) + ", " + sceneCc(2));
  CHECK_EQ(p.state().bank, 0);
}

SCENARIO("pairs: a third switch is ignored until all are up; pairs off, none is a pair") {
  Pedal p;
  storeEightScenes(p);
  storeEightScenes(p, 15);
  p.boot();
  p.down(1);
  p.down(2);
  p.run(100);
  p.down(4);
  p.down(8);
  p.run(200);
  p.up(1);
  p.run(100);
  p.down(3);
  p.run(100);
  p.up(3);
  p.up(4);
  p.up(8);
  p.up(2);
  p.run(300);
  CHECK_EQ(p.din(), "");
  CHECK_EQ(p.state().bank, 15);
  p.press(4);
  CHECK_EQ(p.din(), sceneCc(4));
  p.open(DEVICE_PAGE);
  p.touch(DEVICE_PAIRS);
  p.home();
  p.mark();
  p.pressPair(1, 2);
  p.pressPair(7, 8);
  p.pressPair(5, 6, 1200);
  CHECK_EQ(p.state().bank, 15);
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  CHECK_EQ(p.din(), sceneCc(1) + ", " + sceneCc(2) + ", " + sceneCc(7) + ", " +
                        sceneCc(8) + ", " + sceneCc(5) + ", " + sceneCc(6));
}

SCENARIO("pairs: a pair that never lets go does its job for one round, or once") {
  Pedal p;
  storeEightScenes(p);
  storeEightScenes(p, 3); // the bank it ends in
  storeFlow(p, {PRESETS_MODE, LOOPS_MODE, RACK_MODE});
  p.boot();
  p.pressPair(2, 3);
  p.pressPair(2, 3);
  // 1+2 held for 20 seconds: all 16 banks once, then it rests.
  p.down(1);
  p.down(2);
  p.run(16 * 400 - 300);
  CHECK_EQ(p.state().bank, 2);
  p.run(14000);
  CHECK_EQ(p.state().bank, 2);
  // Nothing else works while it is down, and everything after.
  p.press(4);
  CHECK_EQ(p.din(), "");
  p.up(1);
  p.up(2);
  p.run(100);
  p.pressPair(2, 3);
  CHECK_EQ(p.state().bank, 3);
  p.press(4);
  CHECK_EQ(p.din(), sceneCc(4));
  // 2+3 the same, for the rack pages.
  enterRackMode(p);
  p.down(2);
  p.down(3);
  p.run(20000);
  CHECK_EQ(p.state().rackPage, 0);
  p.up(2);
  p.up(3);
  p.run(100);
  // 5+6 held for 20 seconds: Presets, once.
  p.mark();
  p.down(5);
  p.down(6);
  p.run(20000);
  CHECK_EQ(pagesAsked(p), "0 ");
  p.up(5);
  p.up(6);
  p.run(500);
  CHECK_EQ(pagesAsked(p), "0 ");
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
  CHECK_EQ(p.state().flowPosition, 0);
  // 7+8 held for 20 seconds: the editor, once, and the flow untouched.
  p.mark();
  p.down(7);
  p.down(8);
  p.run(20000);
  CHECK_EQ(pagesAsked(p), "20 ");
  p.up(7);
  p.up(8);
  p.run(500);
  CHECK_EQ(pagesAsked(p), "20 ");
  CHECK_EQ(p.display.page(), FLOW_PAGE);
  CHECK_EQ(storedFlow(p), "03 00 01 02");
  p.press(8, 100);
  p.run(100);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
}

SCENARIO("pairs: a third switch whose press still waited goes with the pair") {
  Pedal p;
  storeEightScenes(p);
  p.boot();
  // 8 waits for 7; before its 50 ms are over, 1+2 come down.
  p.down(8);
  p.run(20);
  p.down(1);
  p.down(2);
  p.run(300);
  p.up(1);
  p.up(2);
  p.up(8);
  p.run(200);
  CHECK_EQ(p.state().bank, 15);
  CHECK_EQ(p.din(), "");
  CHECK_EQ(p.state().hasActivePreset, 0);
  // The same with 3 waiting for 2 when 7+8 come down.
  p.mark();
  p.down(3);
  p.run(20);
  p.down(7);
  p.down(8);
  p.run(200);
  p.up(3);
  p.up(7);
  p.up(8);
  p.run(200);
  CHECK_EQ(p.din(), "");
  CHECK_EQ(pagesAsked(p), "20 ");
}

SCENARIO("flow: a pedal without a flow has Presets alone, and a 7+8 tap opens the editor") {
  Pedal p;
  storeEightScenes(p);
  p.boot();
  CHECK_EQ(std::string((const char *)p.fram() + layout::FLOW_FORMAT, 4), "TFL1");
  CHECK_EQ(storedFlow(p), "01 00");
  // Nowhere to go: no button is lit on main, and 5+6 does nothing.
  p.pressPair(5, 6);
  p.run(100);
  CHECK_EQ(pagesAsked(p), "");
  p.pressPair(7, 8);
  p.run(100);
  CHECK_EQ(p.display.page(), FLOW_PAGE);
  CHECK_EQ(blocks(p), "PRESETS []");
  CHECK_EQ(p.display.text("hint"), "PICK WHAT COMES NEXT");
  CHECK_EQ(p.display.attr("undoT.txt"), "\"5+6 UNDO\"");
  CHECK_EQ(p.display.attr("doneT.txt"), "\"7+8 DONE\"");
  CHECK(!p.display.visible("b2"));
  CHECK(!p.display.visible("b7"));
  CHECK_EQ(p.din(), "");
  p.press(8); // DONE
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  enterLoopsMode(p);
}

SCENARIO("flow: built by foot and by touch, with repeats; 7+8 and 5+6 step through it") {
  Pedal p;
  storeEightScenes(p);
  p.boot();
  openEditor(p);
  CHECK_EQ(p.display.page(), FLOW_PAGE);
  p.press(2); // LOOPS
  CHECK_EQ(blocks(p), "PRESETS LOOPS []");
  CHECK_EQ(storedFlow(p), "02 00 01");
  p.touch(FLOW_FS0); // PRESETS, by its tile
  p.press(6);        // VIEW 3
  CHECK_EQ(blocks(p), "PRESETS LOOPS PRESETS VIEW 3 []");
  CHECK_EQ(storedFlow(p), "04 00 01 00 05");
  p.mark();
  p.press(8); // DONE: the view at the pedal's place
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  CHECK_EQ(p.state().flowPosition, 0);
  CHECK_EQ(p.din(), "");
  // Forward, round the flow.
  p.pressPair(7, 8);
  p.run(100);
  CHECK_EQ(p.display.page(), PERF_LOOPS_PAGE);
  p.pressPair(7, 8);
  p.run(100);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  CHECK_EQ(p.state().flowPosition, 2);
  // The second Presets: View 3 is next, and its button is lit.
  // The place is kept across a power cycle.
  p.powerCycle();
  CHECK_EQ(p.state().flowPosition, 2);
  p.pressPair(7, 8);
  p.run(100);
  CHECK_EQ(p.state().footswitchMode, VIEW_3_MODE);
  p.pressPair(7, 8);
  p.run(100);
  CHECK_EQ(p.state().flowPosition, 0);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  // Back: from the first to the last, and on.
  p.pressPair(5, 6);
  p.run(100);
  CHECK_EQ(p.state().footswitchMode, VIEW_3_MODE);
  p.pressPair(5, 6);
  p.run(100);
  CHECK_EQ(p.state().flowPosition, 2);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  p.pressPair(5, 6);
  p.run(100);
  CHECK_EQ(p.display.page(), PERF_LOOPS_PAGE);
  // 5+6 held a second: Presets, the first block; its release is no tap.
  p.pressPair(5, 6, 1100);
  p.run(100);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  CHECK_EQ(p.state().flowPosition, 0);
  CHECK_EQ(p.din(), "");
  CHECK_EQ(p.loops(), "000000000");
}

SCENARIO("flow: a full flow of 8, a touched block replaced, undo and CLEAR") {
  Pedal p;
  p.boot();
  openEditor(p);
  for (int sw : {2, 3, 4, 5, 6, 1, 2}) {
    p.press(sw, 100);
  }
  CHECK_EQ(storedFlow(p), "08 00 01 02 03 04 05 00 01");
  CHECK_EQ(blocks(p), "PRESETS LOOPS RACK VIEW 1 VIEW 2 VIEW 3 PRESETS LOOPS");
  CHECK_EQ(p.display.text("hint"), "FULL: TOUCH A BLOCK");
  // Full, and no block touched: a pick does nothing.
  p.press(3, 100);
  CHECK_EQ(storedFlow(p), "08 00 01 02 03 04 05 00 01");
  // A touched block is the one the pick replaces; then none is selected.
  p.touch(FLOW_B0 + 3);
  CHECK_EQ(blocks(p), "PRESETS LOOPS RACK [VIEW 1] VIEW 2 VIEW 3 PRESETS LOOPS");
  CHECK_EQ(p.display.text("hint"), "PICK ANOTHER VIEW FOR IT");
  p.touch(FLOW_FS2);
  CHECK_EQ(storedFlow(p), "08 00 01 02 02 04 05 00 01");
  CHECK_EQ(blocks(p), "PRESETS LOOPS RACK RACK VIEW 2 VIEW 3 PRESETS LOOPS");
  // The first block is Presets for good.
  p.touch(FLOW_B0);
  p.press(2, 100);
  CHECK_EQ(storedFlow(p), "08 00 01 02 02 04 05 00 01");
  // 5+6: the last block goes.
  p.pressPair(5, 6);
  p.pressPair(5, 6);
  CHECK_EQ(storedFlow(p), "06 00 01 02 02 04 05");
  CHECK_EQ(blocks(p), "PRESETS LOOPS RACK RACK VIEW 2 VIEW 3 []");
  // With room again, a touched block is replaced and the next pick is added.
  p.touch(FLOW_B0 + 1);
  p.press(4, 100);
  p.press(1, 100);
  CHECK_EQ(storedFlow(p), "07 00 03 02 02 04 05 00");
  // CLEAR by switch 7, and undo never takes the first block.
  p.press(7, 100);
  CHECK_EQ(storedFlow(p), "01 00");
  CHECK_EQ(blocks(p), "PRESETS []");
  p.pressPair(5, 6);
  CHECK_EQ(storedFlow(p), "01 00");
  CHECK_EQ(p.display.page(), FLOW_PAGE);
  p.touch(FLOW_FS1);
  p.touch(FLOW_FS6); // CLEAR by its tile
  CHECK_EQ(storedFlow(p), "01 00");
}

SCENARIO("flow: DONE by switch 8, by its tile and by 7+8; no switch does anything else meanwhile") {
  Pedal p;
  storeEightScenes(p);
  storeFlow(p, {PRESETS_MODE, LOOPS_MODE});
  p.boot();
  p.pressPair(7, 8);
  p.run(100);
  CHECK_EQ(p.state().flowPosition, 1);
  for (int way = 0; way < 3; way++) {
    p.mark();
    openEditor(p);
    CHECK_EQ(p.display.page(), FLOW_PAGE);
    // Letting go of the hold did nothing: still Loops behind the editor.
    CHECK_EQ(p.state().footswitchMode, LOOPS_MODE);
    if (way == 0) {
      p.press(8, 100);
    } else if (way == 1) {
      p.touch(FLOW_FS7);
    } else {
      p.pressPair(7, 8, 100);
    }
    p.run(100);
    // Back in the view at the pedal's place, and 7+8 was no tap.
    CHECK_EQ(p.display.page(), PERF_LOOPS_PAGE);
    CHECK_EQ(p.state().flowPosition, 1);
    CHECK_EQ(pagesAsked(p), "20 13 ");
  }
  // The hint of a view page, touched: the display opens the editor itself.
  p.mark();
  p.open(FLOW_PAGE);
  CHECK_EQ(blocks(p), "PRESETS LOOPS []");
  CHECK_EQ(p.display.attr("doneT.txt"), "\"7+8 DONE\"");
  p.press(3, 100);
  CHECK_EQ(storedFlow(p), "03 00 01 02");
  p.pressPair(5, 6); // undo
  CHECK_EQ(storedFlow(p), "02 00 01");
  p.pressPair(7, 8, 100);
  p.run(100);
  CHECK_EQ(p.display.page(), PERF_LOOPS_PAGE);
  CHECK_EQ(pagesAsked(p), "13 ");
  // In the editor every switch is a tile: no preset, loop or bank step, by
  // one switch, by a long press or by two together.
  openEditor(p);
  p.mark();
  p.press(1, 700);
  p.pressPair(1, 2, 100);
  p.pressPair(2, 3, 600);
  p.press(4, 100);
  p.pressPair(6, 7, 100);
  CHECK_EQ(p.din(), "");
  CHECK_EQ(p.loops(), "000000000");
  CHECK_EQ(p.state().bank, 0);
  CHECK_EQ(p.state().hasActivePreset, 0);
  CHECK_EQ(p.display.page(), FLOW_PAGE);
  // Each press picked its tile; 6+7 was VIEW 3 and then CLEAR.
  CHECK_EQ(storedFlow(p), "01 00");
  p.press(3, 100);
  CHECK_EQ(storedFlow(p), "02 00 02");
  // Another page shows: the editor is over, the switches are themselves.
  p.open(MENU_PAGE);
  p.press(4);
  CHECK_EQ(storedFlow(p), "02 00 02");
}

SCENARIO("flow: the place follows a view reached another way; a view not in the flow") {
  Pedal p;
  storeEightScenes(p);
  p.storePreset(3, makePreset("TO RACK", {modeMsg(PRESS, RACK_MODE)}));
  p.storePreset(7, makePreset("TO V1", {modeMsg(PRESS, VIEW_1_MODE)}));
  storeFlow(p, {PRESETS_MODE, LOOPS_MODE, PRESETS_MODE, RACK_MODE, VIEW_2_MODE});
  p.boot();
  enterRackMode(p);
  CHECK_EQ(p.state().flowPosition, 3);
  toPresets(p);
  // Presets is in the flow twice: its first place.
  CHECK_EQ(p.state().flowPosition, 0);
  p.press(4); // a View message
  p.run(100);
  CHECK_EQ(p.state().flowPosition, 3);
  // The user view page, shown by the display itself: the first user view
  // of the flow.
  p.open(PERF_USER_PAGE);
  CHECK_EQ(p.state().footswitchMode, VIEW_2_MODE);
  CHECK_EQ(p.state().flowPosition, 4);
  CHECK_EQ(p.display.text("viewT"), "VIEW 2");
  // View 1 is not in the flow: a View message goes there, the place stays,
  // and 7+8 goes on from it.
  toPresets(p);
  CHECK_EQ(p.state().flowPosition, 0);
  p.press(8);
  p.run(100);
  CHECK_EQ(p.state().footswitchMode, VIEW_1_MODE);
  CHECK_EQ(p.state().flowPosition, 0);
  CHECK_EQ(p.display.text("viewT"), "VIEW 1");
  p.pressPair(7, 8);
  p.run(100);
  CHECK_EQ(p.display.page(), PERF_LOOPS_PAGE);
  CHECK_EQ(p.state().flowPosition, 1);
}

SCENARIO("flow: the Next view function, with pairs on and off; the editor by touch") {
  Pedal p;
  p.factory();
  storeEightScenes(p);
  p.storeSlot(0, 0, LINK_FUNCTION, FUNCTION_NEXT_VIEW);
  p.boot();
  enterViews(p);
  // A flow of one: the function sets it up.
  CHECK_EQ(p.display.text("fs0"), "SET UP");
  p.press(1, 100);
  p.run(100);
  CHECK_EQ(p.display.page(), FLOW_PAGE);
  p.press(4, 100); // VIEW 1
  p.press(8, 100);
  p.run(100);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  p.pressPair(7, 8);
  p.run(100);
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
  CHECK_EQ(p.display.text("fs0"), "PRESETS");
  // Pairs off: 7+8 are two switches, the function still steps, and the
  // editor opens from the display (the menu's tile, the hint).
  p.open(DEVICE_PAGE);
  p.touch(DEVICE_PAIRS);
  p.home();
  p.pressPair(7, 8, 1200);
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
  p.press(1, 100);
  p.run(100);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  p.open(MENU_PAGE);
  p.open(FLOW_PAGE); // the VIEW FLOW tile of the menu
  CHECK_EQ(blocks(p), "PRESETS VIEW 1 []");
  CHECK_EQ(p.display.attr("undoT.txt"), "\"\"");
  CHECK_EQ(p.display.attr("doneT.txt"), "\"\"");
  p.touch(FLOW_FS1);
  CHECK_EQ(storedFlow(p), "03 00 03 01");
  p.mark();
  p.press(8, 100); // DONE at once, no wait for 7
  p.run(100);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  CHECK_EQ(p.din(), "");
}

SCENARIO("flow: a FRAM without a flow, or with one that can't be, starts with Presets") {
  for (int which = 0; which < 5; which++) {
    static Pedal *pedal = new Pedal();
    Pedal &p = *pedal;
    p.powerOff();
    memset(p.fram(), 0, sim::Fram::SIZE);
    // As firmware 1.1 left the state, with the byte that is the place now.
    memcpy(p.fram() + layout::STATE_FORMAT, "TCS1", 4);
    p.fram()[layout::STATE + 40] = 5;
    if (which == 1) {
      storeFlow(p, {});
    } else if (which == 2) {
      storeFlow(p, {LOOPS_MODE, PRESETS_MODE});
    } else if (which == 3) {
      storeFlow(p, {PRESETS_MODE, FOOTSWITCH_MODE_COUNT});
    } else if (which == 4) {
      storeFlow(p, {PRESETS_MODE, LOOPS_MODE});
      p.fram()[layout::FLOW] = 9;
    }
    p.boot();
    CHECK_EQ(storedFlow(p), "01 00");
    CHECK_EQ(p.state().flowPosition, 0);
    CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
    if (which == 4) {
      delete pedal;
    }
  }
}

SCENARIO("flow: an older display without page flow: the pedal falls back to main") {
  Pedal p;
  storeEightScenes(p);
  p.display.olderProject = true;
  p.display.pageCount = 20;
  p.boot();
  p.pressPair(7, 8);
  p.run(700);
  CHECK_EQ(pagesAsked(p), "20 0 ");
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  // The editor is not open behind the display's back: a switch is a preset.
  p.mark();
  p.press(4);
  CHECK_EQ(p.din(), sceneCc(4));
  CHECK_EQ(storedFlow(p), "01 00");
  p.pressPair(7, 8, 1200);
  p.run(700);
  p.mark();
  p.press(4);
  CHECK_EQ(p.din(), sceneCc(4));
  CHECK_EQ(p.display.page(), MAIN_PAGE);
}
