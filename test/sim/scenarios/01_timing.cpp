// When a press acts: after the debounce time, and for the bottom row after
// the wait for a neighbour (CONTRACT-LINKS 3.1, 10.2, 11.1.1, 11.2.7).
//
// Times are from the moment the switch closes to the first MIDI byte. The
// debounce is 10 ms and the wait for a neighbour 50 ms; a loop() pass, and
// the reads of the FRAM, add a fraction of a millisecond.

#include "fixtures.h"

static const double DEBOUNCE_MS = 10;
static const double PAIR_MS = 50;
static const double SLACK_MS = 1.5;

static double pressLatency(Pedal &p, int sw, uint32_t holdMs = 200) {
  p.mark();
  double start = p.ms();
  p.down(sw);
  p.run(holdMs);
  p.up(sw);
  p.run(100);
  return firstDinAfter(p, start);
}

SCENARIO("timing: a bouncing contact is one press, a glitch is none") {
  Pedal p;
  storeEightScenes(p);
  p.boot();
  // 4 ms of chatter, then closed.
  double start = p.ms();
  for (int i = 0; i < 4; i++) {
    p.down(4);
    p.run(1);
    p.up(4);
    p.run(1);
  }
  p.down(4);
  p.run(100);
  CHECK_EQ(p.din(), sceneCc(4));
  CHECK_BETWEEN(firstDinAfter(p, start), 8 + DEBOUNCE_MS - 1,
                8 + DEBOUNCE_MS + SLACK_MS);
  // The same when it opens: one release, no second press.
  for (int i = 0; i < 4; i++) {
    p.up(4);
    p.run(1);
    p.down(4);
    p.run(1);
  }
  p.up(4);
  p.run(100);
  CHECK_EQ(p.din(), sceneCc(4));
  // Closed for 5 ms only: less than the debounce time.
  p.mark();
  p.down(2);
  p.run(5);
  p.up(2);
  p.run(100);
  CHECK_EQ(p.din(), "");
}

SCENARIO("timing: a long press acts when the long-press time is over") {
  Pedal p;
  p.storePreset(0, makePreset("A", {cc(LONG_PRESS, 1, 30, 1)}));
  p.boot();
  CHECK_EQ(p.settings().longPressMs, 500);
  double start = p.ms();
  p.down(1);
  p.run(700);
  CHECK_EQ(p.din(), "B0 1E 01");
  CHECK_BETWEEN(firstDinAfter(p, start), DEBOUNCE_MS + 500 - 1,
                DEBOUNCE_MS + 500 + SLACK_MS);
}

SCENARIO("timing: a press with a busy display and FRAM still leaves in time") {
  // A preset of another bank on a user view is read from the FRAM on every
  // press; the page is redrawn after it.
  Pedal p;
  p.factory();
  storeEightScenes(p, 5);
  p.storeSlot(0, 3, LINK_PRESET, 5 * 8 + 2);
  p.boot();
  enterViews(p);
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
  double latency = pressLatency(p, 4);
  CHECK_EQ(p.din(), sceneCc(3));
  CHECK_BETWEEN(latency, DEBOUNCE_MS - 1, DEBOUNCE_MS + 8);
  CHECK_EQ(sim::display.blockedMicros, 0);
  CHECK_EQ(sim::din.blockedMicros, 0);
}

SCENARIO("timing: how long one loop() keeps the rest waiting") {
  // The FRAM is read at the library's 1 MHz: 8 microseconds a byte.
  Pedal p;
  p.factory();
  storeEightScenes(p);
  p.storeRackPreset(7, "CRUNCH", "110000000");
  p.storePreset(8, makePreset("RACK", {rackMsg(PRESS, 7)}));
  p.storePreset(9, makePreset("OTHER", {rackMsg(PRESS, 7)}));
  p.boot();
  // A press: the pedal state is written, the page redrawn.
  p.press(1);
  CHECK_BETWEEN(p.longestLoopMs, 0, 3);
  // A bank change reads the bank's 8 presets: about 10 ms.
  p.mark();
  p.pressPair(2, 3);
  CHECK_BETWEEN(p.longestLoopMs, 5, 15);
  // Quick Save into a rack preset counts who else uses it, from RAM: no
  // read of all 128 presets (that took 160 ms).
  p.press(1);
  p.touch(MAIN_R8);
  p.mark();
  p.touch(MAIN_SAVE);
  CHECK_EQ(p.display.page(), CONFIRM_PAGE);
  CHECK_EQ(p.display.text("askD"), "Also changes 1 preset");
  CHECK_BETWEEN(p.longestLoopMs, 0, 15);
  p.mark();
  p.touch(CONFIRM_ASK_B1);
  CHECK_EQ(p.storedRackPreset(7).loops[8], SET);
  CHECK_BETWEEN(p.longestLoopMs, 0, 15);
  p.touch(MAIN_R7);
  p.touch(MAIN_SAVE);
  // The editor asking for the list of presets: about 25 ms.
  p.touch(CONFIRM_ASK_B0);
  p.mark();
  p.sysex(REQUEST_CONTROLLER_PRESET_IDS);
  CHECK_BETWEEN(p.longestLoopMs, 15, 40);
}
