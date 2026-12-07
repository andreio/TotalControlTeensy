// What a preset does when its switch is pressed: the actions, Scenes, On/Off
// presets, utility presets (CONTRACT 3, CONTRACT-LINKS 11.2.1, 11.2.2).

#include "fixtures.h"

SCENARIO("presets: Press, then Release on a short press") {
  Pedal p;
  p.storePreset(0, makePreset("A", {cc(PRESS, 1, 20, 1), cc(RELEASE, 1, 21, 2)}));
  p.boot();
  p.down(1);
  p.run(100);
  CHECK_EQ(p.din(), "B0 14 01");
  p.up(1);
  p.run(100);
  CHECK_EQ(p.din(), "B0 14 01, B0 15 02");
}

SCENARIO("presets: Long Press and Long Press Release, and Release when short") {
  Pedal p;
  p.storePreset(0, makePreset("A", {cc(PRESS, 1, 20, 1), cc(RELEASE, 1, 21, 2),
                                    cc(LONG_PRESS, 1, 22, 3),
                                    cc(LONG_PRESS_RELEASE, 1, 23, 4)}));
  p.boot();
  p.down(1);
  p.run(400);
  CHECK_EQ(p.din(), "B0 14 01");
  p.run(200);
  CHECK_EQ(p.din(), "B0 14 01, B0 16 03");
  p.up(1);
  p.run(100);
  // After a long press the Release messages stay in.
  CHECK_EQ(p.din(), "B0 14 01, B0 16 03, B0 17 04");
  p.mark();
  p.press(1, 200);
  CHECK_EQ(p.din(), "B0 14 01, B0 15 02");
}

SCENARIO("presets: Double Tap, and only presets that use it wait") {
  Pedal p;
  p.storePreset(3, makePreset("TAPS", {cc(PRESS, 1, 20, 1), cc(RELEASE, 1, 21, 2),
                                       cc(DOUBLE_TAP, 1, 22, 3)}));
  p.storePreset(1, makePreset("PLAIN", {cc(PRESS, 1, 30, 1)}));
  p.boot();
  CHECK_EQ(p.settings().doubleTapMs, 300);
  // One press: it counts when the wait is over, with its release after it.
  double start = p.ms();
  p.press(4);
  p.run(200);
  CHECK_EQ(p.din(), "");
  p.run(100);
  CHECK_EQ(p.din(), "B0 14 01, B0 15 02");
  CHECK_BETWEEN(firstDinAfter(p, start), 309, 312);
  CHECK_EQ(p.state().activePreset, 3);
  // Two presses in time: the Double Tap messages only, and nothing on the
  // second release.
  p.mark();
  p.press(4);
  p.press(4);
  p.run(500);
  CHECK_EQ(p.din(), "B0 16 03");
  // Held through the wait: Press when it is over, Release when let go.
  p.mark();
  p.down(4);
  p.run(400);
  CHECK_EQ(p.din(), "B0 14 01");
  p.up(4);
  p.run(100);
  CHECK_EQ(p.din(), "B0 14 01, B0 15 02");
  // A preset without Double Tap messages has no wait.
  p.mark();
  start = p.ms();
  p.down(2);
  p.run(100);
  CHECK_BETWEEN(firstDinAfter(p, start), 59, 61.5);
  p.up(2);
  p.run(100);
}

SCENARIO("presets: a Scene becomes the active preset and is lit") {
  Pedal p;
  storeEightScenes(p);
  p.boot();
  CHECK_EQ(p.state().hasActivePreset, 0);
  p.press(3);
  CHECK_EQ(p.state().hasActivePreset, 1);
  CHECK_EQ(p.state().activePreset, 2);
  CHECK_EQ(p.display.attr("loop2.picc"), "3");
  p.press(1);
  CHECK_EQ(p.state().activePreset, 0);
  CHECK_EQ(p.display.attr("loop0.picc"), "3");
  CHECK_EQ(p.display.attr("loop2.picc"), "2");
}

SCENARIO("presets: a Scene sets its loops, and one without loop messages clears them") {
  Pedal p;
  p.storePreset(0, makePreset("LOOPS", {loopsMsg(PRESS, "1010-----")}));
  p.storePreset(1, makePreset("CC", {cc(PRESS, 1, 20, 1)}));
  p.boot();
  p.touch(MAIN_R4); // L5 on by hand
  p.mark();
  p.press(1);
  // L5 is kept: the message says nothing about it.
  CHECK_EQ(p.loops(), "101010000");
  CHECK_EQ(p.din(), rackPair("101010000"));
  CHECK_EQ(p.display.attr("r0.picc"), "3");
  CHECK_EQ(p.display.attr("r1.picc"), "2");
  p.mark();
  p.press(2);
  // The CC first, then the rack's pair.
  CHECK_EQ(p.loops(), "000000000");
  CHECK_EQ(p.din(), "B0 14 01, " + rackPair("000000000"));
}

SCENARIO("presets: an On/Off preset turns on and off, and sends 2nd Press") {
  Pedal p;
  p.factory();
  p.storePreset(0, makePreset("SCENE", {loopsMsg(PRESS, "110000000")}));
  p.storePreset(1,
                makePreset("BOOST", {loopsMsg(PRESS, "-0--1----"),
                                     cc(PRESS, 1, 20, 127),
                                     cc(SECOND_PRESS, 1, 20, 0),
                                     cc(RELEASE, 1, 21, 5)},
                           "BOOST ON"),
                true);
  p.boot();
  p.press(1);
  CHECK_EQ(p.loops(), "110000000");
  p.mark();
  p.press(2);
  CHECK_EQ(p.loops(), "100010000");
  CHECK_EQ(p.din(), "B0 14 7F, " + rackPair("100010000") + ", B0 15 05");
  // It is on beside the Scene, which stays the active preset and stays lit.
  CHECK_EQ(p.state().hasActivePreset, 1);
  CHECK_EQ(p.state().activePreset, 0);
  CHECK_EQ(p.display.attr("loop0.picc"), "3");
  CHECK_EQ(p.display.attr("loop1.picc"), "3");
  CHECK_EQ(p.display.text("loop1"), "BOOST ON");
  // Off: its loops go back, 2nd Press goes out, and no Release.
  p.mark();
  p.press(2);
  CHECK_EQ(p.loops(), "110000000");
  CHECK_EQ(p.din(), "B0 14 00, " + rackPair("110000000"));
  CHECK_EQ(p.display.attr("loop1.picc"), "2");
  CHECK_EQ(p.display.text("loop1"), "BOOST");
  CHECK_EQ(p.display.attr("loop0.picc"), "3");
  CHECK_EQ(p.state().activePreset, 0);
}

SCENARIO("presets: an On/Off preset goes dark when a Scene takes its loops") {
  Pedal p;
  p.factory();
  p.storePreset(0, makePreset("SCENE", {loopsMsg(PRESS, "110000000")}));
  p.storePreset(1, makePreset("BOOST", {loopsMsg(PRESS, "----1----"),
                                        cc(SECOND_PRESS, 1, 20, 0)}),
                true);
  p.boot();
  p.press(2);
  CHECK_EQ(p.display.attr("loop1.picc"), "3");
  p.mark();
  p.press(1);
  // The Scene sets all nine loops: the overlay is over, without its 2nd
  // Press.
  CHECK_EQ(p.loops(), "110000000");
  CHECK_EQ(p.display.attr("loop1.picc"), "2");
  CHECK_EQ(p.din(), rackPair("110000000"));
}

SCENARIO("presets: On Leave goes out when another Scene is chosen, not before") {
  Pedal p;
  p.factory();
  p.storePreset(0, makePreset("A", {cc(PRESS, 1, 20, 1), cc(ON_LEAVE, 1, 21, 9)}));
  p.storePreset(1, makePreset("B", {cc(PRESS, 1, 30, 1)}));
  p.storePreset(2, makePreset("ONOFF", {cc(PRESS, 1, 40, 1),
                                        cc(ON_LEAVE, 1, 41, 9)}),
                true);
  p.storePreset(3, makePreset("UTIL", {bankMsg(PRESS, BANK_OPTION_UP)}));
  p.boot();
  p.press(1);
  p.press(1); // itself again
  CHECK_EQ(p.din(), "B0 14 01, B0 14 01");
  // An On/Off preset and a utility preset leave the Scene active.
  p.mark();
  p.press(3);
  p.press(3);
  p.press(4);
  CHECK_EQ(p.din(), "B0 28 01");
  CHECK_EQ(p.state().bank, 1);
  CHECK_EQ(p.state().activePreset, 0);
  // A bank change alone doesn't count either.
  p.pressPair(1, 2);
  CHECK_EQ(p.state().bank, 0);
  CHECK_EQ(p.din(), "B0 28 01");
  // Another Scene: A's On Leave first.
  p.mark();
  p.press(2);
  CHECK_EQ(p.din(), "B0 15 09, B0 1E 01");
  CHECK_EQ(p.state().activePreset, 1);
}

SCENARIO("presets: a utility preset leaves the loops and the active preset alone") {
  Pedal p;
  p.storePreset(0, makePreset("SCENE", {loopsMsg(PRESS, "110000000")}));
  p.storePreset(1, makePreset("BANK+", {bankMsg(PRESS, BANK_OPTION_UP),
                                        delayMsg(PRESS, 5)}));
  p.storePreset(2, makePreset("EMPTY", {}));
  p.storePreset(3, makePreset("OFF", {cc(NONE_ACTION, 1, 20, 1)}));
  p.boot();
  p.press(1);
  p.mark();
  p.press(2, 100);
  CHECK_EQ(p.state().bank, 1);
  CHECK_EQ(p.loops(), "110000000");
  CHECK_EQ(p.state().hasActivePreset, 1);
  CHECK_EQ(p.state().activePreset, 0);
  CHECK_EQ(p.din(), "");
  p.pressPair(1, 2);
  CHECK_EQ(p.state().bank, 0);
}

SCENARIO("presets: a preset with no messages is a Scene with all loops off") {
  Pedal p;
  p.storePreset(0, makePreset("SCENE", {loopsMsg(PRESS, "110000000"),
                                        cc(ON_LEAVE, 1, 20, 1)}));
  p.storePreset(2, makePreset("EMPTY", {}));
  p.boot();
  p.press(1);
  p.mark();
  p.press(3);
  // As in firmware 1.1: it becomes the active preset, its tile lights, the
  // loops go off. The Scene before it is left.
  CHECK_EQ(p.loops(), "000000000");
  CHECK_EQ(p.state().hasActivePreset, 1);
  CHECK_EQ(p.state().activePreset, 2);
  CHECK_EQ(p.display.attr("loop2.picc"), "3");
  CHECK_EQ(p.display.attr("loop0.picc"), "2");
  CHECK_EQ(p.display.attr("r0.picc"), "2");
  CHECK_EQ(p.din(), "B0 14 01, " + rackPair("000000000"));
  // Its tile does the same.
  p.press(1);
  p.mark();
  p.touch(MAIN_LOOP2);
  CHECK_EQ(p.state().activePreset, 2);
  CHECK_EQ(p.display.attr("loop2.picc"), "3");
  CHECK_EQ(p.loops(), "000000000");
}

SCENARIO("presets: a tile on main fires like a tap of its switch") {
  Pedal p;
  p.storePreset(0, makePreset("A", {cc(PRESS, 1, 20, 1), cc(RELEASE, 1, 21, 2)}));
  p.boot();
  p.touch(MAIN_LOOP0);
  CHECK_EQ(p.din(), "B0 14 01, B0 15 02");
  CHECK_EQ(p.state().activePreset, 0);
  CHECK_EQ(p.state().hasActivePreset, 1);
}

SCENARIO("presets: a switch pressed in one bank is released in that bank") {
  Pedal p;
  p.storePreset(0, makePreset("A", {cc(PRESS, 1, 20, 1), cc(RELEASE, 1, 21, 2),
                                    bankMsg(PRESS, BANK_OPTION_UP)}));
  p.storePreset(8, makePreset("B", {cc(RELEASE, 1, 31, 2)}));
  p.boot();
  p.press(1, 100);
  CHECK_EQ(p.state().bank, 1);
  CHECK_EQ(p.din(), "B0 14 01, B0 15 02");
}
