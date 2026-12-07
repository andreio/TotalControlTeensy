// Rack mode and the single rack toggle (CONTRACT 3 "Rack toggle").

#include "fixtures.h"

static void storeRackPresets(Pedal &p) {
  p.storeRackPreset(0, "CLEAN", "100000000");
  p.storeRackPreset(1, "CRUNCH", "011000000");
  p.storeRackPreset(2, "LEAD", "011100001");
  p.storeRackPreset(9, "PAGE2", "000000010");
}

SCENARIO("rack: a switch toggles its rack preset, and again puts the loops back") {
  Pedal p;
  storeRackPresets(p);
  p.boot();
  p.touch(MAIN_R6); // L7 on by hand
  enterRackMode(p);
  CHECK_EQ(p.display.text("fs0"), "CLEAN");
  CHECK_EQ(p.display.text("fs3"), "003");
  CHECK_EQ(p.display.text("loopsT"), "7");
  p.mark();
  p.press(2);
  CHECK_EQ(p.loops(), "011000000");
  CHECK_EQ(p.state().rackToggle, 2);
  CHECK_EQ(p.din(), rackPair("011000000"));
  CHECK_EQ(p.display.attr("fs1.picc"), "27");
  CHECK_EQ(p.display.text("loopsT"), "2 3");
  p.mark();
  p.press(2);
  CHECK_EQ(p.loops(), "000000100");
  CHECK_EQ(p.state().rackToggle, 0);
  CHECK_EQ(p.din(), rackPair("000000100"));
  CHECK_EQ(p.display.attr("fs1.picc"), "26");
}

SCENARIO("rack: one toggle at a time, and the loops to go back to stay") {
  Pedal p;
  storeRackPresets(p);
  p.boot();
  p.touch(MAIN_R6);
  enterRackMode(p);
  p.press(1);
  p.press(3);
  CHECK_EQ(p.loops(), "011100001");
  CHECK_EQ(p.state().rackToggle, 3);
  CHECK_EQ(p.display.attr("fs0.picc"), "26");
  CHECK_EQ(p.display.attr("fs2.picc"), "27");
  p.press(3);
  // Back to what was before the first toggle.
  CHECK_EQ(p.loops(), "000000100");
  CHECK_EQ(p.state().rackToggle, 0);
}

SCENARIO("rack: the switches follow the rack page") {
  Pedal p;
  storeRackPresets(p);
  p.boot();
  enterRackMode(p);
  p.touchDown(PERF_RACK_PAGE_P);
  p.touchUp(PERF_RACK_PAGE_P);
  CHECK_EQ(p.state().rackPage, 1);
  CHECK_EQ(p.display.text("pageT"), "008-015");
  CHECK_EQ(p.display.text("fs1"), "PAGE2");
  p.press(2);
  CHECK_EQ(p.loops(), "000000010");
  CHECK_EQ(p.state().rackToggle, 10);
  // The tile on the display does what the switch does.
  p.touch(PERF_RACK_FS1);
  CHECK_EQ(p.loops(), "000000000");
  // The minus button wraps around.
  p.touchDown(PERF_RACK_PAGE_M);
  p.touchUp(PERF_RACK_PAGE_M);
  p.touchDown(PERF_RACK_PAGE_M);
  p.touchUp(PERF_RACK_PAGE_M);
  CHECK_EQ(p.state().rackPage, 15);
}

SCENARIO("rack: a loop changed by hand ends the toggle") {
  Pedal p;
  storeRackPresets(p);
  p.boot();
  enterRackMode(p);
  p.press(2);
  CHECK_EQ(p.state().rackToggle, 2);
  p.open(PERF_LOOPS_PAGE); // Loops mode
  p.press(1);
  CHECK_EQ(p.loops(), "111000000");
  CHECK_EQ(p.state().rackToggle, 0);
  p.open(PERF_RACK_PAGE);
  CHECK_EQ(p.display.page(), PERF_RACK_PAGE);
  CHECK_EQ(p.display.attr("fs1.picc"), "26");
  // The next toggle starts from these loops.
  p.press(1);
  p.press(1);
  CHECK_EQ(p.loops(), "111000000");
}

SCENARIO("rack: a Scene ends a rack toggle that is on, unless it has the same loops") {
  Pedal p;
  storeRackPresets(p);
  p.storePreset(0, makePreset("OTHER", {loopsMsg(PRESS, "000010000")}));
  p.storePreset(1, makePreset("SAME", {loopsMsg(PRESS, "011000000")}));
  p.storePreset(2, makePreset("APPLY", {rackMsg(PRESS, 1)}));
  p.boot();
  enterRackMode(p);
  p.press(2);
  toPresets(p); // Presets
  CHECK_EQ(p.state().rackToggle, 2);
  // Scenes that leave the loops as the rack preset has them: it stays on.
  p.press(2);
  CHECK_EQ(p.state().rackToggle, 2);
  p.press(3);
  CHECK_EQ(p.state().rackToggle, 2);
  p.mark();
  p.press(1);
  CHECK_EQ(p.loops(), "000010000");
  CHECK_EQ(p.state().rackToggle, 0);
  CHECK_EQ(p.din(), rackPair("000010000"));
  // Its "before" is forgotten: the next toggle goes back to the Scene's
  // loops.
  enterRackMode(p);
  CHECK_EQ(p.display.attr("fs1.picc"), "26");
  p.press(1);
  p.press(1);
  CHECK_EQ(p.loops(), "000010000");
}

SCENARIO("rack: a Rack message with Toggle shares the toggle of Rack mode") {
  Pedal p;
  storeRackPresets(p);
  p.storePreset(0, makePreset("TGL", {rackMsg(PRESS, 1, true), cc(PRESS, 1, 20, 1)}));
  p.boot();
  p.touch(MAIN_R6);
  p.mark();
  p.press(1);
  CHECK_EQ(p.loops(), "011000000");
  CHECK_EQ(p.state().rackToggle, 2);
  CHECK_EQ(p.din(), "B0 14 01, " + rackPair("011000000"));
  enterRackMode(p);
  CHECK_EQ(p.display.attr("fs1.picc"), "27");
  p.press(2); // the same rack preset, by its switch: off
  CHECK_EQ(p.loops(), "000000100");
  CHECK_EQ(p.state().rackToggle, 0);
}

SCENARIO("rack: it answers the rack's ping with the loops, on DIN channel 15") {
  Pedal p;
  p.boot();
  p.touch(MAIN_R0);
  p.touch(MAIN_R8);
  p.mark();
  p.midiIn({0xbe, 8, 0});
  CHECK_EQ(p.din(), rackPair("100000001"));
  CHECK_EQ(p.usb(), "");
}

SCENARIO("rack: the loops go to the rack as CC 23 and 24, five and four bits") {
  Pedal p;
  p.boot();
  enterLoopsMode(p);
  p.mark();
  p.press(1);
  CHECK_EQ(p.din(), "BE 17 01, BE 18 00");
  p.mark();
  p.press(6);
  CHECK_EQ(p.din(), "BE 17 01, BE 18 01");
  // Switch 8: S1 on a short press, S2 when held.
  p.mark();
  p.press(8);
  CHECK_EQ(p.loops(), "100001010");
  CHECK_EQ(p.din(), "BE 17 01, BE 18 05");
  p.mark();
  p.down(8);
  p.run(700);
  CHECK_EQ(p.loops(), "100001011");
  p.up(8);
  p.run(100);
  CHECK_EQ(p.loops(), "100001011");
  CHECK_EQ(p.din(), "BE 17 01, BE 18 0D");
  CHECK_EQ(p.display.attr("fs7.picc"), "25");
  CHECK_EQ(p.display.attr("fs7s2.picc"), "25");
}
