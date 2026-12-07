// SysEx from the web editor (CONTRACT-LINKS 5, 11.1.5): round trips, and
// messages that are too short, too long or not ours.

#include "fixtures.h"
#include <cstring>

static const size_t ID_SIZE = 19; // index, preset name, bank name

template <class T> static std::vector<uint8_t> bytesOf(const T &value) {
  const uint8_t *bytes = (const uint8_t *)&value;
  return std::vector<uint8_t>(bytes, bytes + sizeof(T));
}

static void setName(PresetName target, const char *name) {
  memset(target, 0, sizeof(PresetName));
  strncpy(target, name, sizeof(PresetName) - 1);
}

static std::vector<uint8_t> presetState(uint8_t index, const char *bankName,
                                        const ControllerPreset &preset) {
  ControllerState state;
  state.index = index;
  setName(state.bankName, bankName);
  state.preset = preset;
  return bytesOf(state);
}

// A preset that uses every field of a message.
static ControllerPreset busyPreset() {
  return makePreset("VERSE",
                    {pc(PRESS, 16, 127, true), cc(RELEASE, 3, 7, 100),
                     loopsMsg(LONG_PRESS, "10t-10t-1"), rackMsg(SECOND_PRESS, 127, true),
                     ccScroll(DOUBLE_TAP, 9, 11, 5, 120, 64, true),
                     taeMsg(ON_LEAVE, TAE_FUNCTION_LINE_EQ, TAE_STATE_TOGGLE),
                     tapMsg(2, 64), modeMsg(LONG_PRESS_RELEASE, VIEW_3_MODE)},
                    "VERSE ON");
}

SCENARIO("sysex: a preset round trip, with its options and its link") {
  Pedal p;
  p.boot();
  std::vector<uint8_t> sent = presetState(10, "SONGS", busyPreset());
  sent.push_back(ON_OFF_OPTION);
  sent.push_back(LINK_LOOP | LINK_MOMENTARY);
  sent.push_back(3);
  CHECK_EQ(sent.size(), 167);
  p.sysex(SEND_CONTROLLER_PRESET_STATE, sent);
  // The answer is the list of presets, with the new names in it.
  std::vector<std::vector<uint8_t>> out = p.sysexOut();
  CHECK_EQ(out.size(), 1);
  CHECK_EQ(out[0].size(), 2 + 128 * ID_SIZE);
  CHECK_EQ(out[0][0], 23);
  CHECK_EQ(out[0][1], RECEIVE_CONTROLLER_PRESET_IDS);
  const uint8_t *id = out[0].data() + 2 + 10 * ID_SIZE;
  CHECK_EQ(id[0], 10);
  CHECK_EQ(std::string((const char *)id + 1), "VERSE");
  CHECK_EQ(std::string((const char *)id + 10), "SONGS");
  // Stored where it belongs.
  ControllerPreset stored = p.storedPreset(10);
  ControllerPreset busy = busyPreset();
  CHECK(!memcmp(&stored, &busy, sizeof(ControllerPreset)));
  CHECK_EQ(p.fram()[layout::OPTIONS + 10], 1);
  CHECK_EQ(p.fram()[layout::LINKS + 20], LINK_LOOP | LINK_MOMENTARY);
  CHECK_EQ(p.fram()[layout::LINKS + 21], 3);
  CHECK_EQ(std::string((const char *)p.fram() + layout::BANK_NAMES + 9), "SONGS");
  // The pedal follows the editor to the preset's bank, and shows the link.
  CHECK_EQ(p.state().bank, 1);
  CHECK_EQ(p.display.text("pInf1"), "SONGS");
  CHECK_EQ(p.display.text("loop2"), "L4");
  CHECK_EQ(p.display.attr("loop2.picc"), std::to_string(PIC_MAIN_LOOP));
  // Read back: the same bytes.
  p.mark();
  p.sysex(REQUEST_CONTROLLER_PRESET_STATE, {10});
  out = p.sysexOut();
  CHECK_EQ(out.size(), 1);
  CHECK_EQ(out[0][1], RECEIVE_CONTROLLER_PRESET_STATE);
  CHECK_EQ(hex(std::vector<uint8_t>(out[0].begin() + 2, out[0].end())), hex(sent));
}

SCENARIO("sysex: an older editor's preset leaves the options and the link alone") {
  Pedal p;
  p.boot();
  std::vector<uint8_t> full = presetState(3, "B", busyPreset());
  full.push_back(ON_OFF_OPTION);
  full.push_back(LINK_RACK);
  full.push_back(100);
  p.sysex(SEND_CONTROLLER_PRESET_STATE, full);
  // 164 bytes: the state alone. 165: with the options byte of firmware 1.1.
  std::vector<uint8_t> old = presetState(3, "B", makePreset("OLD", {}));
  p.sysex(SEND_CONTROLLER_PRESET_STATE, old);
  CHECK_EQ(std::string(p.storedPreset(3).presetName), "OLD");
  CHECK_EQ(p.fram()[layout::OPTIONS + 3], 1);
  CHECK_EQ(p.fram()[layout::LINKS + 6], LINK_RACK);
  CHECK_EQ(p.fram()[layout::LINKS + 7], 100);
  old.push_back(0);
  p.sysex(SEND_CONTROLLER_PRESET_STATE, old);
  CHECK_EQ(p.fram()[layout::OPTIONS + 3], 0);
  CHECK_EQ(p.fram()[layout::LINKS + 6], LINK_RACK);
  // A link type without its target is no link to store.
  old.push_back(LINK_LOOP);
  p.sysex(SEND_CONTROLLER_PRESET_STATE, old);
  CHECK_EQ(p.fram()[layout::LINKS + 6], LINK_RACK);
}

SCENARIO("sysex: a link that can't be is stored as no link") {
  Pedal p;
  p.boot();
  struct Case {
    uint8_t type, target, storedType, storedTarget;
  };
  const Case cases[] = {
      {LINK_LOOP, 8, LINK_LOOP, 8},
      {LINK_LOOP, 9, LINK_NONE, 0},       // there are 9 loops
      {LINK_RACK | LINK_MOMENTARY, 127, LINK_RACK | LINK_MOMENTARY, 127},
      {LINK_PRESET, 5, LINK_NONE, 0},     // only a slot of a view
      {LINK_FUNCTION, 1, LINK_NONE, 0},
      {0x3f, 0, LINK_NONE, 0},
      {LINK_NONE | LINK_MOMENTARY, 0, LINK_NONE, 0},
  };
  for (const Case &next : cases) {
    std::vector<uint8_t> state = presetState(0, "", makePreset("A", {}));
    state.push_back(0);
    state.push_back(next.type);
    state.push_back(next.target);
    p.sysex(SEND_CONTROLLER_PRESET_STATE, state);
    CHECK_EQ(p.fram()[layout::LINKS], next.storedType);
    CHECK_EQ(p.fram()[layout::LINKS + 1], next.storedTarget);
  }
}

SCENARIO("sysex: a rack preset round trip") {
  Pedal p;
  p.boot();
  RackState state;
  state.index = 127;
  setName(state.bankName, "RACKBANK");
  setName(state.preset.presetName, "LEAD");
  const LOOP_TOGGLE loops[9] = {SET, UNSET, SET, UNSET, UNSET, UNSET, UNSET, SET, SET};
  memcpy(state.preset.loops, loops, sizeof(loops));
  std::vector<uint8_t> sent = bytesOf(state);
  CHECK_EQ(sent.size(), 28);
  p.sysex(SEND_RACK_PRESET_STATE, sent);
  std::vector<std::vector<uint8_t>> out = p.sysexOut();
  CHECK_EQ(out.size(), 1);
  CHECK_EQ(out[0][1], RECEIVE_RACK_PRESET_IDS);
  CHECK_EQ(out[0].size(), 2 + 128 * ID_SIZE);
  CHECK_EQ(std::string((const char *)out[0].data() + 2 + 127 * ID_SIZE + 1), "LEAD");
  CHECK_EQ(std::string(p.storedRackPreset(127).presetName), "LEAD");
  CHECK_EQ(p.storedRackPreset(127).loops[8], SET);
  CHECK_EQ(std::string((const char *)p.fram() + layout::RACK_BANK_NAMES + 15 * 9),
           "RACKBANK");
  // A rack preset doesn't move the pedal's bank.
  CHECK_EQ(p.state().bank, 0);
  p.mark();
  p.sysex(REQUEST_RACK_PRESET_STATE, {127});
  out = p.sysexOut();
  CHECK_EQ(out.size(), 1);
  CHECK_EQ(out[0][1], RECEIVE_RACK_PRESET_STATE);
  CHECK_EQ(hex(std::vector<uint8_t>(out[0].begin() + 2, out[0].end())), hex(sent));
  p.mark();
  p.sysex(REQUEST_RACK_PRESET_IDS);
  CHECK_EQ(p.sysexOut().size(), 1);
  CHECK_EQ(p.sysexOut()[0][1], RECEIVE_RACK_PRESET_IDS);
}

SCENARIO("sysex: the loop names round trip, and show at once") {
  Pedal p;
  p.boot();
  PresetName names[9] = {};
  const char *const NAMES[9] = {"COMP", "DRIVE", "FUZZ", "CHORUS", "DELAY",
                                "REVERB", "TREMOLO", "CLEAN", "LEADCHAN"};
  for (int i = 0; i < 9; i++) {
    setName(names[i], NAMES[i]);
  }
  std::vector<uint8_t> sent((const uint8_t *)names, (const uint8_t *)names + sizeof(names));
  CHECK_EQ(sent.size(), 81);
  p.sysex(SEND_RACK_LOOP_NAMES, sent);
  std::vector<std::vector<uint8_t>> out = p.sysexOut();
  CHECK_EQ(out.size(), 1);
  CHECK_EQ(out[0][1], RECEIVE_RACK_LOOP_NAMES);
  CHECK_EQ(hex(std::vector<uint8_t>(out[0].begin() + 2, out[0].end())), hex(sent));
  CHECK_EQ(p.display.text("r0"), "COMP");
  CHECK_EQ(p.display.text("r8"), "LEADCHAN");
  CHECK(!memcmp(p.fram() + layout::LOOP_NAMES, names, sizeof(names)));
  p.mark();
  p.sysex(REQUEST_RACK_LOOP_NAMES);
  out = p.sysexOut();
  CHECK_EQ(out.size(), 1);
  CHECK_EQ(hex(std::vector<uint8_t>(out[0].begin() + 2, out[0].end())), hex(sent));
}

SCENARIO("sysex: a view round trip, and the view that shows is redrawn") {
  Pedal p;
  p.boot();
  enterViews(p);
  CHECK_EQ(p.display.text("fs4"), "L1");
  // What a pedal without views starts with.
  p.sysex(REQUEST_VIEW_STATE, {0});
  std::vector<std::vector<uint8_t>> out = p.sysexOut();
  CHECK_EQ(out.size(), 1);
  CHECK_EQ(hex(out[0]), "17 07 00 04 00 04 01 04 02 04 03 01 00 01 01 01 02 01 03");
  p.mark();
  p.sysex(REQUEST_VIEW_STATE, {2});
  CHECK_EQ(hex(p.sysexOut()[0]), "17 07 02 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00");
  // Every slot type; a momentary loop and rack preset.
  const std::vector<uint8_t> view = {0,
                                     LINK_LOOP | LINK_MOMENTARY, 8,
                                     LINK_RACK | LINK_MOMENTARY, 127,
                                     LINK_PRESET, 127,
                                     LINK_BANK_PRESET, 7,
                                     LINK_FUNCTION, FUNCTION_SAVE,
                                     LINK_NONE, 0,
                                     LINK_FUNCTION, FUNCTION_TAP,
                                     LINK_LOOP, 0};
  p.mark();
  p.sysex(SEND_VIEW_STATE, view);
  out = p.sysexOut();
  CHECK_EQ(out.size(), 1);
  CHECK_EQ(out[0][1], RECEIVE_VIEW_STATE);
  CHECK_EQ(hex(std::vector<uint8_t>(out[0].begin() + 2, out[0].end())), hex(view));
  CHECK(!memcmp(p.fram() + layout::VIEWS, view.data() + 1, 16));
  CHECK_EQ(p.display.text("fs0"), "S2");
  CHECK_EQ(p.display.text("fs4"), "SAVE");
  CHECK_EQ(p.display.text("fs7"), "L1");
  // Another view than the one shown: stored, and nothing drawn.
  std::vector<uint8_t> other = view;
  other[0] = 1;
  p.mark();
  p.sysex(SEND_VIEW_STATE, other);
  CHECK_EQ(p.display.log(), "");
  CHECK(!memcmp(p.fram() + layout::VIEWS + 16, view.data() + 1, 16));
}

SCENARIO("sysex: slots that can't be are stored empty, and the answer says so") {
  Pedal p;
  p.boot();
  p.sysex(SEND_VIEW_STATE, {1,
                            LINK_LOOP, 9,                    // 9 loops: 0-8
                            LINK_BANK_PRESET, 8,             // 8 per bank
                            LINK_FUNCTION, VIEW_FUNCTION_COUNT,
                            6, 0,                            // no such type
                            LINK_PRESET | LINK_MOMENTARY, 5, // not a loop or rack preset
                            LINK_FUNCTION | LINK_MOMENTARY, 0,
                            0x7f, 0x7f,
                            LINK_RACK, 127});
  CHECK_EQ(hex(p.sysexOut()[0]),
           "17 07 01 00 00 00 00 00 00 00 00 03 05 05 00 00 00 02 7F");
}

SCENARIO("sysex: ping, and the ids of all presets") {
  Pedal p;
  p.storePreset(127, makePreset("LAST", {}));
  p.boot();
  p.sysex(PING);
  CHECK_EQ(hex(p.sysexOut()[0]), "17 05");
  p.mark();
  p.sysex(REQUEST_CONTROLLER_PRESET_IDS);
  std::vector<std::vector<uint8_t>> out = p.sysexOut();
  CHECK_EQ(out.size(), 1);
  CHECK_EQ(out[0][1], RECEIVE_CONTROLLER_PRESET_IDS);
  CHECK_EQ(out[0].size(), 2 + 128 * ID_SIZE);
  CHECK_EQ(std::string((const char *)out[0].data() + 2 + 127 * ID_SIZE + 1), "LAST");
  // Asking for a preset shows its bank on the pedal.
  p.sysex(REQUEST_CONTROLLER_PRESET_STATE, {127});
  CHECK_EQ(p.state().bank, 15);
}

SCENARIO("sysex: a message that is not whole, or not ours, is dropped") {
  Pedal p;
  p.boot();
  const std::vector<std::vector<uint8_t>> messages = {
      {0xf0},
      {0xf0, 0xf7},
      {0xf0, 23, 0xf7},
      {0xf0, 22, PING, 0xf7},            // another device
      {0xf0, 0x7e, 0x7f, 0x06, 0x01, 0xf7}, // an identity request
      {0x00, 23, PING, 0xf7},
      {0xf0, 23, 10, 0xf7},              // the editor's own request 10
      {0xf0, 23, 13, 0xf7},
      {0xf0, 23, 127, 1, 2, 3, 0xf7},
      {0xf0, 23, 0xff, 0xf7},
  };
  for (const std::vector<uint8_t> &message : messages) {
    p.sysexRaw(message);
  }
  CHECK_EQ(p.sysexOut().size(), 0);
  CHECK_EQ(p.framWrites(), "");
  p.sysex(PING);
  CHECK_EQ(p.sysexOut().size(), 1);
}

// How long the payload of each request has to be.
static int neededPayload(uint8_t request) {
  switch (request) {
  case SEND_CONTROLLER_PRESET_STATE:
    return 164;
  case SEND_RACK_PRESET_STATE:
    return 28;
  case SEND_RACK_LOOP_NAMES:
    return 81;
  case SEND_VIEW_STATE:
    return 17;
  case REQUEST_CONTROLLER_PRESET_STATE:
  case REQUEST_RACK_PRESET_STATE:
  case REQUEST_VIEW_STATE:
    return 1;
  }
  return 0;
}

SCENARIO("sysex: a truncated request writes nothing and gets no answer") {
  Pedal p;
  p.boot();
  for (uint8_t request = 0; request <= 13; request++) {
    if (request == RESET) {
      continue;
    }
    int needed = neededPayload(request);
    for (int length = 0; length < needed; length++) {
      p.sysex(request, std::vector<uint8_t>(length, 0));
      p.sysex(request, std::vector<uint8_t>(length, 0x7f));
    }
  }
  CHECK_EQ(p.sysexOut().size(), 0);
  CHECK_EQ(p.framWrites(), "");
  CHECK_EQ(p.state().bank, 0);
}

SCENARIO("sysex: presets, views and loops that don't exist are not written") {
  Pedal p;
  p.boot();
  // Data bytes over 0x7F can't come over MIDI, but a broken host could send
  // them over USB.
  for (uint8_t index : {128, 200, 255}) {
    std::vector<uint8_t> preset(167, 1);
    preset[0] = index;
    p.sysex(SEND_CONTROLLER_PRESET_STATE, preset);
    p.sysex(REQUEST_CONTROLLER_PRESET_STATE, {index});
    std::vector<uint8_t> rack(28, 1);
    rack[0] = index;
    p.sysex(SEND_RACK_PRESET_STATE, rack);
    p.sysex(REQUEST_RACK_PRESET_STATE, {index});
  }
  for (uint8_t view : {3, 4, 127, 255}) {
    std::vector<uint8_t> state(17, 1);
    state[0] = view;
    p.sysex(SEND_VIEW_STATE, state);
    p.sysex(REQUEST_VIEW_STATE, {view});
  }
  CHECK_EQ(p.sysexOut().size(), 0);
  CHECK_EQ(p.framWrites(), "");
}

SCENARIO("sysex: oversized requests are taken or dropped whole, never past their end") {
  Pedal p;
  p.boot();
  // Up to 290 bytes a SysEx reaches the firmware in one piece; a longer one
  // comes in pieces, which it drops. The sanitizer watches every read and
  // write on the way.
  const int lengths[] = {0, 1, 2, 16, 17, 18, 27, 28, 29, 80, 81, 82, 163, 164, 165,
                         166, 167, 168, 200, 285, 286, 287, 288, 576, 577, 1000, 5000};
  int answered = 0;
  for (uint8_t request = 0; request <= 14; request++) {
    if (request == RESET) {
      continue;
    }
    for (int length : lengths) {
      for (int fill = 0; fill < 3; fill++) {
        std::vector<uint8_t> payload(length);
        for (int i = 0; i < length; i++) {
          payload[i] = fill == 0 ? 0 : fill == 1 ? 0x7f : (uint8_t)((i * 7 + request) & 0x7f);
        }
        // A view and a preset that exist, so that the request counts.
        if (length && request >= REQUEST_VIEW_STATE) {
          payload[0] = fill % 3;
        }
        p.mark();
        p.sysex(request, payload);
        bool whole = length + 4 <= 290;
        bool known = request <= PING || request == REQUEST_VIEW_STATE ||
                     request == SEND_VIEW_STATE;
        bool expected = whole && known && length >= neededPayload(request);
        bool got = !p.sysexOut().empty();
        if (expected != got) {
          simFail(__FILE__, __LINE__,
                  "request " + std::to_string(request) + " with " +
                      std::to_string(length) + " bytes: " +
                      (got ? "answered" : "not answered"));
        }
        if (!expected && !p.framWrites().empty()) {
          simFail(__FILE__, __LINE__,
                  "request " + std::to_string(request) + " with " +
                      std::to_string(length) + " bytes wrote " + p.framWrites());
        }
        answered += got;
      }
    }
  }
  CHECK(answered > 100);
  // The pedal is still itself.
  p.mark();
  p.sysex(PING);
  CHECK_EQ(hex(p.sysexOut()[0]), "17 05");
}

SCENARIO("sysex: after the worst an editor can store, every page and switch still works") {
  Pedal p;
  storeFlow(p, {PRESETS_MODE, VIEW_2_MODE});
  p.boot();
  // Every byte 0x7F: names without an end, types, actions, channels and
  // loops that don't exist, on all 8 presets of bank 15; links and slots
  // too.
  for (uint8_t i = 0; i < 8; i++) {
    std::vector<uint8_t> preset(167, 0x7f);
    preset[0] = 120 + i;
    preset[164] = i % 2;
    p.sysex(SEND_CONTROLLER_PRESET_STATE, preset);
  }
  std::vector<uint8_t> rack(28, 0x7f);
  p.sysex(SEND_RACK_PRESET_STATE, rack);
  p.sysex(SEND_RACK_LOOP_NAMES, std::vector<uint8_t>(81, 0x7f));
  for (uint8_t view = 0; view < 3; view++) {
    std::vector<uint8_t> state(17, 0x7f);
    state[0] = view;
    p.sysex(SEND_VIEW_STATE, state);
  }
  // A view of things that exist, pointing at the broken ones.
  p.sysex(SEND_VIEW_STATE, {1, LINK_PRESET, 127, LINK_RACK, 127, LINK_BANK_PRESET, 3,
                            LINK_LOOP, 8, LINK_FUNCTION, FUNCTION_SAVE,
                            LINK_FUNCTION, FUNCTION_TAP, LINK_PRESET, 121,
                            LINK_BANK_PRESET, 0});
  CHECK_EQ(p.state().bank, 15);
  for (uint8_t page : {MAIN_PAGE, PERF_LOOPS_PAGE, PERF_RACK_PAGE, PERF_USER_PAGE}) {
    p.open(page);
    for (int sw = 1; sw <= 8; sw++) {
      p.press(sw, 20);
      p.press(sw, 700);
    }
    p.pressPair(2, 3);
  }
  p.open(PERF_USER_PAGE);
  for (int sw = 1; sw <= 8; sw++) {
    p.press(sw, 20);
    p.press(sw, 700);
  }
  p.open(MAIN_PAGE);
  while (p.state().bank != 15) {
    p.pressPair(1, 2);
  }
  // The editor pages of such a preset, and of the rack preset.
  p.open(PRESET_PAGE);
  p.touch(PRESET_MSG0);
  p.open(MESSAGE_PAGE);
  for (uint8_t id : {MESSAGE_NUM_P, MESSAGE_VAL_M, MESSAGE_CHAN_P}) {
    p.touchDown(id);
    p.touchUp(id);
  }
  p.touch(MESSAGE_OMNI);
  p.touch(MESSAGE_MTYPE_X);
  p.touch(TYPES_T5);
  p.touch(MESSAGE_LOOPS_BTN);
  p.open(MESSAGE_PAGE);
  p.open(PRESET_PAGE);
  p.touch(PRESET_LINK);
  p.touch(ASSIGN_BACK);
  p.touch(PRESET_SAVE);
  p.open(PRESETS_PAGE);
  p.open(MENU_PAGE);
  p.open(RACK_PAGE);
  p.touchDown(RACK_RP_M);
  p.touchUp(RACK_RP_M);
  p.open(LOOPS_PAGE);
  p.open(RACK_PAGE);
  p.open(LOOP_NAMES_PAGE);
  p.home();
  p.sysex(REQUEST_CONTROLLER_PRESET_IDS);
  p.sysex(REQUEST_RACK_PRESET_IDS);
  p.sysex(REQUEST_RACK_LOOP_NAMES);
  p.sysex(PING);
  CHECK(!p.sysexOut().empty());
}
