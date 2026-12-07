// Tap tempo and MIDI clock (CONTRACT-LINKS 11.2.5).

#include "fixtures.h"

static void tap(Pedal &p) { p.display.touch(MAIN_P_INF2, true); }

SCENARIO("tap: the first interval of a run replaces the tempo, the next ones average") {
  Pedal p;
  p.boot();
  CHECK_EQ(p.display.text("pInf2"), "120");
  tap(p);
  p.run(400);
  // One tap alone changes nothing.
  CHECK_EQ(p.settings().beatMs, 500);
  tap(p);
  p.run(440);
  CHECK_EQ(p.settings().beatMs, 400);
  CHECK_EQ(p.display.text("pInf2"), "150");
  CHECK_EQ(p.display.attr("tap_timer.tim"), "400");
  tap(p);
  p.run(100);
  CHECK_EQ(p.settings().beatMs, 420);
  CHECK_EQ(p.display.text("pInf2"), "143");
  // A new run, more than two seconds later: its first interval is the
  // tempo, whatever the old one was.
  p.run(2500);
  tap(p);
  p.run(600);
  tap(p);
  p.run(100);
  CHECK_EQ(p.settings().beatMs, 600);
  CHECK_EQ(p.display.text("pInf2"), "100");
  // Kept across a power cycle.
  p.powerCycle();
  CHECK_EQ(p.settings().beatMs, 600);
  CHECK_EQ(p.display.text("pInf2"), "100");
}

SCENARIO("tap: the tempo stays within 30 and 300 BPM") {
  Pedal p;
  p.boot();
  tap(p);
  p.run(100);
  tap(p);
  p.run(100);
  CHECK_EQ(p.settings().beatMs, 200);
  CHECK_EQ(p.display.text("pInf2"), "300");
  p.run(2500);
  tap(p);
  p.run(1900);
  tap(p);
  p.run(100);
  CHECK_EQ(p.settings().beatMs, 1900);
  CHECK_EQ(p.display.text("pInf2"), "32");
}

SCENARIO("tap: a Tap message sends its CC on every press and taps the tempo") {
  Pedal p;
  p.storePreset(0, makePreset("TAP", {tapMsg(3, 64)}));
  p.boot();
  p.touch(MAIN_R0);
  p.mark();
  p.down(1);
  p.run(100);
  p.up(1);
  p.run(350);
  p.down(1);
  p.run(100);
  p.up(1);
  p.run(100);
  CHECK_EQ(p.din(), "B2 40 7F, B2 40 7F");
  // 450 ms from press to press; the debounce gives or takes one.
  CHECK_BETWEEN(p.settings().beatMs, 449, 451);
  // A preset that only taps leaves the loops and the active preset alone.
  CHECK_EQ(p.loops(), "100000000");
  CHECK_EQ(p.state().hasActivePreset, 0);
}

static std::vector<double> clockTimes(const Pedal &p) {
  std::vector<double> times;
  for (const MidiOut &sent : p.dinMessages()) {
    if (sent.bytes == "F8") {
      times.push_back(sent.ms);
    }
  }
  return times;
}

SCENARIO("tap: MIDI clock follows the tempo, 24 to the beat") {
  Pedal p;
  p.boot();
  p.run(1000);
  CHECK_EQ(p.din(), "");
  p.open(TEMPO_PAGE);
  CHECK_EQ(p.display.text("bpmT"), "120");
  CHECK_EQ(p.display.text("beat"), "500 ms");
  CHECK_EQ(p.display.text("clock"), "OFF");
  p.touch(TEMPO_CLOCK_H);
  CHECK_EQ(p.display.text("clock"), "ON");
  p.run(500);
  p.mark();
  p.run(2000);
  std::vector<double> times = clockTimes(p);
  CHECK_BETWEEN(times.size(), 95, 97);
  CHECK_BETWEEN((times.back() - times.front()) / (times.size() - 1), 20.8, 20.87);
  // Tapped to 400 ms a beat on this page: 60 clocks a second.
  p.display.touch(TEMPO_TAP, true);
  p.run(400);
  p.display.touch(TEMPO_TAP, true);
  p.run(200);
  CHECK_EQ(p.display.text("bpmT"), "150");
  CHECK_EQ(p.display.text("beat"), "400 ms");
  p.mark();
  p.run(2000);
  times = clockTimes(p);
  CHECK_BETWEEN(times.size(), 119, 121);
  CHECK_BETWEEN((times.back() - times.front()) / (times.size() - 1), 16.6, 16.73);
  // Plus and minus go by BPM.
  p.touchDown(TEMPO_BPM_M);
  p.touchUp(TEMPO_BPM_M);
  CHECK_EQ(p.display.text("bpmT"), "149");
  CHECK_EQ(p.settings().beatMs, 403);
  // The clock goes where the messages go.
  p.open(MIDI_PAGE);
  p.touch(MIDI_SEND_TO_H);
  p.mark();
  p.run(500);
  CHECK_EQ(p.din(), "");
  CHECK(p.usb().find("F8, F8, F8") == 0);
  p.open(TEMPO_PAGE);
  p.touch(TEMPO_CLOCK_H);
  p.run(100);
  p.mark();
  p.run(500);
  CHECK_EQ(p.usb(), "");
}

SCENARIO("tap: the clock keeps its pace while presets fire and a Delay waits") {
  Pedal p;
  p.storePreset(0, makePreset("BUSY", {pc(PRESS, 1, 5, true), delayMsg(PRESS, 50),
                                       cc(PRESS, 1, 20, 1), loopsMsg(PRESS, "1t1t1t1t1")}));
  p.boot();
  p.open(TEMPO_PAGE);
  p.touch(TEMPO_CLOCK_H);
  p.home();
  p.run(300);
  p.mark();
  for (int i = 0; i < 4; i++) {
    p.press(1, 100);
    p.run(350);
  }
  std::vector<double> times = clockTimes(p);
  CHECK_BETWEEN(times.size(), 95, 97);
  double worst = 0;
  for (size_t i = 1; i < times.size(); i++) {
    worst = std::max(worst, times[i] - times[i - 1]);
  }
  // 20.8 ms apart; a redraw of the page may hold one back by a few ms.
  CHECK_BETWEEN(worst, 20, 26);
}
