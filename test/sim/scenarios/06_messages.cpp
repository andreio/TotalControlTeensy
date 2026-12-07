// The 14 message types: what each sends (CONTRACT 2, 3).

#include "fixtures.h"

// One preset on switch 1 with these messages; boots.
static void bootWith(Pedal &p, std::initializer_list<Message> messages) {
  p.storePreset(0, makePreset("TEST", messages));
  p.boot();
}

SCENARIO("messages: None sends nothing") {
  Pedal p;
  Message none;
  none.action = PRESS;
  none.ccNumber = 7;
  none.ccValue = 7;
  bootWith(p, {none});
  p.press(1);
  CHECK_EQ(p.din(), "");
  CHECK_EQ(p.usb(), "");
}

SCENARIO("messages: PC on its channel, and on all 16") {
  Pedal p;
  p.storePreset(1, makePreset("ALL", {pc(PRESS, 1, 5, true)}));
  bootWith(p, {pc(PRESS, 3, 12), pc(PRESS, 16, 127)});
  p.press(1);
  CHECK_EQ(p.din(), "C2 0C, CF 7F");
  p.mark();
  p.press(2);
  CHECK_EQ(p.din(), "C0 05, C1 05, C2 05, C3 05, C4 05, C5 05, C6 05, C7 05, "
                    "C8 05, C9 05, CA 05, CB 05, CC 05, CD 05, CE 05, CF 05");
  // 32 bytes fit the port's buffer: the loop didn't wait for them.
  CHECK_EQ(sim::din.blockedMicros, 0);
}

SCENARIO("messages: CC") {
  Pedal p;
  bootWith(p, {cc(PRESS, 1, 7, 100), cc(PRESS, 16, 127, 0)});
  p.press(1);
  CHECK_EQ(p.din(), "B0 07 64, BF 7F 00");
}

SCENARIO("messages: Loops sets, clears, toggles and keeps, in slot order") {
  Pedal p;
  bootWith(p, {loopsMsg(PRESS, "10t-----1"), loopsMsg(PRESS, "t--------")});
  p.touch(MAIN_R1);
  p.touch(MAIN_R2);
  p.touch(MAIN_R3);
  CHECK_EQ(p.loops(), "011100000");
  p.mark();
  p.press(1);
  // L1 on then toggled off, L2 off, L3 toggled off, L4 kept, S2 on.
  CHECK_EQ(p.loops(), "000100001");
  // One CC pair for the whole press.
  CHECK_EQ(p.din(), rackPair("000100001"));
}

SCENARIO("messages: Rack applies a rack preset, all nine loops") {
  Pedal p;
  p.storeRackPreset(100, "LEAD", "001100001");
  bootWith(p, {rackMsg(PRESS, 100)});
  p.touch(MAIN_R0);
  p.mark();
  p.press(1);
  CHECK_EQ(p.loops(), "001100001");
  CHECK_EQ(p.din(), rackPair("001100001"));
  CHECK_EQ(p.state().rackToggle, 0);
  // Again: the loops are the same, and nothing goes to the rack.
  p.mark();
  p.press(1);
  CHECK_EQ(p.din(), "");
}

SCENARIO("messages: Rack with a stale option 1 of an older editor still applies") {
  Pedal p;
  p.storeRackPreset(3, "LEAD", "001100001");
  Message stale = rackMsg(PRESS, 3);
  stale.omni = 1;
  bootWith(p, {stale});
  p.press(1);
  p.press(1);
  CHECK_EQ(p.loops(), "001100001");
  CHECK_EQ(p.state().rackToggle, 0);
}

SCENARIO("messages: Note On with its velocity, and a real Note Off") {
  Pedal p;
  bootWith(p, {noteMsg(PRESS, 2, 60, 100), noteMsg(PRESS, 2, 61, 0),
               noteMsg(RELEASE, 2, 60, 100, true)});
  p.press(1);
  // Velocity 0 would be a Note Off: it goes out as 1.
  CHECK_EQ(p.din(), "91 3C 64, 91 3D 01, 81 3C 00");
}

SCENARIO("messages: Start, Stop, Continue") {
  Pedal p;
  bootWith(p, {realtimeMsg(PRESS, REALTIME_START), realtimeMsg(PRESS, REALTIME_STOP),
               realtimeMsg(PRESS, REALTIME_CONTINUE)});
  p.press(1);
  CHECK_EQ(p.din(), "FA, FC, FB");
}

SCENARIO("messages: Delay holds back the rest, and the rack's pair comes last") {
  Pedal p;
  bootWith(p, {cc(PRESS, 1, 20, 1), loopsMsg(PRESS, "100000000"),
               delayMsg(PRESS, 20), cc(PRESS, 1, 21, 2)});
  double start = p.ms();
  p.down(1);
  p.run(150);
  CHECK_EQ(p.din(), "B0 14 01");
  // The press shows at once.
  CHECK_EQ(p.display.attr("loop0.picc"), "3");
  p.run(200);
  CHECK_EQ(p.din(), "B0 14 01, B0 15 02, " + rackPair("100000000"));
  std::vector<MidiOut> sent = p.dinMessages();
  CHECK_BETWEEN(sent[1].ms - start, 60 + 200 - 1, 60 + 200 + 2);
  CHECK_EQ(p.display.attr("r0.picc"), "3");
}

SCENARIO("messages: Delay doesn't block, and the next fire sends what waits first") {
  Pedal p;
  p.storePreset(1, makePreset("NEXT", {cc(PRESS, 1, 30, 3)}));
  bootWith(p, {cc(PRESS, 1, 20, 1), delayMsg(PRESS, 100), cc(PRESS, 1, 21, 2)});
  p.down(1);
  p.run(100);
  // A second while the delay runs: the display is served, a loop can be
  // toggled by hand.
  p.touch(MAIN_R4);
  CHECK_EQ(p.loops(), "000010000");
  CHECK_EQ(p.din(), "B0 14 01, " + rackPair("000010000"));
  p.mark();
  double start = p.ms();
  p.down(2);
  p.run(100);
  // What waited, then the new preset's own.
  CHECK_EQ(p.din(), "B0 15 02, B0 1E 03, " + rackPair("000000000"));
  CHECK_BETWEEN(firstDinAfter(p, start), 59, 61.5);
  p.up(1);
  p.up(2);
  p.run(1200);
  CHECK_EQ(p.din(), "B0 15 02, B0 1E 03, " + rackPair("000000000"));
}

SCENARIO("messages: Bank up, down and jump, after the other messages") {
  Pedal p;
  p.storePreset(1, makePreset("DOWN", {bankMsg(PRESS, BANK_OPTION_DOWN)}));
  p.storePreset(2, makePreset("JUMP", {bankMsg(PRESS, BANK_OPTION_JUMP, 7)}));
  p.storePreset(8 + 1, makePreset("DOWN", {bankMsg(PRESS, BANK_OPTION_DOWN)}));
  bootWith(p, {bankMsg(PRESS, BANK_OPTION_UP), cc(PRESS, 1, 20, 1)});
  p.press(1);
  CHECK_EQ(p.state().bank, 1);
  CHECK_EQ(p.din(), "B0 14 01");
  p.press(2);
  CHECK_EQ(p.state().bank, 0);
  p.press(2);
  CHECK_EQ(p.state().bank, 15);
  p.pressPair(2, 3);
  p.press(3);
  CHECK_EQ(p.state().bank, 7);
  CHECK_EQ(p.display.text("pInf0"), "07");
  // Nothing went to the rack.
  CHECK_EQ(p.din(), "B0 14 01");
}

SCENARIO("messages: Preset engages or toggles its target, without recursion") {
  Pedal p;
  p.factory();
  // Bank 1: a Scene that would call back, and an On/Off preset.
  p.storePreset(8, makePreset("TARGET", {cc(PRESS, 1, 30, 1),
                                         presetMsg(PRESS, 0), cc(RELEASE, 1, 31, 1)}));
  p.storePreset(9, makePreset("ONOFF", {cc(PRESS, 1, 40, 127),
                                        cc(SECOND_PRESS, 1, 40, 0)}),
                true);
  p.storePreset(0, makePreset("ENGAGE", {cc(PRESS, 1, 20, 1), presetMsg(PRESS, 8),
                                         cc(PRESS, 1, 21, 2)}));
  p.storePreset(1, makePreset("ENG ON", {presetMsg(PRESS, 9)}));
  p.storePreset(2, makePreset("TGL ON", {presetMsg(PRESS, 9, true)}));
  p.boot();
  p.press(1);
  // Its own messages around the target's Press messages; the target's own
  // Preset message is ignored, and so is its Release.
  CHECK_EQ(p.din(), "B0 14 01, B0 1E 01, B0 15 02");
  CHECK_EQ(p.state().activePreset, 8);
  CHECK_EQ(p.state().hasActivePreset, 1);
  // Engage leaves an On/Off preset that is on as it is; Toggle flips it.
  p.mark();
  p.press(2);
  CHECK_EQ(p.din(), "B0 28 7F");
  p.press(2);
  CHECK_EQ(p.din(), "B0 28 7F");
  p.press(3);
  CHECK_EQ(p.din(), "B0 28 7F, B0 28 00");
  p.press(3);
  CHECK_EQ(p.din(), "B0 28 7F, B0 28 00, B0 28 7F");
}

SCENARIO("messages: PC Scroll counts up and down within its range") {
  Pedal p;
  p.storePreset(1, makePreset("DOWN", {pcScroll(PRESS, 2, 5, 7, true)}));
  p.storePreset(2, makePreset("PC", {pc(PRESS, 2, 6)}));
  p.storePreset(3, makePreset("OTHER", {pcScroll(PRESS, 3, 0, 127, true)}));
  bootWith(p, {pcScroll(PRESS, 2, 5, 7)});
  // No program sent yet: up starts at the low end.
  for (int i = 0; i < 4; i++) {
    p.press(1);
  }
  CHECK_EQ(p.din(), "C1 05, C1 06, C1 07, C1 05");
  p.mark();
  for (int i = 0; i < 3; i++) {
    p.press(2);
  }
  // From 5 down is out of the range: the high end.
  CHECK_EQ(p.din(), "C1 07, C1 06, C1 05");
  // Any PC on the channel counts.
  p.mark();
  p.press(3);
  p.press(1);
  CHECK_EQ(p.din(), "C1 06, C1 07");
  // Another channel has its own count, and none yet: down starts high.
  p.mark();
  p.press(4);
  p.press(4);
  CHECK_EQ(p.din(), "C2 7F, C2 7E");
}

SCENARIO("messages: CC Scroll steps and wraps within its range") {
  Pedal p;
  p.storePreset(1, makePreset("DOWN", {ccScroll(PRESS, 1, 11, 0, 100, 40, true)}));
  p.storePreset(2, makePreset("CC", {cc(PRESS, 1, 11, 50)}));
  bootWith(p, {ccScroll(PRESS, 1, 11, 0, 100, 40)});
  for (int i = 0; i < 4; i++) {
    p.press(1);
  }
  CHECK_EQ(p.din(), "B0 0B 00, B0 0B 28, B0 0B 50, B0 0B 00");
  p.mark();
  for (int i = 0; i < 3; i++) {
    p.press(2);
  }
  // 0 - 40 is below the range: the high end; then down from there.
  CHECK_EQ(p.din(), "B0 0B 64, B0 0B 3C, B0 0B 14");
  // Any CC of that number on the channel counts.
  p.mark();
  p.press(3);
  p.press(1);
  CHECK_EQ(p.din(), "B0 0B 32, B0 0B 5A");
}

SCENARIO("messages: TAE sends a rig as a PC and a function as its CC") {
  Pedal p;
  p.storePreset(1, makePreset("DLY", {taeMsg(PRESS, TAE_FUNCTION_DELAY, TAE_STATE_TOGGLE)}));
  p.storePreset(2, makePreset("ON", {taeMsg(PRESS, TAE_FUNCTION_FX_LOOP, TAE_STATE_ON),
                                     taeMsg(PRESS, TAE_FUNCTION_LINE_EQ, TAE_STATE_OFF)}));
  bootWith(p, {taeMsg(PRESS, TAE_FUNCTION_RIG, 3)});
  // Defaults: channel 1, FX LOOP 80 .. LINE EQ 86.
  p.press(1);
  CHECK_EQ(p.din(), "C0 02");
  p.mark();
  p.press(2);
  p.press(2);
  p.press(2);
  CHECK_EQ(p.din(), "B0 53 7F, B0 53 00, B0 53 7F");
  p.mark();
  p.press(3);
  CHECK_EQ(p.din(), "B0 50 7F, B0 56 00");
}

SCENARIO("messages: TAE uses the channel and CCs of the tae page") {
  Pedal p;
  p.storePreset(1, makePreset("DLY", {taeMsg(PRESS, TAE_FUNCTION_DELAY, TAE_STATE_ON)}));
  p.storePreset(2, makePreset("COMP", {taeMsg(PRESS, TAE_FUNCTION_COMP, TAE_STATE_ON)}));
  bootWith(p, {taeMsg(PRESS, TAE_FUNCTION_RIG, 10)});
  p.open(MIDI_PAGE);
  p.touch(MIDI_TAE_BTN);
  CHECK_EQ(p.display.page(), TAE_PAGE);
  CHECK_EQ(p.display.text("chT"), "1");
  CHECK_EQ(p.display.text("f3T"), "83");
  for (int i = 0; i < 4; i++) {
    p.touchDown(TAE_CH_P);
    p.touchUp(TAE_CH_P);
  }
  // DELAY (function 4, the fourth after RIG): 83 -> 84.
  p.touchDown(TAE_F3_P);
  p.touchUp(TAE_F3_P);
  CHECK_EQ(p.display.text("chT"), "5");
  CHECK_EQ(p.display.text("f3T"), "84");
  // COMP: down from 82 to OFF, past the numbers the TAE doesn't take.
  p.touchDown(TAE_F2_M);
  p.run(8000);
  p.touchUp(TAE_F2_M);
  CHECK_EQ(p.display.text("f2T"), "OFF");
  CHECK_EQ(p.settings().taeCc[2], 0);
  p.home();
  p.mark();
  p.press(1);
  p.press(2);
  p.press(3);
  // A function whose CC is off sends nothing.
  CHECK_EQ(p.din(), "C4 09, B4 54 7F");
}

SCENARIO("messages: View (Mode) switches the footswitches at the end of the fire") {
  Pedal p;
  p.storePreset(1, makePreset("VIEW 1", {modeMsg(PRESS, VIEW_1_MODE)}));
  bootWith(p, {modeMsg(PRESS, LOOPS_MODE), cc(PRESS, 1, 20, 1)});
  p.press(1);
  p.run(60);
  CHECK_EQ(p.din(), "B0 14 01");
  CHECK_EQ(p.state().footswitchMode, LOOPS_MODE);
  CHECK_EQ(p.state().flowPosition, PRESETS_MODE);
  CHECK_EQ(p.display.page(), PERF_LOOPS_PAGE);
  // The release came in Loops mode: it toggled nothing.
  CHECK_EQ(p.loops(), "000000000");
  toPresets(p);
  p.press(2);
  p.run(60);
  CHECK_EQ(p.state().footswitchMode, VIEW_1_MODE);
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
}

SCENARIO("messages: they go to DIN, USB or both; the rack link stays on DIN") {
  Pedal p;
  bootWith(p, {pc(PRESS, 1, 5), cc(PRESS, 1, 7, 100), noteMsg(PRESS, 1, 60, 100),
               noteMsg(PRESS, 1, 60, 0, true), realtimeMsg(PRESS, REALTIME_START),
               pcScroll(PRESS, 2, 0, 127), ccScroll(PRESS, 2, 9, 0, 127, 1),
               loopsMsg(PRESS, "100000000")});
  const std::string all = "C0 05, B0 07 64, 90 3C 64, 80 3C 00, FA, C1 00, B1 09 00";
  p.press(1);
  CHECK_EQ(p.din(), all + ", " + rackPair("100000000"));
  CHECK_EQ(p.usb(), "");
  p.open(MIDI_PAGE);
  CHECK_EQ(p.display.text("sendTo"), "DIN");
  p.touch(MIDI_SEND_TO_H);
  CHECK_EQ(p.display.text("sendTo"), "USB");
  p.home();
  p.touch(MAIN_R0);
  p.mark();
  p.press(1);
  CHECK_EQ(p.usb(), "C0 05, B0 07 64, 90 3C 64, 80 3C 00, FA, C1 01, B1 09 01");
  CHECK_EQ(p.din(), rackPair("100000000"));
  p.open(MIDI_PAGE);
  p.touch(MIDI_SEND_TO_H);
  CHECK_EQ(p.display.text("sendTo"), "DIN+USB");
  p.home();
  p.mark();
  p.press(1);
  CHECK_EQ(p.usb(), "C0 05, B0 07 64, 90 3C 64, 80 3C 00, FA, C1 02, B1 09 02");
  CHECK_EQ(p.din(), "C0 05, B0 07 64, 90 3C 64, 80 3C 00, FA, C1 02, B1 09 02");
}

SCENARIO("messages: a preset of types this firmware doesn't know sends nothing") {
  Pedal p;
  Message unknown;
  unknown.type = (MSG_TYPE)14;
  unknown.action = PRESS;
  Message later;
  later.type = (MSG_TYPE)127;
  later.action = (MSG_ACTION)9;
  bootWith(p, {unknown, later, cc(PRESS, 1, 20, 1)});
  p.press(1);
  CHECK_EQ(p.din(), "B0 14 01");
}
