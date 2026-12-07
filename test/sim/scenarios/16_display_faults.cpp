// A display that doesn't do what it is asked: an older display project on
// the pedal, pages that load slowly, a display that never answers. The
// footswitches must go on whatever it does.

#include "fixtures.h"
#include <cstring>

// The project before firmware 1.2: 13 pages, no view pages. Or the first
// round of 1.2: 18 pages, without perfUser and assign.
static void olderDisplay(Pedal &p, uint8_t pages, bool errorReturns = true) {
  p.display.olderProject = true;
  p.display.errorReturns = errorReturns;
  p.display.pageCount = pages;
  p.display.missing = {{0, "perfu"}, {13, "modes3"}, {13, "swapt"},
                       {14, "modes3"}, {14, "swapt"}, {3, "link"},
                       {10, "pairs"}, {10, "dtapt"}};
  if (pages <= 13) {
    p.display.missing.push_back({0, "perfl"});
    p.display.missing.push_back({0, "perfr"});
  }
}

static uint8_t storedMode(Pedal &p) { return p.fram()[layout::STATE + 34]; }

// `errorReturns`: the display says that it has no such page; else the
// firmware finds out when the page doesn't report.
static void thirteenPages(bool errorReturns) {
  Pedal p;
  storeEightScenes(p);
  storeFlow(p, {PRESETS_MODE, LOOPS_MODE});
  olderDisplay(p, 13, errorReturns);
  p.boot();
  p.press(1);
  CHECK_EQ(p.din(), sceneCc(1));
  // 7+8: Loops mode has no page on this display. The pedal comes back to
  // Presets and main, and stays usable.
  p.mark();
  p.pressPair(7, 8);
  p.run(700);
  CHECK_EQ(pagesAsked(p), "13 0 ");
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
  CHECK_EQ(storedMode(p), PRESETS_MODE);
  CHECK_EQ(p.page(), MAIN_PAGE);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  p.mark();
  p.press(2);
  CHECK_EQ(p.din(), sceneCc(2));
  CHECK_EQ(p.display.attr("loop1.picc"), "3");
  p.touch(MAIN_LOOP2);
  CHECK_EQ(p.din(), sceneCc(2) + ", " + sceneCc(3));
  p.touch(MAIN_R4);
  CHECK_EQ(p.loops(), "000010000");
  CHECK_EQ(p.display.attr("r4.picc"), "3");
  // Held: every view it tries is missing.
  p.pressPair(7, 8, 3000);
  p.run(700);
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  p.mark();
  p.press(1);
  CHECK_EQ(p.din(), sceneCc(1) + ", " + rackPair("000000000"));
  p.powerCycle();
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
  p.press(2);
  CHECK_EQ(p.display.attr("loop1.picc"), "3");
}

SCENARIO("display faults: the 13-page project answers that a view page is invalid") {
  thirteenPages(true);
}

SCENARIO("display faults: the 13-page project answers nothing for a view page") {
  thirteenPages(false);
}

SCENARIO("display faults: a view stored by a newer display, then an older one at power-on") {
  for (bool errorReturns : {true, false}) {
    static Pedal *pedal = new Pedal();
    Pedal &p = *pedal;
    p.powerOff();
    memset(p.fram(), 0, sim::Fram::SIZE);
    p.display = Display();
    storeEightScenes(p);
    p.boot();
    enterViews(p);
    CHECK_EQ(storedMode(p), VIEW_1_MODE);
    p.powerOff();
    olderDisplay(p, 13, errorReturns);
    p.boot();
    p.run(700);
    // Not stuck in a view the display can't show.
    CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
    CHECK_EQ(storedMode(p), PRESETS_MODE);
    CHECK_EQ(p.display.page(), MAIN_PAGE);
    CHECK_EQ(p.page(), MAIN_PAGE);
    p.mark();
    p.press(6);
    CHECK_EQ(p.din(), sceneCc(6));
    p.touch(MAIN_LOOP0);
    CHECK_EQ(p.state().activePreset, 0);
    if (!errorReturns) {
      delete pedal;
    }
  }
}

SCENARIO("display faults: the 18-page project has Loops and Rack, and no user views") {
  Pedal p;
  storeEightScenes(p);
  olderDisplay(p, 18);
  storeFlow(p, {PRESETS_MODE, LOOPS_MODE, VIEW_1_MODE});
  p.boot();
  p.pressPair(7, 8);
  p.run(100);
  CHECK_EQ(p.state().footswitchMode, LOOPS_MODE);
  CHECK_EQ(p.display.page(), PERF_LOOPS_PAGE);
  p.press(1);
  CHECK_EQ(p.loops(), "100000000");
  CHECK_EQ(p.display.attr("fs0.picc"), "25");
  // The next view of the flow is View 1, which this display doesn't have.
  p.pressPair(7, 8);
  p.run(700);
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  CHECK_EQ(p.page(), MAIN_PAGE);
  p.mark();
  p.press(3);
  CHECK_EQ(p.din(), sceneCc(3) + ", " + rackPair("000000000"));
  CHECK_EQ(p.display.attr("loop2.picc"), "3");
}

SCENARIO("display faults: without a display the footswitches keep their view") {
  Pedal p;
  storeFlow(p, {PRESETS_MODE, LOOPS_MODE});
  p.boot();
  enterLoopsMode(p);
  p.boot(DISPLAY_ABSENT);
  p.run(2000);
  // Nothing to fall back to, and nothing stored over the view.
  CHECK_EQ(p.state().footswitchMode, LOOPS_MODE);
  CHECK_EQ(storedMode(p), LOOPS_MODE);
  p.mark();
  p.press(3);
  CHECK_EQ(p.loops(), "001000000");
  CHECK_EQ(p.din(), rackPair("001000000"));
  p.pressPair(7, 8);
  p.run(700);
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
}

SCENARIO("display faults: a display that never reports a page still takes touches on main") {
  Pedal p;
  storeEightScenes(p);
  p.display.reportsPages = false;
  p.boot();
  p.run(1000);
  p.press(1);
  CHECK_EQ(p.din(), sceneCc(1));
  CHECK_EQ(p.display.attr("loop0.picc"), "3");
  p.touch(MAIN_LOOP1);
  CHECK_EQ(p.din(), sceneCc(1) + ", " + sceneCc(2));
  // A view page that never reports: back to Presets, where the tiles work.
  p.pressPair(7, 8);
  p.run(700);
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
  p.mark();
  p.touch(MAIN_LOOP2);
  CHECK_EQ(p.din(), sceneCc(3));
}

SCENARIO("display faults: page reports that come late don't move the view") {
  for (uint32_t loadMs : {150, 400}) {
    static Pedal *pedal = new Pedal();
    Pedal &p = *pedal;
    p.powerOff();
    memset(p.fram(), 0, sim::Fram::SIZE);
    p.display = Display();
    p.display.loadMs = loadMs;
    storeEightScenes(p);
    storeFlow(p, {PRESETS_MODE, LOOPS_MODE});
    p.boot();
    p.run(1000);
    // 7+8 twice, 300 ms apart: there and back, and no third page.
    p.mark();
    p.pressPair(7, 8, 100);
    p.run(160);
    p.pressPair(7, 8, 100);
    p.run(1500);
    CHECK_EQ(pagesAsked(p), "13 0 ");
    CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
    CHECK_EQ(p.state().flowPosition, 0);
    CHECK_EQ(p.display.page(), MAIN_PAGE);
    CHECK_EQ(p.page(), MAIN_PAGE);
    // Three times: it ends in Loops, drawn.
    p.mark();
    for (int i = 0; i < 3; i++) {
      p.pressPair(7, 8, 60);
      p.run(100);
    }
    p.run(1500);
    CHECK_EQ(pagesAsked(p), "13 0 13 ");
    CHECK_EQ(p.state().footswitchMode, LOOPS_MODE);
    CHECK_EQ(p.display.page(), PERF_LOOPS_PAGE);
    CHECK_EQ(p.display.text("fs0"), "L1");
    p.open(PERF_USER_PAGE);
    p.run(1000);
    // What the display opens by itself still counts: Home, the menu, the
    // keyboard coming back.
    p.open(MENU_PAGE);
    p.run(500);
    p.open(LOOP_NAMES_PAGE);
    p.run(500);
    p.keyboard(LOOP_NAMES_LN0, "COMP");
    p.run(1000);
    CHECK_EQ(p.display.text("ln0"), "COMP");
    p.home();
    p.run(1000);
    CHECK_EQ(p.display.page(), PERF_USER_PAGE);
    CHECK_EQ(p.display.text("fs4"), "COMP");
    CHECK_EQ(p.display.errors.size(), 0);
    if (loadMs == 400) {
      delete pedal;
    }
  }
}
