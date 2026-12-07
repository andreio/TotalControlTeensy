// A preset linked to a loop or a rack preset (CONTRACT-LINKS 3.2, 11.2.6).

#include "fixtures.h"

static void storeLinkedBank(Pedal &p) {
  p.storeLoopName(2, "DRIVE");
  p.storeRackPreset(5, "CRUNCH", "110000000");
  // A: the loop L3. B: rack preset 005. C: L5, momentary. D: a Scene.
  p.storePreset(0, makePreset("OD", {cc(PRESS, 1, 50, 127),
                                     cc(SECOND_PRESS, 1, 50, 0),
                                     cc(RELEASE, 1, 51, 1)}));
  p.storeLink(0, LINK_LOOP, 2);
  p.storePreset(1, makePreset("AMP", {cc(PRESS, 1, 52, 127),
                                      cc(SECOND_PRESS, 1, 52, 0)}));
  p.storeLink(1, LINK_RACK, 5);
  p.storePreset(2, makePreset("SOLO", {cc(PRESS, 1, 53, 127),
                                       cc(SECOND_PRESS, 1, 53, 0),
                                       cc(RELEASE, 1, 54, 1)}));
  p.storeLink(2, LINK_LOOP, 4, true);
  p.storePreset(3, makePreset("SCENE", {loopsMsg(PRESS, "000000010"),
                                        cc(ON_LEAVE, 1, 60, 1)}));
  p.storePreset(4, makePreset("NONAME", {}));
  p.storeLink(4, LINK_RACK, 12);
}

SCENARIO("links: the tiles on main show the target, in its kind's look") {
  Pedal p;
  p.factory();
  storeLinkedBank(p);
  p.boot();
  CHECK_EQ(p.display.text("loop0"), "DRIVE");
  CHECK_EQ(p.display.attr("loop0.picc"), std::to_string(PIC_MAIN_LOOP));
  CHECK_EQ(p.display.text("loop1"), "CRUNCH");
  CHECK_EQ(p.display.attr("loop1.picc"), std::to_string(PIC_MAIN_RACK));
  CHECK_EQ(p.display.text("loop2"), "L5");
  CHECK_EQ(p.display.text("loop3"), "SCENE");
  CHECK_EQ(p.display.attr("loop3.picc"), std::to_string(PIC_GEN_MAIN_SHEET_NORMAL));
  // A rack preset without a name shows its number.
  CHECK_EQ(p.display.text("loop4"), "012");
  // A loop toggled by hand lights the tile that stands for it.
  p.touch(MAIN_R2);
  CHECK_EQ(p.display.attr("loop0.picc"), std::to_string(PIC_MAIN_LOOP_LIT));
  p.touch(MAIN_R2);
  CHECK_EQ(p.display.attr("loop0.picc"), std::to_string(PIC_MAIN_LOOP));
}

SCENARIO("links: a loop link toggles its loop and sends Press or 2nd Press") {
  Pedal p;
  p.factory();
  storeLinkedBank(p);
  p.boot();
  p.press(4); // the Scene: S1 on
  p.mark();
  p.press(1);
  CHECK_EQ(p.loops(), "001000010");
  // Its Press messages, the rack's pair, and on the release its Release.
  CHECK_EQ(p.din(), "B0 32 7F, " + rackPair("001000010") + ", B0 33 01");
  CHECK_EQ(p.display.attr("loop0.picc"), std::to_string(PIC_MAIN_LOOP_LIT));
  // It is never the active preset: the Scene stays, lit, and sends no On
  // Leave.
  CHECK_EQ(p.state().hasActivePreset, 1);
  CHECK_EQ(p.state().activePreset, 3);
  CHECK_EQ(p.display.attr("loop3.picc"), std::to_string(PIC_GEN_MAIN_SHEET_LIT));
  p.mark();
  p.press(1);
  CHECK_EQ(p.loops(), "000000010");
  CHECK_EQ(p.din(), "B0 32 00, " + rackPair("000000010"));
  CHECK_EQ(p.display.attr("loop0.picc"), std::to_string(PIC_MAIN_LOOP));
  CHECK_EQ(p.state().activePreset, 3);
}

SCENARIO("links: Press or 2nd Press goes by the state the target gets") {
  Pedal p;
  p.factory();
  storeLinkedBank(p);
  p.boot();
  p.touch(MAIN_R2); // L3 on by hand
  p.mark();
  p.press(1); // the link turns it off
  CHECK_EQ(p.loops(), "000000000");
  CHECK_EQ(p.din(), "B0 32 00, " + rackPair("000000000"));
}

SCENARIO("links: a rack link toggles its rack preset") {
  Pedal p;
  p.factory();
  storeLinkedBank(p);
  p.boot();
  p.touch(MAIN_R6); // L7 on by hand: what the toggle goes back to
  p.mark();
  p.press(2);
  CHECK_EQ(p.loops(), "110000000");
  CHECK_EQ(p.state().rackToggle, 6);
  CHECK_EQ(p.din(), "B0 34 7F, " + rackPair("110000000"));
  CHECK_EQ(p.display.attr("loop1.picc"), std::to_string(PIC_MAIN_RACK_LIT));
  CHECK_EQ(p.state().hasActivePreset, 0);
  p.mark();
  p.press(2);
  CHECK_EQ(p.loops(), "000000100");
  CHECK_EQ(p.state().rackToggle, 0);
  CHECK_EQ(p.din(), "B0 34 00, " + rackPair("000000100"));
  CHECK_EQ(p.display.attr("loop1.picc"), std::to_string(PIC_MAIN_RACK));
}

SCENARIO("links: a momentary link toggles back on the release") {
  Pedal p;
  p.factory();
  storeLinkedBank(p);
  p.boot();
  p.down(3);
  p.run(700); // longer than a long press
  CHECK_EQ(p.loops(), "000010000");
  CHECK_EQ(p.din(), "B0 35 7F, " + rackPair("000010000"));
  CHECK_EQ(p.display.attr("loop2.picc"), std::to_string(PIC_MAIN_LOOP_LIT));
  p.mark();
  p.up(3);
  p.run(100);
  CHECK_EQ(p.loops(), "000000000");
  // 2nd Press for the way back; its Release messages have no place.
  CHECK_EQ(p.din(), "B0 35 00, " + rackPair("000000000"));
  CHECK_EQ(p.display.attr("loop2.picc"), std::to_string(PIC_MAIN_LOOP));
  CHECK_EQ(p.state().hasActivePreset, 0);
}

SCENARIO("links: a Scene that changes the target darkens the linked tile") {
  Pedal p;
  p.factory();
  storeLinkedBank(p);
  p.boot();
  p.press(1);
  p.press(2);
  CHECK_EQ(p.display.attr("loop1.picc"), std::to_string(PIC_MAIN_RACK_LIT));
  p.press(4); // the Scene: only S1 stays
  CHECK_EQ(p.loops(), "000000010");
  CHECK_EQ(p.state().rackToggle, 0);
  CHECK_EQ(p.display.attr("loop0.picc"), std::to_string(PIC_MAIN_LOOP));
  CHECK_EQ(p.display.attr("loop1.picc"), std::to_string(PIC_MAIN_RACK));
}

SCENARIO("links: a momentary link leaves its loop alone if something else changed it") {
  Pedal p;
  p.factory();
  storeLinkedBank(p);
  p.boot();
  p.down(3); // SOLO: L5 on while held
  p.run(100);
  CHECK_EQ(p.loops(), "000010000");
  p.press(4); // the Scene, meanwhile: only S1
  CHECK_EQ(p.loops(), "000000010");
  p.mark();
  p.up(3);
  p.run(100);
  // Not toggled on again, and no messages: there is nothing to put back.
  CHECK_EQ(p.loops(), "000000010");
  CHECK_EQ(p.din(), "");
  // Changed and changed back by hand: it is as the press left it, so the
  // release puts it back.
  p.down(3);
  p.run(100);
  p.touch(MAIN_R4);
  p.touch(MAIN_R4);
  CHECK_EQ(p.loops(), "000010010");
  p.mark();
  p.up(3);
  p.run(100);
  CHECK_EQ(p.loops(), "000000010");
  CHECK_EQ(p.din(), "B0 35 00, " + rackPair("000000010"));
}

SCENARIO("links: a momentary link on a loop that is on turns it off, then on again") {
  Pedal p;
  p.factory();
  storeLinkedBank(p);
  p.boot();
  p.touch(MAIN_R4);
  p.mark();
  p.down(3);
  p.run(100);
  CHECK_EQ(p.loops(), "000000000");
  CHECK_EQ(p.din(), "B0 35 00, " + rackPair("000000000"));
  p.mark();
  p.up(3);
  p.run(100);
  // Back to what it was before the press.
  CHECK_EQ(p.loops(), "000010000");
  CHECK_EQ(p.din(), "B0 35 7F, " + rackPair("000010000"));
}

SCENARIO("links: a momentary rack link puts the loops back, unless the toggle ended meanwhile") {
  Pedal p;
  p.factory();
  p.storeRackPreset(5, "CRUNCH", "110000000");
  p.storePreset(0, makePreset("AMP", {cc(PRESS, 1, 52, 127), cc(SECOND_PRESS, 1, 52, 0)}));
  p.storeLink(0, LINK_RACK, 5, true);
  p.boot();
  p.touch(MAIN_R6);
  p.mark();
  p.down(1);
  p.run(100);
  CHECK_EQ(p.loops(), "110000000");
  p.up(1);
  p.run(100);
  CHECK_EQ(p.loops(), "000000100");
  CHECK_EQ(p.din(), "B0 34 7F, " + rackPair("110000000") + ", B0 34 00, " +
                        rackPair("000000100"));
  // A loop changed by hand while it is held ends the toggle: the release
  // leaves the loops as they are.
  p.down(1);
  p.run(100);
  p.touch(MAIN_R3);
  CHECK_EQ(p.state().rackToggle, 0);
  p.mark();
  p.up(1);
  p.run(100);
  CHECK_EQ(p.loops(), "110100000");
  CHECK_EQ(p.din(), "");
}
