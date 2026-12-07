// Contacts that bounce: 10 ms of stable reading, then 40 ms in which the
// switch is left alone. Chatter that is over within 40 ms of the edge gives
// one press and one release.

#include "fixtures.h"

struct Chatter {
  uint32_t at;  // ms after the edge: the contact goes back
  uint32_t for_; // for this long
};
// One long re-closure, one that straddles the debounce, two short ones.
static const std::vector<std::vector<Chatter>> PATTERNS = {
    {{3, 35}}, {{15, 24}}, {{12, 12}, {28, 11}}, {{1, 2}, {5, 12}, {20, 19}}, {}};

// The switches change together, then chatter as the pattern says.
static void edge(Pedal &p, std::initializer_list<int> sws, bool down,
                 const std::vector<Chatter> &pattern) {
  auto set = [&](bool closed) {
    for (int sw : sws) {
      closed ? p.down(sw) : p.up(sw);
    }
  };
  // By the clock since the edge: a loop() that takes long (a bank is read)
  // must not stretch the chatter.
  double start = p.ms();
  auto runTo = [&](uint32_t ms) {
    if (start + ms > p.ms()) {
      p.run((uint32_t)(start + ms - p.ms()));
    }
  };
  set(down);
  for (const Chatter &next : pattern) {
    runTo(next.at);
    set(!down);
    runTo(next.at + next.for_);
    set(down);
  }
}

static void bouncyPress(Pedal &p, std::initializer_list<int> sws,
                        const std::vector<Chatter> &pattern, uint32_t holdMs = 150) {
  edge(p, sws, true, pattern);
  p.run(holdMs);
  edge(p, sws, false, pattern);
  p.run(200);
}

SCENARIO("bounce: one press and one release in Presets mode, top and bottom row") {
  Pedal p;
  p.factory();
  p.storePreset(3, makePreset("TOP", {cc(PRESS, 1, 20, 1), cc(RELEASE, 1, 21, 2)}));
  p.storePreset(5, makePreset("BOTTOM", {cc(PRESS, 1, 30, 1), cc(RELEASE, 1, 31, 2)}));
  p.storePreset(1, makePreset("ONOFF", {cc(PRESS, 1, 40, 127), cc(SECOND_PRESS, 1, 40, 0)}),
                true);
  p.boot();
  for (const std::vector<Chatter> &pattern : PATTERNS) {
    p.mark();
    double start = p.ms();
    bouncyPress(p, {4}, pattern);
    CHECK_EQ(p.din(), "B0 14 01, B0 15 02");
    // The press still counts 10 ms after the first contact, when that
    // contact lasts 10 ms.
    if (pattern.empty() || pattern[0].at >= 10) {
      CHECK_BETWEEN(firstDinAfter(p, start), 9, 11.5);
    }
    p.mark();
    bouncyPress(p, {6}, pattern);
    CHECK_EQ(p.din(), "B0 1E 01, B0 1F 02");
    // An On/Off preset is on after one press, off after the next.
    p.mark();
    bouncyPress(p, {2}, pattern);
    CHECK_EQ(p.din(), "B0 28 7F");
    bouncyPress(p, {2}, pattern);
    CHECK_EQ(p.din(), "B0 28 7F, B0 28 00");
  }
  // A quick tap, shorter than the lock-out: still a press and a release.
  p.mark();
  p.press(4, 12);
  p.run(100);
  CHECK_EQ(p.din(), "B0 14 01, B0 15 02");
}

SCENARIO("bounce: one toggle in Loops mode, Rack mode and a user view") {
  Pedal p;
  p.factory();
  p.storeRackPreset(0, "CLEAN", "110000000");
  p.storeSlot(1, 0, LINK_LOOP, 2);
  p.storeSlot(1, 5, LINK_LOOP, 3, true);
  p.storeSlot(1, 6, LINK_FUNCTION, FUNCTION_BANK_UP);
  storeFlow(p, {PRESETS_MODE, VIEW_2_MODE});
  p.boot();
  enterLoopsMode(p);
  for (const std::vector<Chatter> &pattern : PATTERNS) {
    bouncyPress(p, {2}, pattern);
    CHECK_EQ(p.loops(), "010000000");
    bouncyPress(p, {7}, pattern);
    CHECK_EQ(p.loops(), "010000100");
    bouncyPress(p, {8}, pattern); // S1 on the release
    CHECK_EQ(p.loops(), "010000110");
    bouncyPress(p, {8}, pattern, 700); // S2 when held
    CHECK_EQ(p.loops(), "010000111");
    p.press(2);
    p.press(7);
    p.press(8);
    p.press(8, 700);
    CHECK_EQ(p.loops(), "000000000");
  }
  p.open(PERF_RACK_PAGE);
  for (const std::vector<Chatter> &pattern : PATTERNS) {
    bouncyPress(p, {1}, pattern);
    CHECK_EQ(p.loops(), "110000000");
    CHECK_EQ(p.state().rackToggle, 1);
    bouncyPress(p, {1}, pattern);
    CHECK_EQ(p.loops(), "000000000");
  }
  p.open(PERF_USER_PAGE);
  uint8_t bank = 0;
  for (const std::vector<Chatter> &pattern : PATTERNS) {
    bouncyPress(p, {1}, pattern);
    CHECK_EQ(p.loops(), "001000000");
    // A momentary slot: on while held, off after.
    edge(p, {6}, true, pattern);
    p.run(150);
    CHECK_EQ(p.loops(), "001100000");
    edge(p, {6}, false, pattern);
    p.run(200);
    CHECK_EQ(p.loops(), "001000000");
    bouncyPress(p, {1}, pattern);
    CHECK_EQ(p.loops(), "000000000");
    // A function: one bank up.
    bouncyPress(p, {7}, pattern);
    CHECK_EQ(p.state().bank, ++bank);
  }
}

SCENARIO("bounce: a pair that bounces is one pair") {
  Pedal p;
  storeEightScenes(p);
  storeFlow(p, {PRESETS_MODE, LOOPS_MODE});
  p.boot();
  uint8_t bank = 0;
  for (const std::vector<Chatter> &pattern : PATTERNS) {
    // 7+8: one swap there, one swap back; never a third page.
    p.mark();
    bouncyPress(p, {7, 8}, pattern);
    CHECK_EQ(pagesAsked(p), "13 ");
    CHECK_EQ(p.state().footswitchMode, LOOPS_MODE);
    p.mark();
    bouncyPress(p, {7, 8}, pattern);
    CHECK_EQ(pagesAsked(p), "0 ");
    CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
    // 5+6 and 6+7: one bank down, one bank up.
    bouncyPress(p, {1, 2}, pattern);
    CHECK_EQ(p.state().bank, (uint8_t)((bank + 15) % 16));
    bouncyPress(p, {2, 3}, pattern);
    CHECK_EQ(p.state().bank, bank);
    // Neither switch of a pair did anything of its own.
    CHECK_EQ(p.din(), "");
    CHECK_EQ(p.loops(), "000000000");
    CHECK_EQ(p.state().hasActivePreset, 0);
  }
  // Only one of the two bounces.
  p.mark();
  p.down(7);
  edge(p, {8}, true, PATTERNS[0]);
  p.run(100);
  p.up(8);
  edge(p, {7}, false, PATTERNS[1]);
  p.run(200);
  CHECK_EQ(pagesAsked(p), "13 ");
  CHECK_EQ(p.loops(), "000000000");
}

SCENARIO("bounce: the two switches of a pair let go up to 150 ms apart") {
  Pedal p;
  storeEightScenes(p);
  storeFlow(p, {PRESETS_MODE, LOOPS_MODE});
  p.boot();
  for (uint32_t apart : {5, 30, 60, 100, 150}) {
    for (int first : {7, 8}) {
      int second = first == 7 ? 8 : 7;
      p.mark();
      edge(p, {7, 8}, true, PATTERNS[1]);
      p.run(120);
      edge(p, {first}, false, PATTERNS[2]);
      p.run(apart);
      edge(p, {second}, false, PATTERNS[0]);
      p.run(300);
      // One swap, and the switch that came up last did nothing by itself.
      std::string asked = pagesAsked(p);
      CHECK(asked == "13 " || asked == "0 ");
      CHECK_EQ(p.din(), "");
      CHECK_EQ(p.loops(), "000000000");
      CHECK_EQ(p.state().hasActivePreset, 0);
    }
  }
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
  // The same for 5+6: one bank down each time.
  for (uint32_t apart : {5, 60, 150}) {
    edge(p, {1, 2}, true, PATTERNS[2]);
    p.run(120);
    edge(p, {2}, false, PATTERNS[1]);
    p.run(apart);
    edge(p, {1}, false, PATTERNS[1]);
    p.run(300);
  }
  CHECK_EQ(p.state().bank, 13);
  CHECK_EQ(p.din(), "");
}
