// The sliders on the display (the sliders' contract of 2026-12-18): a
// message's amounts on numS and valS, the tempo on bpmS. A slider reports
// 25, page, id, event (01 press, 02 move, 00 release) and its val, low byte
// first; from its press to its release the firmware leaves its val alone,
// and the release writes it once. ampParam's valS needs the link, which the
// simulator is built without.

#include "fixtures.h"

static const uint8_t SLIDE_RELEASE = 0;
static const uint8_t SLIDE_PRESS = 1;
static const uint8_t SLIDE_MOVE = 2;

static void slide(Pedal &p, uint8_t id, uint8_t event, uint16_t value) {
  p.display.send({0x25, p.display.page(), id, event, (uint8_t)(value & 0xff),
                  (uint8_t)(value >> 8), 0xff, 0xff, 0xff});
  p.run(5);
}

static void step(Pedal &p, uint8_t id) {
  p.touchDown(id);
  p.touchUp(id);
}

// Where a command is among those sent since the mark; -1 when it wasn't.
static int placeOf(const Pedal &p, const std::string &command) {
  for (size_t i = p.display.mark; i < p.display.commands.size(); i++) {
    if (p.display.commands[i].text == command) {
      return (int)(i - p.display.mark);
    }
  }
  return -1;
}

static std::string bpmOf(int beatMs) {
  return std::to_string((60000 + beatMs / 2) / beatMs);
}

SCENARIO("sliders: a CC's value is on valS, its caption says it, and the finger is not fought") {
  Pedal p;
  p.storePreset(0, makePreset("A", {cc(PRESS, 1, 20, 1)}));
  p.boot();
  p.open(PRESET_PAGE);
  p.touch(PRESET_MSG0);
  p.open(MESSAGE_PAGE);
  CHECK(p.display.visible("valS"));
  CHECK(!p.display.visible("valT"));
  CHECK_EQ(p.display.attr("valS.minval"), "0");
  CHECK_EQ(p.display.attr("valS.maxval"), "127");
  CHECK_EQ(p.display.attr("valS.val"), "1");
  CHECK_EQ(p.display.text("valL"), "VALUE 1");
  // The CC's number names a controller: it keeps its text.
  CHECK(!p.display.visible("numS"));
  CHECK(p.display.visible("numT"));
  CHECK_EQ(p.display.text("numL"), "NUMBER");
  // A drag: the caption follows, the slider is the finger's.
  p.mark();
  slide(p, MESSAGE_VAL_S, SLIDE_PRESS, 64);
  CHECK_EQ(p.display.text("valL"), "VALUE 64");
  slide(p, MESSAGE_VAL_S, SLIDE_MOVE, 90);
  CHECK_EQ(p.display.text("valL"), "VALUE 90");
  CHECK_EQ(p.display.count("valS."), 0);
  // The release writes it once.
  slide(p, MESSAGE_VAL_S, SLIDE_RELEASE, 90);
  CHECK_EQ(p.display.count("valS.val="), 1);
  CHECK_EQ(p.display.attr("valS.val"), "90");
  CHECK_EQ(p.display.text("valT"), "90");
  // - and + beside it: the slider follows them.
  step(p, MESSAGE_VAL_P);
  CHECK_EQ(p.display.attr("valS.val"), "91");
  CHECK_EQ(p.display.text("valL"), "VALUE 91");
  // A step of the channel leaves the slider alone.
  p.mark();
  step(p, MESSAGE_CHAN_P);
  CHECK_EQ(p.display.count("valS."), 0);
  // Beyond the range: held to it.
  slide(p, MESSAGE_VAL_S, SLIDE_PRESS, 300);
  CHECK_EQ(p.display.text("valL"), "VALUE 127");
  slide(p, MESSAGE_VAL_S, SLIDE_RELEASE, 300);
  CHECK_EQ(p.display.attr("valS.val"), "127");
  // An edit as any other: the preset page says so, Save stores it.
  p.open(PRESET_PAGE);
  CHECK_EQ(p.display.text("topF1"), "EDITED");
  CHECK_EQ(p.display.text("msg0"), "CC 20=127");
  p.touch(PRESET_SAVE);
  CHECK_EQ(p.storedPreset(0).messages[0].ccValue, 127);
}

SCENARIO("sliders: a Note On's velocity, a CC scroll's step and a Delay's time; Note Off and Tap have none") {
  Pedal p;
  p.storePreset(0, makePreset("A", {}));
  p.boot();
  p.open(PRESET_PAGE);
  p.touch(PRESET_MSG0);
  p.open(MESSAGE_PAGE);
  CHECK(!p.display.visible("numS"));
  CHECK(!p.display.visible("valS"));
  CHECK(p.display.visible("valT"));
  // A Note On: its velocity, 1-127; the note keeps its text.
  p.touch(MESSAGE_MTYPE_X);
  p.touch(TYPES_T3);
  CHECK_EQ(p.display.text("mtypeX"), "NOTE");
  CHECK(p.display.visible("valS"));
  CHECK(!p.display.visible("valT"));
  CHECK(p.display.visible("numT"));
  CHECK_EQ(p.display.attr("valS.minval"), "1");
  CHECK_EQ(p.display.attr("valS.maxval"), "127");
  CHECK_EQ(p.display.attr("valS.val"), "100");
  CHECK_EQ(p.display.text("valL"), "VELOCITY 100");
  slide(p, MESSAGE_VAL_S, SLIDE_PRESS, 0);
  CHECK_EQ(p.display.text("valL"), "VELOCITY 1");
  slide(p, MESSAGE_VAL_S, SLIDE_RELEASE, 0);
  CHECK_EQ(p.display.attr("valS.val"), "1");
  // A Note Off has no velocity: valT says "-", hidden first, shown after.
  p.mark();
  p.touch(MESSAGE_OMNI);
  CHECK_EQ(p.display.text("omniT"), "NOTE OFF");
  CHECK(!p.display.visible("valS"));
  CHECK(p.display.visible("valT"));
  CHECK_EQ(p.display.text("valT"), "-");
  CHECK_EQ(p.display.attr("valT.pco"), "42161");
  CHECK_EQ(p.display.text("valL"), "VELOCITY");
  CHECK(placeOf(p, "vis valS,0") >= 0);
  CHECK(placeOf(p, "vis valS,0") < placeOf(p, "vis valT,1"));
  // A Note On again: the velocity it had.
  p.mark();
  p.touch(MESSAGE_OMNI);
  CHECK(p.display.visible("valS"));
  CHECK_EQ(p.display.text("valL"), "VELOCITY 1");
  CHECK(placeOf(p, "vis valT,0") >= 0);
  CHECK(placeOf(p, "vis valT,0") < placeOf(p, "vis valS,1"));
  // A CC scroll's step, 1-64: the same slider, another range.
  p.touch(MESSAGE_MTYPE_X);
  p.touch(TYPES_T13);
  CHECK(p.display.visible("valS"));
  CHECK_EQ(p.display.attr("valS.minval"), "1");
  CHECK_EQ(p.display.attr("valS.maxval"), "64");
  CHECK_EQ(p.display.attr("valS.val"), "1");
  CHECK_EQ(p.display.text("valL"), "STEP 1");
  slide(p, MESSAGE_VAL_S, SLIDE_PRESS, 100);
  slide(p, MESSAGE_VAL_S, SLIDE_RELEASE, 100);
  CHECK_EQ(p.display.attr("valS.val"), "64");
  CHECK_EQ(p.display.text("valL"), "STEP 64");
  // A Delay's time on numS, in steps of 10 ms; its range and val before it
  // shows, numT hidden before.
  p.touch(MESSAGE_MTYPE_X);
  p.mark();
  p.touch(TYPES_T9);
  CHECK(p.display.visible("numS"));
  CHECK(!p.display.visible("numT"));
  CHECK(!p.display.visible("valS"));
  CHECK(p.display.visible("valT"));
  CHECK_EQ(p.display.attr("numS.minval"), "1");
  CHECK_EQ(p.display.attr("numS.maxval"), "127");
  CHECK_EQ(p.display.attr("numS.val"), "25");
  CHECK_EQ(p.display.text("numL"), "TIME 250ms");
  CHECK(placeOf(p, "numS.val=25") >= 0);
  CHECK(placeOf(p, "numS.val=25") < placeOf(p, "vis numS,1"));
  CHECK(placeOf(p, "vis numT,0") < placeOf(p, "vis numS,1"));
  slide(p, MESSAGE_NUM_S, SLIDE_PRESS, 30);
  slide(p, MESSAGE_NUM_S, SLIDE_MOVE, 127);
  CHECK_EQ(p.display.text("numL"), "TIME 1270ms");
  slide(p, MESSAGE_NUM_S, SLIDE_RELEASE, 127);
  CHECK_EQ(p.display.text("numT"), "1270ms");
  CHECK_EQ(p.display.attr("numS.val"), "127");
  // Tap uses the CC number and channel, whatever the type: no slider.
  p.touch(MESSAGE_ACT_S5);
  CHECK(!p.display.visible("numS"));
  CHECK(p.display.visible("numT"));
  CHECK_EQ(p.display.text("numL"), "NUMBER");
  p.touch(MESSAGE_ACT_S1);
  CHECK(p.display.visible("numS"));
  p.open(PRESET_PAGE);
  CHECK_EQ(p.display.text("msg0"), "DELAY 1270ms");
}

SCENARIO("sliders: bpmS sets the tempo, follows - + and taps, and leaves the finger alone") {
  Pedal p;
  p.storePreset(0, makePreset("TAP", {tapMsg(3, 64)}));
  p.boot();
  p.open(MENU_PAGE);
  p.open(TEMPO_PAGE);
  CHECK_EQ(p.display.attr("bpmS.val"), "120");
  p.mark();
  slide(p, TEMPO_BPM_S, SLIDE_PRESS, 150);
  CHECK_EQ(p.display.text("bpmT"), "150");
  CHECK_EQ(p.display.text("beat"), "400 ms");
  CHECK_EQ(p.settings().beatMs, 400);
  // 298 BPM has no beat of its own: 201 ms is 299.
  slide(p, TEMPO_BPM_S, SLIDE_MOVE, 298);
  CHECK_EQ(p.display.text("bpmT"), "299");
  CHECK_EQ(p.settings().beatMs, 201);
  slide(p, TEMPO_BPM_S, SLIDE_MOVE, 100);
  CHECK_EQ(p.display.text("bpmT"), "100");
  // Tapped by foot while the finger rests on the slider: the tempo is the
  // tap's, the slider still the finger's.
  p.down(1);
  p.run(100);
  p.up(1);
  p.run(350);
  p.down(1);
  p.run(100);
  p.up(1);
  p.run(100);
  int tapped = p.settings().beatMs;
  CHECK_BETWEEN(tapped, 449, 451);
  CHECK_EQ(p.display.text("bpmT"), bpmOf(tapped));
  CHECK_EQ(p.display.count("bpmS."), 0);
  // Let go where the last move left it: the tap stays, and the slider shows
  // it, once.
  slide(p, TEMPO_BPM_S, SLIDE_RELEASE, 100);
  CHECK_EQ(p.settings().beatMs, tapped);
  CHECK_EQ(p.display.count("bpmS.val="), 1);
  CHECK_EQ(p.display.attr("bpmS.val"), bpmOf(tapped));
  // - and +: the slider follows.
  step(p, TEMPO_BPM_P);
  CHECK_EQ(p.display.attr("bpmS.val"), p.display.text("bpmT"));
  CHECK_EQ(p.display.attr("bpmS.val"), bpmOf(p.settings().beatMs));
  // A release away from the last move (that move was lost) sets the tempo.
  slide(p, TEMPO_BPM_S, SLIDE_PRESS, 200);
  slide(p, TEMPO_BPM_S, SLIDE_RELEASE, 210);
  CHECK_EQ(p.display.text("bpmT"), "210");
  CHECK_EQ(p.display.attr("bpmS.val"), "210");
  // Near 300 a millisecond is more than a BPM: - from 299 goes on to 297,
  // + from 265 to 267 (they stopped at 299 and at 265).
  slide(p, TEMPO_BPM_S, SLIDE_PRESS, 299);
  slide(p, TEMPO_BPM_S, SLIDE_RELEASE, 299);
  CHECK_EQ(p.display.text("bpmT"), "299");
  step(p, TEMPO_BPM_M);
  CHECK_EQ(p.display.text("bpmT"), "297");
  CHECK_EQ(p.display.attr("bpmS.val"), "297");
  slide(p, TEMPO_BPM_S, SLIDE_PRESS, 265);
  slide(p, TEMPO_BPM_S, SLIDE_RELEASE, 265);
  CHECK_EQ(p.display.text("bpmT"), "265");
  step(p, TEMPO_BPM_P);
  CHECK_EQ(p.display.text("bpmT"), "267");
  // A val whose low byte is FF (255 BPM) still reads as one message.
  slide(p, TEMPO_BPM_S, SLIDE_PRESS, 255);
  slide(p, TEMPO_BPM_S, SLIDE_RELEASE, 255);
  CHECK_EQ(p.display.text("bpmT"), "255");
}
