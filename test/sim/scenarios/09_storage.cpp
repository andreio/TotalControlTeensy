// What is in the FRAM: a blank one, one as older firmware left it, and what
// comes back after a power cycle (CONTRACT-LINKS 2.2, 2.3, 2.4, 10.2).

#include "fixtures.h"
#include <cstring>

static std::string marker(Pedal &p, uint32_t address) {
  return std::string((const char *)p.fram() + address, 4);
}

static Settings storedSettings(Pedal &p) {
  Settings settings;
  memcpy(&settings, p.fram() + layout::SETTINGS, sizeof(Settings));
  return settings;
}

static std::string taeCcs(const Settings &settings) {
  return hex(std::vector<uint8_t>(settings.taeCc, settings.taeCc + 7));
}

// Every setting, as a text to compare.
static std::string settingsText(const Settings &s) {
  return "beat " + std::to_string(s.beatMs) + " long " +
         std::to_string(s.longPressMs) + " thru " + std::to_string(s.midiThru) +
         " sendTo " + std::to_string(s.sendTo) + " remote " +
         std::to_string(s.remoteChannel) + " clock " + std::to_string(s.clockOut) +
         " dtap " + std::to_string(s.doubleTapMs) + " taeCh " +
         std::to_string(s.taeChannel) + " taeCc " + taeCcs(s) + " pairs " +
         std::to_string(s.footPairs);
}

static std::string stateText(const PedalState &s) {
  return "loops " + std::to_string(s.loops) + " after " +
         std::to_string(s.activeAfter) + " before " + std::to_string(s.loopsBefore) +
         " bank " + std::to_string(s.bank) + " active " +
         std::to_string(s.hasActivePreset) + "/" + std::to_string(s.activePreset) +
         " on " + hex(std::vector<uint8_t>(s.presetsOn, s.presetsOn + 16)) +
         " owners " + hex(std::vector<uint8_t>(s.loopOwners, s.loopOwners + 9)) +
         " mode " + std::to_string(s.footswitchMode) + " rackPage " +
         std::to_string(s.rackPage) + " rackToggle " + std::to_string(s.rackToggle) +
         "/" + std::to_string(s.rackToggleBefore) + " previous " +
         std::to_string(s.flowPosition);
}

static const char *const DEFAULT_SETTINGS =
    "beat 500 long 500 thru 0 sendTo 0 remote 16 clock 0 dtap 300 taeCh 1 "
    "taeCc 50 51 52 53 54 55 56 pairs 1";
static const char *const DEFAULT_VIEW_1 = "04 00 04 01 04 02 04 03 01 00 01 01 01 02 01 03";
// The NAMplifire view as it starts: Preset -, Preset +, then the blocks
// Comp (3), Drive (6), Mod (19), Delay (28), Reverb (29) and Tuner (44), as
// the NAMplifire's table 1.5 numbers them (the Drop is block 0).
static const char *const DEFAULT_NAM_VIEW = "08 00 08 01 06 03 06 06 06 13 06 1C 06 1D 06 2C";

static std::string viewBytes(Pedal &p, uint8_t view) {
  const uint8_t *bytes = p.fram() + layout::VIEWS + 16 * view;
  return hex(std::vector<uint8_t>(bytes, bytes + 16));
}

static void checkFreshPedal(Pedal &p) {
  CHECK_EQ(marker(p, layout::STATE_FORMAT), "TCS1");
  CHECK_EQ(marker(p, layout::SETTINGS), "TSE3");
  CHECK_EQ(marker(p, layout::LINKS_FORMAT), "TLK1");
  CHECK_EQ(marker(p, layout::VIEWS_FORMAT), "TVW4");
  CHECK_EQ(settingsText(p.settings()), DEFAULT_SETTINGS);
  CHECK_EQ(settingsText(storedSettings(p)), DEFAULT_SETTINGS);
  CHECK_EQ(stateText(p.state()),
           "loops 0 after 0 before 0 bank 0 active 0/0 on 00 00 00 00 00 00 00 00 "
           "00 00 00 00 00 00 00 00 owners 00 00 00 00 00 00 00 00 00 mode 0 "
           "rackPage 0 rackToggle 0/0 previous 0");
  // No links; View 1 as the default, Views 2 and 3 empty.
  for (int i = 0; i < 256; i++) {
    if (p.fram()[layout::LINKS + i]) {
      simFail(__FILE__, __LINE__, "a link is stored at " + std::to_string(i / 2));
      break;
    }
  }
  CHECK_EQ(viewBytes(p, 0), DEFAULT_VIEW_1);
  CHECK_EQ(viewBytes(p, 1), "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00");
  CHECK_EQ(viewBytes(p, 2), "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00");
  CHECK_EQ(viewBytes(p, 3), DEFAULT_NAM_VIEW);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  CHECK_EQ(p.display.text("pInf0"), "00");
  // The rack gets its loops at power-on.
  CHECK_EQ(p.bootDin, rackPair("000000000"));
}

SCENARIO("storage: a blank FRAM (zeros) becomes a pedal with defaults") {
  Pedal p;
  p.boot();
  checkFreshPedal(p);
  p.powerCycle();
  checkFreshPedal(p);
}

SCENARIO("storage: a blank FRAM (all FF) becomes a pedal with defaults") {
  Pedal p;
  memset(p.fram(), 0xff, sim::Fram::SIZE);
  p.boot();
  checkFreshPedal(p);
  // Names that were never written show as nothing readable, and nothing
  // breaks on any page.
  CHECK_EQ(p.display.text("loop0"), "????????");
  for (uint8_t page : {MAIN_PAGE, PERF_LOOPS_PAGE, PERF_RACK_PAGE, PERF_USER_PAGE}) {
    p.open(page);
    for (int sw = 1; sw <= 8; sw++) {
      p.press(sw, 20);
      p.press(sw, 600);
    }
  }
  for (uint8_t page : {MENU_PAGE, PRESETS_PAGE, PRESET_PAGE, MESSAGE_PAGE, MENU_PAGE,
                       RACK_PAGE, LOOPS_PAGE, RACK_PAGE, LOOP_NAMES_PAGE, MIDI_PAGE,
                       TEMPO_PAGE, DEVICE_PAGE}) {
    p.open(page);
  }
  p.home();
  p.powerCycle();
  CHECK_EQ(marker(p, layout::SETTINGS), "TSE3");
}

// A FRAM as firmware 1.1 left it: its 12 bytes of settings ("TSE1"), its 34
// bytes of state in the formatted area, presets with their options, and
// nothing where the links and views are now.
static void storeFirmware11(Pedal &p, uint8_t filler) {
  uint8_t *fram = p.fram();
  memset(fram + 22000, filler, 2000); // never written by 1.1
  memcpy(fram + layout::STATE_FORMAT, "TCS1", 4);
  p.storeBankName(2, "OLD BANK");
  p.storePreset(16, makePreset("SCENE", {loopsMsg(PRESS, "110000000")}));
  p.storePreset(17, makePreset("BOOST", {loopsMsg(PRESS, "----1----"),
                                         cc(SECOND_PRESS, 1, 20, 0)},
                               "BOOST ON"),
                true);
  uint8_t state[34] = {};
  state[0] = 0x13;   // loops: L1, L2, L5
  state[2] = 0x03;   // activeAfter: L1, L2
  state[6] = 2;      // bank
  state[7] = 1;      // hasActivePreset
  state[8] = 16;     // activePreset
  state[9 + 2] = 2;  // presetsOn: preset 17
  state[25 + 4] = 18; // loopOwners: L5 is preset 17's
  memcpy(fram + layout::STATE, state, sizeof(state));
  const uint8_t settings[12] = {'T', 'S', 'E', '1', 0x90, 0x01, // beatMs 400
                                0xbc, 0x02,                    // longPressMs 700
                                1, 2, 5, 1}; // thru, DIN+USB, remote 5, clock
  memcpy(fram + layout::SETTINGS, settings, sizeof(settings));
}

static void checkMigratedFrom11(Pedal &p) {
  CHECK_EQ(settingsText(p.settings()),
           "beat 400 long 700 thru 1 sendTo 2 remote 5 clock 1 dtap 300 taeCh 1 "
           "taeCc 50 51 52 53 54 55 56 pairs 1");
  CHECK_EQ(settingsText(storedSettings(p)), settingsText(p.settings()));
  CHECK_EQ(marker(p, layout::SETTINGS), "TSE3");
  CHECK_EQ(stateText(p.state()),
           "loops 19 after 3 before 0 bank 2 active 1/16 on 00 00 02 00 00 00 00 00 "
           "00 00 00 00 00 00 00 00 owners 00 00 00 00 12 00 00 00 00 mode 0 "
           "rackPage 0 rackToggle 0/0 previous 0");
  CHECK_EQ(marker(p, layout::LINKS_FORMAT), "TLK1");
  CHECK_EQ(marker(p, layout::VIEWS_FORMAT), "TVW4");
  for (int i = 0; i < 256; i++) {
    if (p.fram()[layout::LINKS + i]) {
      simFail(__FILE__, __LINE__, "a link is stored at " + std::to_string(i / 2));
      break;
    }
  }
  CHECK_EQ(viewBytes(p, 0), DEFAULT_VIEW_1);
  CHECK_EQ(viewBytes(p, 1), "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00");
  // It comes up as it was switched off: its bank, the Scene and the On/Off
  // preset lit, the loops sent to the rack.
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  CHECK_EQ(p.display.text("pInf0"), "02");
  CHECK_EQ(p.display.text("pInf1"), "OLD BANK");
  CHECK_EQ(p.display.attr("loop0.picc"), "3");
  CHECK_EQ(p.display.attr("loop1.picc"), "3");
  CHECK_EQ(p.display.text("loop1"), "BOOST ON");
  CHECK(p.bootDin.find(rackPair("110010000")) != std::string::npos);
}

// `filler`: what the FRAM holds where firmware 1.1 never wrote.
static void migrateFrom11(uint8_t filler) {
  Pedal p;
  storeFirmware11(p, filler);
  p.boot();
  checkMigratedFrom11(p);
  // The On/Off preset still knows what to put back.
  p.press(2);
  CHECK_EQ(p.loops(), "110000000");
  p.press(2);
  p.powerCycle();
  checkMigratedFrom11(p);
}

SCENARIO("storage: a pedal coming from firmware 1.1 keeps what it had") {
  migrateFrom11(0x00);
}

SCENARIO("storage: the same with FF where 1.1 never wrote") { migrateFrom11(0xff); }

SCENARIO("storage: the same with A5 where 1.1 never wrote") { migrateFrom11(0xa5); }

SCENARIO("storage: settings of the first round of 1.2 (TSE2) are kept") {
  Pedal p;
  const uint8_t settings[] = {'T', 'S', 'E', '2', 0x58, 0x02, // beatMs 600
                              0x2c, 0x01,                    // longPressMs 300
                              0, 1, 0, 0,                    // USB, remote off
                              0xc2, 0x01,                    // doubleTapMs 450
                              3,                             // taeChannel
                              0, 1, 31, 64, 95, 83, 84,      // taeCc
                              0xee, 0xee};                   // never written
  memcpy(p.fram() + layout::SETTINGS, settings, sizeof(settings));
  p.boot();
  const char *expected = "beat 600 long 300 thru 0 sendTo 1 remote 0 clock 0 dtap 450 "
                         "taeCh 3 taeCc 00 01 1F 40 5F 53 54 pairs 1";
  CHECK_EQ(settingsText(p.settings()), expected);
  CHECK_EQ(marker(p, layout::SETTINGS), "TSE3");
  p.powerCycle();
  CHECK_EQ(settingsText(p.settings()), expected);
}

SCENARIO("storage: settings that can't be are put right at power-on") {
  Pedal p;
  p.factory();
  Settings bad = storedSettings(p);
  bad.longPressMs = 5000;
  bad.doubleTapMs = 10;
  bad.sendTo = (SEND_TO)9;
  bad.remoteChannel = 99;
  bad.taeChannel = 0;
  bad.taeCc[0] = 40; // the TAE takes 1-31 and 64-95
  bad.taeCc[1] = 96;
  bad.footPairs = 7;
  bad.beatMs = 5;
  memcpy(p.fram() + layout::SETTINGS, &bad, sizeof(bad));
  p.boot();
  CHECK_EQ(settingsText(p.settings()),
           "beat 200 long 1500 thru 0 sendTo 0 remote 0 clock 0 dtap 150 taeCh 1 "
           "taeCc 00 00 52 53 54 55 56 pairs 1");
  // The tempo is kept within 30 to 300 BPM.
  CHECK_EQ(p.display.text("pInf2"), "300");
}

SCENARIO("storage: a state that can't be is put right at power-on") {
  Pedal p;
  p.factory();
  memset(p.fram() + layout::STATE, 0xff, 42);
  p.fram()[layout::OPTIONS + 3] = 0xff;
  p.boot();
  CHECK_EQ(p.state().loops, 0x1ff);
  CHECK_EQ(p.state().bank, 0);
  CHECK_EQ(p.state().hasActivePreset, 0);
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
  CHECK_EQ(p.state().flowPosition, PRESETS_MODE);
  CHECK_EQ(p.state().rackPage, 0);
  CHECK_EQ(p.state().rackToggle, 0);
  CHECK_EQ(hex(std::vector<uint8_t>(p.state().loopOwners, p.state().loopOwners + 9)),
           "00 00 00 00 00 00 00 00 00");
  // Only an On/Off preset can be on.
  CHECK_EQ(hex(std::vector<uint8_t>(p.state().presetsOn, p.state().presetsOn + 16)),
           "08 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00");
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  for (int sw = 1; sw <= 8; sw++) {
    p.press(sw);
  }
}

SCENARIO("storage: links and slots that can't be are no links at power-on") {
  Pedal p;
  p.factory();
  memset(p.fram() + layout::LINKS, 0xff, 256);
  memset(p.fram() + layout::VIEWS, 0xff, 48);
  p.storeLink(1, LINK_PRESET, 3);
  p.storeLink(2, LINK_LOOP, 9);
  p.storeLink(3, LINK_LOOP, 8);
  p.storeSlot(0, 0, LINK_FUNCTION, VIEW_FUNCTION_COUNT);
  p.storeSlot(0, 1, LINK_FUNCTION, FUNCTION_SAVE);
  p.boot();
  CHECK_EQ(p.display.attr("loop1.picc"), "2");
  CHECK_EQ(p.display.attr("loop2.picc"), "2");
  CHECK_EQ(p.display.attr("loop3.picc"), std::to_string(PIC_MAIN_LOOP));
  p.sysex(REQUEST_VIEW_STATE, {0});
  CHECK_EQ(hex(p.sysexOut()[0]),
           "17 07 00 00 00 05 04 00 00 00 00 00 00 00 00 00 00 00 00");
  for (int sw = 1; sw <= 8; sw++) {
    p.press(sw);
  }
}

SCENARIO("storage: after a power cycle everything is as it was left") {
  Pedal p;
  p.factory();
  p.storeRackPreset(17, "LEAD", "001100001");
  p.storePreset(24, makePreset("SCENE", {loopsMsg(PRESS, "110000000")}));
  p.storePreset(25, makePreset("BOOST", {loopsMsg(PRESS, "----1----")}), true);
  p.storeLink(26, LINK_LOOP, 6, true);
  p.storeSlot(2, 5, LINK_RACK, 17);
  storeFlow(p, {PRESETS_MODE, VIEW_2_MODE});
  p.boot();
  // Bank 3, its Scene, the On/Off preset on, a loop by hand.
  p.pressPair(2, 3);
  p.pressPair(2, 3);
  p.pressPair(2, 3);
  p.press(1);
  p.press(2);
  p.touch(MAIN_R7);
  // Settings, on their pages.
  p.open(DEVICE_PAGE);
  p.touchDown(DEVICE_LPRESS_P);
  p.touchUp(DEVICE_LPRESS_P);
  p.touchDown(DEVICE_DTAP_M);
  p.touchUp(DEVICE_DTAP_M);
  p.open(MIDI_PAGE);
  p.touch(MIDI_THRU_H);
  p.touch(MIDI_SEND_TO_H);
  p.touchDown(MIDI_REMOTE_M);
  p.touchUp(MIDI_REMOTE_M);
  p.touch(MIDI_TAE_BTN);
  p.touchDown(TAE_CH_P);
  p.touchUp(TAE_CH_P);
  p.touchDown(TAE_F6_M);
  p.touchUp(TAE_F6_M);
  p.open(TEMPO_PAGE);
  p.touchDown(TEMPO_BPM_P);
  p.touchUp(TEMPO_BPM_P);
  p.touch(TEMPO_CLOCK_H);
  p.home();
  // A view and a link from the editor.
  p.sysex(SEND_VIEW_STATE, {1, LINK_LOOP, 0, LINK_FUNCTION, FUNCTION_TAP, 0, 0, 0, 0,
                            0, 0, 0, 0, 0, 0, LINK_PRESET, 24});
  // Rack mode, its third page, a rack preset toggled on; Presets is the view
  // before.
  enterRackMode(p);
  p.touchDown(PERF_RACK_PAGE_P);
  p.touchUp(PERF_RACK_PAGE_P);
  p.touchDown(PERF_RACK_PAGE_P);
  p.touchUp(PERF_RACK_PAGE_P);
  p.press(2);
  p.run(100);

  std::string settings = settingsText(p.settings());
  std::string state = stateText(p.state());
  CHECK_EQ(settings, "beat 496 long 550 thru 1 sendTo 1 remote 15 clock 1 dtap 275 "
                     "taeCh 2 taeCc 50 51 52 53 54 55 55 pairs 1");
  // The On/Off preset is on and holds L5; the rack toggle goes back to L1,
  // L2, L5 and S1.
  CHECK_EQ(state, "loops 268 after 3 before 0 bank 3 active 1/24 on 00 00 00 02 00 "
                  "00 00 00 00 00 00 00 00 00 00 00 owners 00 00 00 00 1A 00 00 00 "
                  "00 mode 2 rackPage 2 rackToggle 18/147 previous 0");
  std::string links = hex(std::vector<uint8_t>(p.fram() + layout::LINKS,
                                               p.fram() + layout::LINKS + 256));
  std::string views = viewBytes(p, 0) + viewBytes(p, 1) + viewBytes(p, 2);

  p.powerCycle();
  CHECK_EQ(settingsText(p.settings()), settings);
  CHECK_EQ(stateText(p.state()), state);
  CHECK_EQ(hex(std::vector<uint8_t>(p.fram() + layout::LINKS,
                                    p.fram() + layout::LINKS + 256)),
           links);
  CHECK_EQ(viewBytes(p, 0) + viewBytes(p, 1) + viewBytes(p, 2), views);
  // The page of its view, drawn; the rack has its loops.
  CHECK_EQ(p.display.page(), PERF_RACK_PAGE);
  CHECK_EQ(p.display.text("pageT"), "016-023");
  CHECK_EQ(p.display.text("fs1"), "LEAD");
  CHECK_EQ(p.display.attr("fs1.picc"), "27");
  CHECK_EQ(p.display.text("loopsT"), "3 4 S2");
  CHECK(p.bootDin.find(rackPair("001100001")) != std::string::npos);
  // And it goes on from there: the toggle off puts the loops back, the link
  // is still momentary, the view still has its slots.
  p.press(2);
  CHECK_EQ(p.loops(), "110010010");
  toPresets(p);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  CHECK_EQ(p.display.text("pInf0"), "03");
  CHECK_EQ(p.display.attr("loop0.picc"), "3");
  CHECK_EQ(p.display.attr("loop1.picc"), "3");
  p.down(3);
  p.run(100);
  CHECK_EQ(p.loops(), "110010110");
  p.up(3);
  p.run(100);
  CHECK_EQ(p.loops(), "110010010");
  enterViews(p);
  CHECK_EQ(p.display.text("fs0"), "L1");
  CHECK_EQ(p.display.text("fs1"), "TAP 121");
  CHECK_EQ(p.display.text("fs7"), "SCENE");
}

SCENARIO("storage: the Teensy restarts while the display stays on its page") {
  Pedal p;
  p.boot();
  enterRackMode(p);
  p.open(MENU_PAGE);
  p.open(DEVICE_PAGE);
  // As after a firmware upload: the display shows device, the pedal is in
  // Rack mode.
  size_t before = p.display.commands.size();
  p.boot(DISPLAY_STAYS_ON);
  // The page is asked for first, and nothing is drawn before it reports.
  CHECK_EQ(p.display.commands[before].text, "page 14");
  CHECK_EQ(p.display.errors.size(), 0);
  CHECK_EQ(p.state().footswitchMode, RACK_MODE);
  CHECK_EQ(p.display.page(), PERF_RACK_PAGE);
  CHECK_EQ(p.display.text("pageT"), "000-007");
}

SCENARIO("storage: the Teensy restarts in every view while the display shows a setup page") {
  Pedal p;
  storeEightScenes(p);
  p.boot();
  const uint8_t views[] = {MAIN_PAGE, PERF_LOOPS_PAGE, PERF_RACK_PAGE, PERF_USER_PAGE};
  for (uint8_t view : views) {
    for (uint8_t shown : {MENU_PAGE, DEVICE_PAGE, LOOP_NAMES_PAGE}) {
      p.open(view);
      CHECK_EQ(p.display.page(), view);
      p.open(MENU_PAGE);
      p.open(shown);
      size_t before = p.display.commands.size();
      p.boot(DISPLAY_STAYS_ON);
      // The view's page is asked for before anything is drawn.
      CHECK_EQ(p.display.commands[before].text, "page " + std::to_string(view));
      CHECK_EQ(p.display.page(), view);
      CHECK_EQ(p.page(), view);
    }
  }
  CHECK_EQ(p.display.errors.size(), 0);
  p.open(MAIN_PAGE);
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
  toPresets(p);
  p.press(1);
  CHECK_EQ(p.display.attr("loop0.picc"), "3");
}

SCENARIO("storage: a display that starts seconds after the Teensy is drawn then") {
  Pedal p;
  storeEightScenes(p);
  p.boot();
  enterRackMode(p);
  p.boot(DISPLAY_ABSENT);
  p.press(1); // a rack preset, toggled before there is a display
  p.display.powerOn();
  p.run(3000);
  CHECK_EQ(p.display.page(), PERF_RACK_PAGE);
  CHECK_EQ(p.display.text("pageT"), "000-007");
  CHECK_EQ(p.display.attr("fs0.picc"), "27");
  CHECK_EQ(p.display.errors.size(), 0);
}

SCENARIO("storage: a cold start draws main after the display has started") {
  Pedal p;
  storeEightScenes(p);
  p.boot();
  // What was sent while the display started is lost on it; after its
  // startup message the page comes first, then its fill.
  CHECK_EQ(p.display.commands[0].text, "page 0");
  CHECK_EQ(p.display.text("loop0"), "A");
  CHECK_EQ(p.display.text("pInf0"), "00");
  CHECK_EQ(p.display.text("pInf2"), "120");
}

SCENARIO("storage: without a display the pedal still plays") {
  Pedal p;
  storeEightScenes(p);
  p.boot(DISPLAY_ABSENT);
  p.press(1);
  p.pressPair(2, 3);
  p.pressPair(1, 2);
  p.press(5, 700);
  CHECK_EQ(p.din(), sceneCc(1) + ", " + sceneCc(5));
}

SCENARIO("storage: the display restarts on its own and is drawn again") {
  Pedal p;
  storeEightScenes(p);
  p.boot();
  enterLoopsMode(p);
  p.press(1);
  // Its startup message, then its first page.
  p.display.powerOn();
  p.run(600);
  CHECK_EQ(p.display.page(), PERF_LOOPS_PAGE);
  CHECK_EQ(p.display.attr("fs0.picc"), "25");
  CHECK_EQ(p.state().footswitchMode, LOOPS_MODE);
}

SCENARIO("storage: noise from the display costs one message at most") {
  Pedal p;
  storeEightScenes(p);
  p.boot();
  // A stray terminator, a message longer than any, a lone zero.
  p.display.send({0xff});
  p.display.send({0x65, 0x00});
  p.display.send(std::vector<uint8_t>(100, 0x41));
  p.display.send({0xff, 0xff, 0xff});
  p.display.send({0x00, 0xff, 0xff, 0xff});
  p.display.send({0x66, 0xff, 0xff, 0xff});
  p.display.send({0x65, 0xff, 0xff, 0xff});
  p.display.send({0x23, 0xff, 0xff, 0xff});
  p.display.send({0x23, 0x00, 0x05, 'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J',
                  'K', 'L', 'M', 'N', 'O', 'P', 'Q', 'R', 'S', 0xff, 0xff, 0xff});
  p.run(50);
  p.touch(MAIN_LOOP2);
  CHECK_EQ(p.din(), sceneCc(3));
  // A touch that names a page the pedal is not on is old news.
  p.mark();
  p.display.send({0x65, PERF_LOOPS_PAGE, PERF_LOOPS_FS0, 0x00, 0xff, 0xff, 0xff});
  p.run(50);
  CHECK_EQ(p.loops(), "000000000");
  CHECK_EQ(p.din(), "");
}
