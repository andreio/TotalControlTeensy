// Which level of a footswitch pin is "pressed" is found at power-on: the
// level most pins have then is "released". The whole suite runs with both
// wirings (main.cpp); these are the cases of the power-on itself.

#include "fixtures.h"

// boot() with these switches held down through it.
static void bootHolding(Pedal &p, std::initializer_list<int> held) {
  p.powerOff();
  sim::powerCycle();
  for (int sw : held) {
    p.down(sw);
  }
  // (boot() would let go of them: the firmware is started by hand.)
  p.bootKeepingSwitches();
}

SCENARIO("wiring: 7+8 tapped swaps once and leaves the pair") {
  // The owner's case, when the switches read high while pressed: the views
  // kept switching by themselves and no switch worked, until 7 and 8 were
  // held.
  Pedal p;
  storeEightScenes(p);
  storeFlow(p, {PRESETS_MODE, LOOPS_MODE});
  p.boot();
  p.pressPair(7, 8, 150);
  p.run(100);
  CHECK_EQ(pagesAsked(p), "13 ");
  CHECK_EQ(p.state().footswitchMode, LOOPS_MODE);
  // Left alone for ten seconds: no browsing.
  p.run(10000);
  CHECK_EQ(pagesAsked(p), "13 ");
  CHECK_EQ(p.state().footswitchMode, LOOPS_MODE);
  // And single switches work.
  p.press(2);
  CHECK_EQ(p.loops(), "010000000");
  p.pressPair(7, 8, 150);
  p.run(100);
  p.mark();
  p.press(3);
  CHECK_EQ(p.din(), sceneCc(3) + ", " + rackPair("000000000"));
  // A press acts when the switch goes down, not when it comes up.
  p.mark();
  p.down(1);
  p.run(100);
  CHECK_EQ(p.din(), sceneCc(1));
  p.up(1);
  p.run(100);
  CHECK_EQ(p.din(), sceneCc(1));
}

static void heldThroughPowerOn(int held) {
  Pedal p;
  storeEightScenes(p);
  bootHolding(p, {held});
  // Held, it is no press: nothing fired, no pair, no view changed.
  p.run(3000);
  CHECK_EQ(p.din(), "");
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
  CHECK_EQ(p.state().hasActivePreset, 0);
  // The others work meanwhile.
  int other = held == 1 ? 2 : 1;
  p.press(other);
  CHECK_EQ(p.din(), sceneCc(other));
  // Let go, it does nothing; pressed again, it is a press.
  p.mark();
  p.up(held);
  p.run(200);
  CHECK_EQ(p.din(), "");
  p.press(held, 100);
  CHECK_EQ(p.din(), sceneCc(held));
}

SCENARIO("wiring: switch 1 held through power-on doesn't turn the others round") {
  heldThroughPowerOn(1);
}

SCENARIO("wiring: switch 5 held through power-on doesn't turn the others round") {
  heldThroughPowerOn(5);
}

SCENARIO("wiring: switch 8 held through power-on doesn't turn the others round") {
  heldThroughPowerOn(8);
}

SCENARIO("wiring: three switches held through power-on are outvoted") {
  Pedal p;
  storeEightScenes(p);
  storeFlow(p, {PRESETS_MODE, LOOPS_MODE});
  bootHolding(p, {2, 7, 8});
  p.run(3000);
  CHECK_EQ(p.din(), "");
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
  p.press(1);
  CHECK_EQ(p.din(), sceneCc(1));
  p.mark();
  p.up(2);
  p.up(7);
  p.up(8);
  p.run(200);
  CHECK_EQ(p.din(), "");
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
  p.pressPair(7, 8, 150);
  p.run(100);
  CHECK_EQ(p.state().footswitchMode, LOOPS_MODE);
}

SCENARIO("wiring: four switches held through power-on, pressed pulling low") {
  // Four against four can't be told apart: LOW stays "pressed". That is
  // right for switches that pull low, and this scenario is for those only.
  if (simPressedReadsHigh) {
    return;
  }
  Pedal p;
  storeEightScenes(p);
  bootHolding(p, {1, 2, 3, 4});
  p.run(2000);
  CHECK_EQ(p.din(), "");
  p.press(5);
  CHECK_EQ(p.din(), sceneCc(5));
  p.mark();
  for (int sw = 1; sw <= 4; sw++) {
    p.up(sw);
  }
  p.run(200);
  CHECK_EQ(p.din(), "");
  p.press(2);
  CHECK_EQ(p.din(), sceneCc(2));
}

SCENARIO("wiring: 7+8 held opens the editor once and 5+6 held goes to Presets once; nothing repeats") {
  // What went wrong on the owner's pedal, with the pairs as they are now: a
  // pair that was let go must be over, whichever level "pressed" is.
  Pedal p;
  storeEightScenes(p);
  storeFlow(p, {PRESETS_MODE, LOOPS_MODE});
  p.boot();
  p.pressPair(7, 8, 1200);
  p.run(10000);
  CHECK_EQ(pagesAsked(p), "20 ");
  CHECK_EQ(p.display.page(), FLOW_PAGE);
  CHECK_EQ(p.fram()[layout::FLOW], 2);
  p.press(8, 100); // DONE
  p.run(100);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  p.pressPair(7, 8, 150);
  p.run(100);
  CHECK_EQ(p.state().footswitchMode, LOOPS_MODE);
  p.mark();
  p.pressPair(5, 6, 1200);
  p.run(10000);
  CHECK_EQ(pagesAsked(p), "0 ");
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
  // Single switches work after both.
  p.press(4);
  CHECK_EQ(p.din(), sceneCc(4));
  p.mark();
  p.press(1);
  CHECK_EQ(p.din(), sceneCc(1));
}
