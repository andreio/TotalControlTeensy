// The settings pages: what they show is what is stored, within its limits
// (CONTRACT 4 `tae`, CONTRACT-LINKS 10.2, 11.2.9).

#include "fixtures.h"
#include <cstring>

static Settings storedSettings(Pedal &p) {
  Settings settings;
  memcpy(&settings, p.fram() + layout::SETTINGS, sizeof(Settings));
  return settings;
}

static void step(Pedal &p, uint8_t id) {
  p.touchDown(id);
  p.touchUp(id);
}

// The button held down: the firmware repeats the step.
static void hold(Pedal &p, uint8_t id, uint32_t ms) {
  p.touchDown(id);
  p.run(ms);
  p.touchUp(id);
}

SCENARIO("settings: the long-press time steps by 50, repeats and stops at 300 and 1500") {
  Pedal p;
  p.storePreset(0, makePreset("A", {cc(LONG_PRESS, 1, 30, 1)}));
  p.boot();
  p.open(DEVICE_PAGE);
  CHECK_EQ(p.display.text("lpressT"), "500");
  // The tile has the caption FIRMWARE.
  CHECK_EQ(p.display.text("about"), "1.2");
  step(p, DEVICE_LPRESS_P);
  CHECK_EQ(p.display.text("lpressT"), "550");
  CHECK_EQ(storedSettings(p).longPressMs, 550);
  step(p, DEVICE_LPRESS_M);
  step(p, DEVICE_LPRESS_M);
  CHECK_EQ(p.display.text("lpressT"), "450");
  // Held: the first repeat after 400 ms, then faster.
  p.touchDown(DEVICE_LPRESS_P);
  p.run(390);
  CHECK_EQ(p.display.text("lpressT"), "500");
  p.run(20);
  CHECK_EQ(p.display.text("lpressT"), "550");
  p.run(4000);
  p.touchUp(DEVICE_LPRESS_P);
  CHECK_EQ(p.display.text("lpressT"), "1500");
  CHECK_EQ(storedSettings(p).longPressMs, 1500);
  // Released: no more steps.
  hold(p, DEVICE_LPRESS_M, 5000);
  CHECK_EQ(p.display.text("lpressT"), "300");
  p.run(1000);
  CHECK_EQ(p.display.text("lpressT"), "300");
  CHECK_EQ(storedSettings(p).longPressMs, 300);
  CHECK_EQ(p.settings().longPressMs, 300);
  // The footswitches go by it.
  p.home();
  p.mark();
  p.down(1);
  p.run(290);
  CHECK_EQ(p.din(), "");
  p.run(40);
  CHECK_EQ(p.din(), "B0 1E 01");
  p.up(1);
  p.run(50);
}

SCENARIO("settings: the double-tap time steps by 25 and stops at 150 and 600") {
  Pedal p;
  p.storePreset(0, makePreset("A", {cc(PRESS, 1, 30, 1), cc(DOUBLE_TAP, 1, 31, 1)}));
  p.boot();
  p.open(DEVICE_PAGE);
  CHECK_EQ(p.display.text("dtapT"), "300");
  step(p, DEVICE_DTAP_P);
  CHECK_EQ(p.display.text("dtapT"), "325");
  CHECK_EQ(storedSettings(p).doubleTapMs, 325);
  hold(p, DEVICE_DTAP_P, 4000);
  CHECK_EQ(p.display.text("dtapT"), "600");
  CHECK_EQ(storedSettings(p).doubleTapMs, 600);
  hold(p, DEVICE_DTAP_M, 5000);
  CHECK_EQ(p.display.text("dtapT"), "150");
  CHECK_EQ(storedSettings(p).doubleTapMs, 150);
  // The footswitches go by it: a second press 200 ms later is too late now.
  p.home();
  p.mark();
  p.press(1, 30);
  p.run(130);
  p.press(1, 30);
  p.run(400);
  CHECK_EQ(p.din(), "B0 1E 01, B0 1E 01");
  p.powerCycle();
  CHECK_EQ(p.settings().doubleTapMs, 150);
  CHECK_EQ(p.settings().longPressMs, 500);
}

SCENARIO("settings: foot pairs toggles, is stored, and shows where 7+8 goes") {
  Pedal p;
  storeFlow(p, {PRESETS_MODE, LOOPS_MODE});
  p.boot();
  p.open(DEVICE_PAGE);
  CHECK_EQ(p.display.attr("pairs.picc"), std::to_string(PIC_GEN_DEVICE_SHEET_LIT));
  p.touch(DEVICE_PAIRS);
  CHECK_EQ(p.display.attr("pairs.picc"), std::to_string(PIC_GEN_DEVICE_SHEET_NORMAL));
  CHECK_EQ(storedSettings(p).footPairs, 0);
  p.home();
  p.powerCycle();
  CHECK_EQ(p.settings().footPairs, 0);
  p.open(DEVICE_PAGE);
  CHECK_EQ(p.display.attr("pairs.picc"), std::to_string(PIC_GEN_DEVICE_SHEET_NORMAL));
  p.touch(DEVICE_PAIRS);
  CHECK_EQ(p.display.attr("pairs.picc"), std::to_string(PIC_GEN_DEVICE_SHEET_LIT));
  CHECK_EQ(storedSettings(p).footPairs, 1);
  p.home();
  p.pressPair(2, 3);
  CHECK_EQ(p.state().bank, 1);
}

SCENARIO("settings: the midi page: thru, send to, remote channel") {
  Pedal p;
  p.boot();
  p.open(MIDI_PAGE);
  CHECK_EQ(p.display.text("thru"), "OFF");
  CHECK_EQ(p.display.text("sendTo"), "DIN");
  CHECK_EQ(p.display.text("remoteT"), "16");
  CHECK_EQ(p.display.text("rackChT"), "15");
  // Thru off: what comes in on DIN is not sent on.
  p.midiIn({0x90, 60, 100});
  CHECK_EQ(p.din(), "");
  p.touch(MIDI_THRU_H);
  CHECK_EQ(p.display.text("thru"), "ON");
  CHECK_EQ(storedSettings(p).midiThru, 1);
  p.midiIn({0x90, 60, 100});
  CHECK_EQ(p.din(), "90 3C 64");
  p.touch(MIDI_SEND_TO_H);
  p.touch(MIDI_SEND_TO_H);
  CHECK_EQ(p.display.text("sendTo"), "DIN+USB");
  CHECK_EQ(storedSettings(p).sendTo, SEND_TO_DIN_USB);
  p.touch(MIDI_SEND_TO_H);
  CHECK_EQ(p.display.text("sendTo"), "DIN");
  step(p, MIDI_REMOTE_P);
  CHECK_EQ(p.display.text("remoteT"), "16");
  step(p, MIDI_REMOTE_M);
  CHECK_EQ(p.display.text("remoteT"), "15");
  CHECK_EQ(storedSettings(p).remoteChannel, 15);
  hold(p, MIDI_REMOTE_M, 4000);
  CHECK_EQ(p.display.text("remoteT"), "OFF");
  CHECK_EQ(storedSettings(p).remoteChannel, 0);
  p.powerCycle();
  // Thru is on again after the power cycle.
  p.midiIn({0x90, 61, 100});
  CHECK_EQ(p.din(), "90 3D 64");
}

SCENARIO("settings: the tae page: channel 1-16, CCs off, 1-31 and 64-95") {
  Pedal p;
  p.boot();
  p.open(MIDI_PAGE);
  p.touch(MIDI_TAE_BTN);
  CHECK_EQ(p.display.page(), TAE_PAGE);
  const char *const DEFAULTS[7] = {"80", "81", "82", "83", "84", "85", "86"};
  for (int i = 0; i < 7; i++) {
    CHECK_EQ(p.display.text("f" + std::to_string(i) + "T"), DEFAULTS[i]);
  }
  step(p, TAE_CH_M);
  CHECK_EQ(p.display.text("chT"), "1");
  hold(p, TAE_CH_P, 4000);
  CHECK_EQ(p.display.text("chT"), "16");
  CHECK_EQ(storedSettings(p).taeChannel, 16);
  // FX LOOP: up from 80 to the top.
  hold(p, TAE_F0_P, 4000);
  CHECK_EQ(p.display.text("f0T"), "95");
  // LINE EQ: one by one down to 64, then the next number the TAE takes.
  for (int i = 0; i < 22; i++) {
    step(p, TAE_F6_M);
  }
  CHECK_EQ(p.display.text("f6T"), "64");
  step(p, TAE_F6_M);
  CHECK_EQ(p.display.text("f6T"), "31");
  step(p, TAE_F6_P);
  CHECK_EQ(p.display.text("f6T"), "64");
  hold(p, TAE_F6_M, 6000);
  CHECK_EQ(p.display.text("f6T"), "OFF");
  step(p, TAE_F6_P);
  CHECK_EQ(p.display.text("f6T"), "1");
  Settings stored = storedSettings(p);
  CHECK_EQ(stored.taeCc[0], 95);
  CHECK_EQ(stored.taeCc[6], 1);
  CHECK_EQ(stored.taeCc[3], 83);
  // Back is the firmware's here.
  p.touch(TAE_BACK);
  CHECK_EQ(p.display.page(), MIDI_PAGE);
}

SCENARIO("settings: remote control by CC on the remote channel") {
  Pedal p;
  p.boot();
  // Channel 16: CC 0 moves the bank, CC 2 chooses it.
  p.midiIn({0xbf, 0, 127});
  CHECK_EQ(p.state().bank, 1);
  p.midiIn({0xbf, 0, 0});
  p.midiIn({0xbf, 0, 0});
  CHECK_EQ(p.state().bank, 15);
  p.midiIn({0xbf, 2, 9});
  CHECK_EQ(p.state().bank, 9);
  CHECK_EQ(p.display.text("pInf0"), "09");
  // Another channel is not for the pedal.
  p.midiIn({0xb0, 2, 3});
  CHECK_EQ(p.state().bank, 9);
  // CC 5 taps the tempo.
  p.midiIn({0xbf, 5, 127});
  p.run(390);
  p.midiIn({0xbf, 5, 127});
  CHECK_EQ(p.settings().beatMs, 400);
  // The CCs that moved between the old pages show main.
  enterLoopsMode(p);
  p.midiIn({0xbf, 1, 0});
  p.run(60);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
  CHECK_EQ(p.din(), "");
}

SCENARIO("settings: the loop names page stores a name, and an empty one falls back") {
  Pedal p;
  p.boot();
  p.open(LOOP_NAMES_PAGE);
  CHECK_EQ(p.display.text("ln0"), "L1");
  CHECK_EQ(p.display.text("ln8"), "S2");
  p.keyboard(LOOP_NAMES_LN0 + 2 * 2, "DRIVE");
  p.keyboard(LOOP_NAMES_LN8, "LEAD \"X\"");
  CHECK_EQ(p.display.text("ln2"), "DRIVE");
  CHECK_EQ(p.display.text("ln8"), "LEAD \"X\"");
  CHECK_EQ(std::string((const char *)p.fram() + layout::LOOP_NAMES + 2 * 9), "DRIVE");
  p.home();
  CHECK_EQ(p.display.text("r2"), "DRIVE");
  CHECK_EQ(p.display.attr("r8.txt"), "\"LEAD \\\"X\\\"\"");
  p.open(LOOP_NAMES_PAGE);
  p.keyboard(LOOP_NAMES_LN0 + 2 * 2, "");
  CHECK_EQ(p.display.text("ln2"), "L3");
}
