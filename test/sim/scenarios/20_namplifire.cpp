// The NAMplifire from the footswitches (docs/AMPLIFIRE-LINK.md, "Switches"):
// the fourth view and its storage, SysEx, the flow, NAM messages and links,
// what the view shows of the pedal, and LEARN. The simulator is built
// without the link: a stand-in takes its place (Pedal::namLink), and
// serve() below answers it as a NAMplifire would.

#include "fixtures.h"
#include "nam_actions.h"
#include <amplifire_params.h>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>

// NAM_OP, as the contract numbers them.
enum {
  OP_LOAD,
  OP_PRESET_DOWN,
  OP_PRESET_UP,
  OP_BLOCK_OFF,
  OP_BLOCK_ON,
  OP_BLOCK_TOGGLE,
  OP_PARAM_SET,
  OP_PARAM_TOGGLE,
  OP_PARAM_STEP,
};

static std::string pic(int number) { return std::to_string(number); }
static const std::string DARK = pic(PIC_GEN_PERF_USER_SHEET_NORMAL);
static const std::string LIT = pic(PIC_GEN_PERF_USER_SHEET_LIT);

// The NAMplifire view as it starts: Preset -, Preset +, then the blocks
// Comp (3), Drive (6), Mod (19), Delay (28), Reverb (29) and Tuner (44), as
// the NAMplifire's table 1.5 numbers them (the Drop is block 0).
static const char *const DEFAULT_NAM_VIEW = "08 00 08 01 06 03 06 06 06 13 06 1C 06 1D 06 2C";

static uint16_t param(const char *id) {
  for (uint16_t i = 0; i < afp::kParamCount; i++) {
    if (!strcmp(afp::kParams[i].id, id)) {
      return i;
    }
  }
  fprintf(stderr, "sim: no parameter %s\n", id);
  exit(2);
}

// Stored messages use stable IDs, but wire requests use the active schema's indices.
static std::string namSet(const char *id, int value) {
  return "SET " + std::to_string(param(id)) + " " + std::to_string(value);
}

static std::string namGet(const char *id) {
  return "GETN " + std::to_string(param(id)) + " 1";
}

static uint8_t block(const char *id) {
  for (uint8_t i = 0; i < afp::kBlockCount; i++) {
    if (!strcmp(afp::kBlocks[i].id, id)) {
      return i;
    }
  }
  fprintf(stderr, "sim: no block %s\n", id);
  exit(2);
}

static std::string upper(std::string text) {
  for (char &c : text) {
    c = (char)toupper((unsigned char)c);
  }
  return text;
}

// A block's tile: its short name in capitals when that fits the tile in a
// font larger than the smallest, else its name on the pedal's display.
static std::string blockLabel(const char *id) {
  const afp::Block &b = afp::kBlocks[block(id)];
  std::string label = upper(b.shortName);
  return fittedFont(label, FIT_VIEW_TILE_W, FIT_VIEW_TILE_H) > 0 ? label
                                                                  : upper(b.lcd);
}

// The contract's packing, written down a second time: 7, 7 and 2 bits.
static void pack(Message &m, int at, uint16_t value) {
  m.loops[at] = (LOOP_TOGGLE)(value & 0x7f);
  m.loops[at + 1] = (LOOP_TOGGLE)((value >> 7) & 0x7f);
  m.loops[at + 2] = (LOOP_TOGGLE)((value >> 14) & 0x03);
}

static Message namMsg(MSG_ACTION action, uint8_t op, const char *id = nullptr,
                      int16_t a = 0, int16_t b = 0, uint8_t preset = 0) {
  Message m;
  m.type = NAM_TYPE;
  m.action = action;
  m.omni = op;
  m.pcNumber = preset;
  pack(m, 0, id ? afp::kParams[param(id)].id16 : 0);
  pack(m, 3, (uint16_t)a);
  pack(m, 6, (uint16_t)b);
  return m;
}

static std::string bytesOf(const Message &m) {
  const uint8_t *bytes = (const uint8_t *)&m;
  return hex(std::vector<uint8_t>(bytes, bytes + sizeof(Message)));
}

static std::string viewBytes(Pedal &p, uint8_t view) {
  const uint8_t *bytes = p.fram() + layout::VIEWS + 16 * view;
  return hex(std::vector<uint8_t>(bytes, bytes + 16));
}

static std::string slotBytes(Pedal &p, uint8_t view, uint8_t slot) {
  const uint8_t *bytes = p.fram() + layout::VIEWS + 16 * view + 2 * slot;
  return hex(std::vector<uint8_t>(bytes, bytes + 2));
}

static std::string marker(Pedal &p, uint32_t address) {
  return std::string((const char *)p.fram() + address, 4);
}

// A NAMplifire as the stand-in's other end: its values (0 when not set),
// the names of its presets (an empty slot when none), the slots it can't
// load.
struct FakeNam {
  std::map<uint16_t, int16_t> values;
  std::map<uint8_t, std::string> names;
  std::set<uint8_t> empty;
};

// Answers every request that waits, oldest first, also those a check has
// already read from namSent, until none waits. Returns them all; what they
// sent is told then (namSent starts afresh).
static std::string serve(Pedal &p, FakeNam &nam) {
  std::string all;
  for (int round = 0; round < 1000; round++) {
    std::string waiting = p.namWaiting();
    if (waiting.empty()) {
      break;
    }
    std::string request = waiting.substr(0, waiting.find(", "));
    all += (all.empty() ? "" : ", ") + request;
    char op[8] = "";
    int a = 0, b = 0;
    sscanf(request.c_str(), "%7s %d %d", op, &a, &b);
    std::string name = op;
    std::vector<uint8_t> data;
    if (name == "GETN") {
      for (int k = 0; k < b; k++) {
        uint16_t value = (uint16_t)nam.values[a + k];
        data.push_back((uint8_t)value);
        data.push_back((uint8_t)(value >> 8));
      }
      p.namReply(0, data);
    } else if (name == "SET") {
      nam.values[a] = (int16_t)b;
      p.namReplyValues({(int16_t)b});
    } else if (name == "LOAD") {
      p.namReply(nam.empty.count(a) ? afp::ST_EMPTY : 0);
    } else if (name == "LIST") {
      for (int k = 0; k < b; k++) {
        bool has = nam.names.count(a + k);
        std::string item = has ? nam.names[a + k] : "";
        item.resize(afp::kNameLen, ' ');
        data.push_back(has ? afp::SLOT_OK : afp::SLOT_EMPTY);
        data.insert(data.end(), item.begin(), item.end());
      }
      p.namReply(0, data);
    } else {
      p.namReply(0);
    }
  }
  p.namSent();
  return all;
}

// Into the NAMplifire view by the flow: Presets, then the NAMplifire view.
static void bootIntoNamView(Pedal &p) {
  storeFlow(p, {PRESETS_MODE, NAM_MODE});
  p.boot();
  p.pressPair(7, 8);
  p.run(100);
}

// Storage

SCENARIO("nam: a pedal with three views (TVW1) keeps them and gets the NAMplifire view") {
  Pedal p;
  p.factory();
  // As the firmware before left its views: three, behind TVW1, and what the
  // FRAM held after them never written.
  memcpy(p.fram() + layout::VIEWS_FORMAT, "TVW1", 4);
  memset(p.fram() + layout::VIEWS, 0, 48);
  memset(p.fram() + layout::VIEWS + 48, 0xa5, 16);
  p.fram()[layout::VIEWS + 16] = LINK_RACK | LINK_MOMENTARY;
  p.fram()[layout::VIEWS + 17] = 7;
  p.fram()[layout::VIEWS + 46] = LINK_FUNCTION;
  p.fram()[layout::VIEWS + 47] = FUNCTION_TAP;
  p.boot();
  CHECK_EQ(marker(p, layout::VIEWS_FORMAT), "TVW4");
  CHECK_EQ(viewBytes(p, 0), "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00");
  CHECK_EQ(viewBytes(p, 1), "42 07 00 00 00 00 00 00 00 00 00 00 00 00 00 00");
  CHECK_EQ(viewBytes(p, 2), "00 00 00 00 00 00 00 00 00 00 00 00 00 00 05 03");
  CHECK_EQ(viewBytes(p, 3), DEFAULT_NAM_VIEW);
  // The flow after the views is left as it was.
  CHECK_EQ(marker(p, layout::FLOW_FORMAT), "TFL1");
  p.sysex(REQUEST_VIEW_STATE, {3});
  CHECK_EQ(hex(p.sysexOut()[0]), "17 07 03 " + std::string(DEFAULT_NAM_VIEW));
  // Read again as it is now: the same.
  p.powerCycle();
  CHECK_EQ(marker(p, layout::VIEWS_FORMAT), "TVW4");
  CHECK_EQ(viewBytes(p, 1), "42 07 00 00 00 00 00 00 00 00 00 00 00 00 00 00");
  CHECK_EQ(viewBytes(p, 3), DEFAULT_NAM_VIEW);
}

SCENARIO("nam: views of firmware 1.4 (TVW2) keep their slots, NAMplifire blocks numbered as table 1.5") {
  Pedal p;
  p.factory();
  // As firmware 1.4 left them: the NAMplifire's blocks numbered as its table
  // 1.4 did, without the Drop in front (delay 27; the NAMplifire view as it
  // started then: comp 2, drive 5, mod 18, delay 27, reverb 28, tuner 43).
  memcpy(p.fram() + layout::VIEWS_FORMAT, "TVW2", 4);
  memset(p.fram() + layout::VIEWS, 0, 64);
  const uint8_t view1[] = {LINK_NAM_BLOCK | LINK_MOMENTARY, 27, LINK_NAM_PRESET, 5,
                           LINK_LOOP, 3, LINK_NAM_FUNCTION, 1};
  const uint8_t namView[] = {8, 0, 8, 1, 6, 2, 6, 5, 6, 18, 6, 27, 6, 28, 6, 43};
  memcpy(p.fram() + layout::VIEWS, view1, sizeof(view1));
  memcpy(p.fram() + layout::VIEWS + 48, namView, sizeof(namView));
  p.boot();
  CHECK_EQ(marker(p, layout::VIEWS_FORMAT), "TVW4");
  const std::string renumbered = hex({(uint8_t)(LINK_NAM_BLOCK | LINK_MOMENTARY), block("delay")}) +
                                 " 07 05 01 03 08 01 00 00 00 00 00 00 00 00";
  CHECK_EQ(viewBytes(p, 0), renumbered);
  CHECK_EQ(viewBytes(p, 3), DEFAULT_NAM_VIEW);
  // Once: read again, they stay.
  p.powerCycle();
  CHECK_EQ(viewBytes(p, 0), renumbered);
  CHECK_EQ(viewBytes(p, 3), DEFAULT_NAM_VIEW);
}

SCENARIO("nam: a blank pedal and a factory reset start the NAMplifire view as it starts") {
  Pedal p;
  p.boot();
  CHECK_EQ(marker(p, layout::VIEWS_FORMAT), "TVW4");
  CHECK_EQ(viewBytes(p, 3), DEFAULT_NAM_VIEW);
  p.sysex(SEND_VIEW_STATE, {3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
  CHECK_EQ(viewBytes(p, 3), "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00");
  p.powerCycle();
  CHECK_EQ(viewBytes(p, 3), "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00");
  p.sysex(RESET);
  p.run(500);
  CHECK_EQ(viewBytes(p, 3), DEFAULT_NAM_VIEW);
}

// SysEx

SCENARIO("nam: SysEx reads and writes view 3, and NAM links in any view") {
  Pedal p;
  p.boot();
  p.sysex(REQUEST_VIEW_STATE, {3});
  CHECK_EQ(hex(p.sysexOut()[0]), "17 07 03 " + std::string(DEFAULT_NAM_VIEW));
  // A momentary block, a preset, a function; a block without "on" (Klon), a
  // block that doesn't exist, a momentary preset (only a block can be),
  // a function that doesn't exist, a Total Control preset.
  p.mark();
  p.sysex(SEND_VIEW_STATE, {3,
                            LINK_NAM_BLOCK | LINK_MOMENTARY, block("delay"),
                            LINK_NAM_PRESET, 127,
                            LINK_NAM_FUNCTION, 1,
                            LINK_NAM_BLOCK, block("drive_klon"),
                            LINK_NAM_BLOCK, afp::kBlockCount,
                            LINK_NAM_PRESET | LINK_MOMENTARY, 5,
                            LINK_NAM_FUNCTION, NAM_FUNCTION_COUNT,
                            LINK_PRESET, 3});
  const std::string delay = hex({(uint8_t)(LINK_NAM_BLOCK | LINK_MOMENTARY), block("delay")});
  CHECK_EQ(hex(p.sysexOut()[0]),
           "17 07 03 " + delay + " 07 7F 08 01 00 00 00 00 07 05 00 00 03 03");
  CHECK_EQ(viewBytes(p, 3), delay + " 07 7F 08 01 00 00 00 00 07 05 00 00 03 03");
  // View 1 takes them too.
  p.mark();
  p.sysex(SEND_VIEW_STATE, {0, LINK_NAM_PRESET, 4, LINK_NAM_BLOCK, block("tuner"),
                            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
  CHECK_EQ(viewBytes(p, 0), "07 04 " + hex({LINK_NAM_BLOCK, block("tuner")}) +
                                " 00 00 00 00 00 00 00 00 00 00 00 00");
  // There is no view 4.
  p.mark();
  p.sysex(REQUEST_VIEW_STATE, {4});
  p.sysex(SEND_VIEW_STATE, std::vector<uint8_t>{4, LINK_NAM_PRESET, 1, 0, 0, 0, 0, 0, 0,
                                                0, 0, 0, 0, 0, 0, 0, 0});
  CHECK_EQ(p.sysexOut().size(), 0);
  CHECK_EQ(p.framWrites(), "");
}

SCENARIO("nam: a NAM message goes through SysEx as its bytes are") {
  Pedal p;
  p.boot();
  ControllerState state = {};
  state.index = 9;
  state.preset = makePreset("NAM", {namMsg(PRESS, OP_PARAM_TOGGLE, "delay.mix", -5, 300),
                                    namMsg(RELEASE, OP_LOAD, nullptr, 0, 0, 127),
                                    namMsg(LONG_PRESS, OP_PARAM_STEP, "tuner.ref", 0, -20)});
  std::vector<uint8_t> bytes((const uint8_t *)&state, (const uint8_t *)&state + sizeof(state));
  bytes.push_back(0);
  for (uint8_t byte : bytes) {
    CHECK(byte < 0x80);
  }
  p.sysex(SEND_CONTROLLER_PRESET_STATE, bytes);
  CHECK_EQ(bytesOf(p.storedPreset(9).messages[0]), bytesOf(state.preset.messages[0]));
  CHECK_EQ(bytesOf(p.storedPreset(9).messages[2]), bytesOf(state.preset.messages[2]));
  p.mark();
  p.sysex(REQUEST_CONTROLLER_PRESET_STATE, {9});
  std::vector<uint8_t> answer = p.sysexOut()[0];
  CHECK_EQ(hex(std::vector<uint8_t>(answer.begin() + 2, answer.begin() + 2 + sizeof(state))),
           hex(std::vector<uint8_t>(bytes.begin(), bytes.begin() + sizeof(state))));
  // Value A of the first: -5 as 16 bits, 7 + 7 + 2.
  CHECK_EQ(hex({(uint8_t)state.preset.messages[0].loops[3],
                (uint8_t)state.preset.messages[0].loops[4],
                (uint8_t)state.preset.messages[0].loops[5]}),
           "7B 7F 03");
}

// The view, the flow and the Mode message

SCENARIO("nam: the NAMplifire view without a link: its labels, dark, and a press does nothing") {
  Pedal p;
  p.factory();
  p.storeSlot(0, 0, LINK_NAM_PRESET, 4);
  storeFlow(p, {PRESETS_MODE, VIEW_1_MODE, NAM_MODE});
  p.boot();
  p.pressPair(7, 8);
  p.run(100);
  CHECK_EQ(p.state().footswitchMode, VIEW_1_MODE);
  CHECK_EQ(p.display.text("fs0"), "005");
  CHECK_EQ(p.display.attr("fs0.picc"), DARK);
  p.pressPair(7, 8);
  p.run(100);
  CHECK_EQ(p.state().footswitchMode, NAM_MODE);
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
  CHECK_EQ(p.display.text("viewT"), "NAMPLIFIRE");
  CHECK_EQ(p.display.text("fs0"), "PRESET -");
  CHECK_EQ(p.display.text("fs1"), "PRESET +");
  CHECK_EQ(p.display.text("fs2"), blockLabel("comp"));
  CHECK_EQ(p.display.text("fs3"), blockLabel("drive"));
  CHECK_EQ(p.display.text("fs4"), blockLabel("mod"));
  CHECK_EQ(p.display.text("fs5"), blockLabel("delay"));
  CHECK_EQ(p.display.text("fs6"), blockLabel("reverb"));
  CHECK_EQ(p.display.text("fs7"), blockLabel("tuner"));
  for (int i = 0; i < 8; i++) {
    CHECK_EQ(p.display.attr("fs" + std::to_string(i) + ".picc"), DARK);
  }
  CHECK_EQ(p.display.text("learnT"), "NO NAMPLIFIRE");
  CHECK(p.display.visible("learnT"));
  CHECK(p.display.visible("learnB"));
  CHECK(!p.display.visible("bankT"));
  p.mark();
  for (int sw = 1; sw <= 8; sw++) {
    p.press(sw);
  }
  CHECK_EQ(p.din(), "");
  CHECK_EQ(p.framWrites(), "");
  CHECK_EQ(p.namSent(), "");
  CHECK_EQ(p.state().footswitchMode, NAM_MODE);
  // A NAMplifire that is there but not ready (another schema): the same.
  p.namLink(false);
  for (int sw = 1; sw <= 8; sw++) {
    p.press(sw);
  }
  CHECK_EQ(p.namSent(), "");
  CHECK_EQ(p.display.attr("fs2.picc"), DARK);
  // Home from the menu comes back to it.
  p.open(MENU_PAGE);
  p.home();
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
  CHECK_EQ(p.display.text("viewT"), "NAMPLIFIRE");
  p.powerCycle();
  CHECK_EQ(p.state().footswitchMode, NAM_MODE);
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
}

SCENARIO("nam: a Mode message goes to the NAMplifire view") {
  Pedal p;
  p.storePreset(2, makePreset("TO NAM", {modeMsg(PRESS, NAM_MODE)}));
  p.boot();
  p.press(3);
  p.run(100);
  CHECK_EQ(p.state().footswitchMode, NAM_MODE);
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
  CHECK_EQ(p.display.text("viewT"), "NAMPLIFIRE");
  CHECK_EQ(p.display.text("fs7"), blockLabel("tuner"));
}

// The blocks the flow editor shows: "PRESETS LOOPS []", the lit one in
// brackets.
static std::string flowBlocks(Pedal &p) {
  std::string text;
  for (int i = 0; i < 8; i++) {
    std::string name = "b" + std::to_string(i);
    if (!p.display.visible(name)) {
      continue;
    }
    bool lit = p.display.attr(name + ".picc") == std::to_string(PIC_GEN_FLOW_SHEET_LIT);
    text += (text.empty() ? "" : " ") + std::string(lit ? "[" : "") +
            p.display.text(name) + (lit ? "]" : "");
  }
  return text;
}

static std::string storedFlow(Pedal &p) {
  const uint8_t *flow = p.fram() + layout::FLOW;
  return hex(std::vector<uint8_t>(flow, flow + 1 + flow[0]));
}

SCENARIO("nam: the flow editor: VIEW 3 again makes its block the NAMplifire view, again the Looper view") {
  Pedal p;
  p.boot();
  p.pressPair(7, 8, 1100);
  p.run(100);
  CHECK_EQ(p.display.page(), FLOW_PAGE);
  p.press(6);
  CHECK_EQ(flowBlocks(p), "PRESETS VIEW 3 []");
  CHECK_EQ(p.display.text("hint"), "VIEW 3 AGAIN: NAM VIEW");
  p.press(6);
  CHECK_EQ(flowBlocks(p), "PRESETS NAM VIEW []");
  CHECK_EQ(storedFlow(p), "02 00 06");
  CHECK_EQ(p.display.text("hint"), "VIEW 3 AGAIN: LOOPER");
  p.press(6);
  CHECK_EQ(flowBlocks(p), "PRESETS LOOPER []");
  CHECK_EQ(storedFlow(p), "02 00 07");
  CHECK_EQ(p.display.text("hint"), "VIEW 3 AGAIN: VIEW 3");
  p.press(6);
  CHECK_EQ(storedFlow(p), "02 00 05");
  p.touch(FLOW_FS5);
  CHECK_EQ(storedFlow(p), "02 00 06");
  // Another pick: VIEW 3 is a new block again.
  p.press(2);
  CHECK_EQ(flowBlocks(p), "PRESETS NAM VIEW LOOPS []");
  CHECK_EQ(p.display.text("hint"), "PICK WHAT COMES NEXT");
  p.press(6);
  CHECK_EQ(storedFlow(p), "04 00 06 01 05");
  p.pressPair(5, 6); // undo
  CHECK_EQ(storedFlow(p), "03 00 06 01");
  p.press(7); // CLEAR is still CLEAR
  CHECK_EQ(storedFlow(p), "01 00");
  p.press(6);
  p.press(6);
  p.press(8); // DONE
  p.pressPair(7, 8);
  p.run(100);
  CHECK_EQ(p.state().footswitchMode, NAM_MODE);
  CHECK_EQ(p.display.text("viewT"), "NAMPLIFIRE");
}

// Over the link

SCENARIO("nam: NAM messages go out over the link as the contract packs them") {
  Pedal p;
  p.storePreset(0, makePreset("LOAD", {namMsg(PRESS, OP_LOAD, nullptr, 0, 0, 12)}));
  p.storePreset(1, makePreset("DLY ON", {namMsg(PRESS, OP_BLOCK_ON, "delay.on")}));
  p.storePreset(2, makePreset("MIX", {namMsg(PRESS, OP_PARAM_TOGGLE, "delay.mix", 20, 45)}));
  p.storePreset(3, makePreset("MODE -", {namMsg(PRESS, OP_PARAM_STEP, "delay.mode", 0, -1)}));
  p.storePreset(4, makePreset("TIME", {namMsg(PRESS, OP_PARAM_SET, "delay.time", 5000),
                                       namMsg(RELEASE, OP_BLOCK_TOGGLE, "delay.on")}));
  p.storePreset(5, makePreset("NEXT", {namMsg(PRESS, OP_PRESET_UP)}));
  Message gone = namMsg(PRESS, OP_PARAM_SET, nullptr, 1);
  pack(gone, 0, 0x0001); // in no table
  p.storePreset(6, makePreset("GONE", {gone}));
  p.storePreset(7, makePreset("SCENE", {loopsMsg(PRESS, "110000000")}));
  p.boot();
  p.namLink(true, 3);
  CHECK_EQ(p.namSent(), "");
  p.press(8);
  CHECK_EQ(p.loops(), "110000000");
  p.mark();
  p.press(1);
  CHECK_EQ(p.namSent(), "LOAD 12");
  p.namReply(0);
  p.press(2);
  CHECK_EQ(p.namSent(), namSet("delay.on", 1));
  p.namReplyValues({1});
  // A toggle reads the value first, then sets it.
  p.press(3);
  CHECK_EQ(p.namSent(), namGet("delay.mix"));
  p.namReplyValues({20});
  CHECK_EQ(p.namSent(), namSet("delay.mix", 45));
  p.namReplyValues({45});
  p.press(3);
  CHECK_EQ(p.namSent(), namSet("delay.mix", 20));
  p.namReplyValues({20});
  // An enumeration goes round.
  p.press(4);
  CHECK_EQ(p.namSent(), namGet("delay.mode"));
  p.namReplyValues({0});
  CHECK_EQ(p.namSent(), namSet("delay.mode", 6));
  p.namReplyValues({6});
  // A value is held to its range; the release toggles the block it knows.
  p.press(5);
  CHECK_EQ(p.namSent(), namSet("delay.time", 4000) + ", " + namSet("delay.on", 0));
  p.namReplyValues({4000});
  p.namReplyValues({0});
  // The preset after the one loaded, passing an empty slot.
  p.press(6);
  CHECK_EQ(p.namSent(), "LOAD 13");
  p.namReply(afp::ST_EMPTY);
  CHECK_EQ(p.namSent(), "LOAD 14");
  p.namReply(0);
  p.press(7);
  CHECK_EQ(p.namSent(), "");
  // Nothing on MIDI, and the scene and its loops stay: NAM presets leave
  // them alone.
  CHECK_EQ(p.din(), "");
  CHECK_EQ(p.loops(), "110000000");
  CHECK_EQ(p.state().hasActivePreset, 1);
  CHECK_EQ(p.state().activePreset, 7);
}

SCENARIO("nam: the NAMplifire view follows the pedal: blocks lit, its preset, names") {
  Pedal p;
  p.factory();
  // Mod's place has a momentary compressor; the tuner stays.
  p.storeSlot(3, 4, LINK_NAM_BLOCK, block("comp"), true);
  bootIntoNamView(p);
  FakeNam nam;
  nam.values[param("comp.on")] = 1;
  nam.values[param("delay.on")] = 1;
  nam.values[param("tuner.on")] = 1;
  nam.names[8] = "Rhythm";
  nam.names[11] = "Clean \"Q\"";
  nam.empty.insert(12);
  p.namLink(true, 11);
  std::string sent = serve(p, nam);
  const std::string presetReads = namGet("comp.on") + ", " + namGet("drive.on") +
                                  ", " + namGet("delay.on") + ", " + namGet("reverb.on");
  CHECK_EQ(sent, presetReads + ", " + namGet("tuner.on") + ", LIST 8 4");
  CHECK_EQ(p.display.text("viewT"), "NAMPLIFIRE");
  CHECK_EQ(p.display.text("learnT"), "012 Clean \"Q\"");
  CHECK_EQ(p.display.attr("fs0.picc"), DARK);
  CHECK_EQ(p.display.attr("fs2.picc"), LIT);
  CHECK_EQ(p.display.attr("fs3.picc"), DARK);
  CHECK_EQ(p.display.attr("fs4.picc"), LIT);
  CHECK_EQ(p.display.attr("fs5.picc"), LIT);
  CHECK_EQ(p.display.attr("fs6.picc"), DARK);
  CHECK_EQ(p.display.attr("fs7.picc"), LIT);
  // A block switched on the pedal.
  p.namEvent(1, param("drive.on"), 1);
  CHECK_EQ(p.display.attr("fs3.picc"), LIT);
  CHECK_EQ(p.namSent(), "");
  // By foot: the delay off, at once.
  p.press(6);
  CHECK_EQ(p.namSent(), namSet("delay.on", 0));
  CHECK_EQ(p.display.attr("fs5.picc"), DARK);
  CHECK_EQ(serve(p, nam), namSet("delay.on", 0));
  // Momentary: off while held, on again at the release.
  p.down(5);
  p.run(200);
  CHECK_EQ(p.namSent(), namSet("comp.on", 0));
  CHECK_EQ(p.display.attr("fs4.picc"), DARK);
  CHECK_EQ(p.display.attr("fs2.picc"), DARK);
  serve(p, nam);
  p.up(5);
  p.run(100);
  CHECK_EQ(p.namSent(), namSet("comp.on", 1));
  CHECK_EQ(p.display.attr("fs4.picc"), LIT);
  serve(p, nam);
  // Preset + passes the empty slot 12, and the line follows.
  p.press(2);
  sent = serve(p, nam);
  CHECK_EQ(sent.substr(0, 16), "LOAD 12, LOAD 13");
  CHECK_EQ(p.display.text("learnT"), "014");
  // A preset loaded on the pedal: the blocks of the preset are read again,
  // the tuner (a setting) is not.
  p.namEvent(2, 0, 8);
  sent = serve(p, nam);
  CHECK_EQ(sent, presetReads);
  CHECK_EQ(p.display.text("learnT"), "009 Rhythm");
  CHECK_EQ(p.display.attr("fs7.picc"), LIT);
  // Preset + twice, the second press before the first load has answered:
  // both go out, and the second starts from the first.
  p.press(2);
  p.press(2);
  CHECK_EQ(p.namSent(), "LOAD 9, LOAD 10");
  serve(p, nam);
  CHECK_EQ(p.display.text("learnT"), "011");
  // Preset -: from 10 to 9.
  p.press(1);
  CHECK_EQ(p.namSent(), "LOAD 9");
  // A link that goes away: the labels, dark.
  p.namLink(false);
  CHECK_EQ(p.display.text("viewT"), "NAMPLIFIRE");
  CHECK_EQ(p.display.text("learnT"), "NO NAMPLIFIRE");
  CHECK_EQ(p.display.attr("fs2.picc"), DARK);
  CHECK_EQ(p.display.text("fs2"), blockLabel("comp"));
}

SCENARIO("nam: a NAMplifire preset in View 1: its number, its name, lit while it is the pedal's") {
  Pedal p;
  p.factory();
  p.clearView(0);
  p.storeSlot(0, 0, LINK_NAM_PRESET, 4);
  p.storeSlot(0, 1, LINK_NAM_BLOCK, block("gate"));
  p.boot();
  enterViews(p);
  CHECK_EQ(p.display.text("fs0"), "005");
  CHECK_EQ(p.display.text("fs1"), blockLabel("gate"));
  FakeNam nam;
  nam.names[4] = "Ambient";
  p.namLink(true, 2);
  serve(p, nam);
  CHECK_EQ(p.display.text("fs0"), "005 Ambient");
  CHECK_EQ(p.display.attr("fs0.picc"), DARK);
  // Loaded: lit, and the gate's "on" is read again for the new preset.
  p.press(1);
  CHECK_EQ(serve(p, nam), "LOAD 4, " + namGet("gate.on"));
  CHECK_EQ(p.display.attr("fs0.picc"), LIT);
  p.press(2);
  CHECK_EQ(serve(p, nam), namSet("gate.on", 1));
  CHECK_EQ(p.display.attr("fs1.picc"), LIT);
}

// Learn

SCENARIO("nam: learn assigns a block, a preset, and a value as a new preset") {
  Pedal p;
  p.factory();
  bootIntoNamView(p);
  FakeNam nam;
  nam.values[param("delay.mix")] = 30;
  nam.names[9] = "Lead";
  p.namLink(true, 0);
  serve(p, nam);
  p.namLearn(true);
  CHECK_EQ(p.namLearnLine(), "CHANGE A VALUE OR PRESET");
  CHECK_EQ(p.display.text("learnT"), "CHANGE A VALUE OR PRESET");
  // Every value is read now.
  std::string sent = serve(p, nam);
  CHECK(sent.find("GETN 0 29, GETN 29 29") == 0);
  const int last = (afp::kParamCount - 1) / 29 * 29;
  CHECK(sent.find("GETN " + std::to_string(last) + " " +
                  std::to_string(afp::kParamCount - last)) != std::string::npos);
  // A press while nothing is learned is learn's.
  p.mark();
  p.press(3);
  CHECK_EQ(p.namSent(), "");
  CHECK_EQ(p.framWrites(), "");
  CHECK_EQ(p.namLearnLine(), "CHANGE A VALUE OR PRESET");

  // A block switched on the pedal.
  p.namEvent(1, param("delay.on"), 1);
  CHECK_EQ(p.namLearnLine(), "DELAY ON: PRESS A SWITCH");
  CHECK_EQ(p.display.text("learnT"), "DELAY ON: PRESS A SWITCH");
  p.press(8);
  CHECK_EQ(p.namSent(), "");
  CHECK_EQ(slotBytes(p, 3, 7), hex({LINK_NAM_BLOCK, block("delay")}));
  CHECK_EQ(p.namLearnLine(), "SW 8: DELAY");
  CHECK_EQ(p.display.text("fs7"), blockLabel("delay"));
  CHECK_EQ(p.display.attr("fs7.picc"), LIT);
  // Learn is over: a press is the slot's again.
  p.press(8);
  CHECK_EQ(serve(p, nam), namSet("delay.on", 0));
  // After 3 s the line has the pedal's preset again.
  p.run(3100);
  CHECK_EQ(p.namLearnLine(), "001");
  CHECK_EQ(p.display.text("learnT"), "001");

  // A preset chosen on the pedal.
  p.namLearn(true);
  serve(p, nam);
  p.namEvent(2, 0, 9);
  serve(p, nam);
  CHECK_EQ(p.namLearnLine(), "010 LEAD: PRESS A SWITCH");
  p.press(1);
  CHECK_EQ(slotBytes(p, 3, 0), "07 09");
  CHECK_EQ(p.namLearnLine(), "SW 1: PRESET 010 LEAD");
  CHECK_EQ(p.display.text("fs0"), "010 Lead");
  CHECK_EQ(p.display.attr("fs0.picc"), LIT);

  // A value turned on the NAMplifire pages, twice: what it was before the
  // first change and after the last make a toggle, in the highest empty
  // preset.
  p.namLearn(true);
  serve(p, nam);
  p.namNote(param("delay.mix"), 40);
  p.namNote(param("delay.mix"), 55);
  // Its forms that fit the line: DELAY WET LEVEL and DELA WET LEVEL don't.
  CHECK_EQ(p.namLearnLine(), "DELA WET LEV: PRESS A SW");
  p.mark();
  p.press(4);
  CHECK_EQ(p.namSent(), "");
  CHECK_EQ(slotBytes(p, 3, 3), "03 7F");
  ControllerPreset made = p.storedPreset(127);
  CHECK_EQ(std::string(made.presetName), "DELA WET");
  CHECK_EQ(bytesOf(made.messages[0]),
           bytesOf(namMsg(PRESS, OP_PARAM_TOGGLE, "delay.mix", 30, 55)));
  for (int i = 1; i < 8; i++) {
    CHECK_EQ(made.messages[i].type, NONE_TYPE);
  }
  CHECK_EQ(p.namLearnLine(), "SW 4: B15 H DELA WET");
  CHECK_EQ(p.display.text("fs3"), "DELA WET");
  // Pressed, it toggles between the two.
  p.press(4);
  CHECK_EQ(serve(p, nam), namSet("delay.mix", 30));
  p.press(4);
  CHECK_EQ(serve(p, nam), namSet("delay.mix", 55));
  CHECK_EQ(p.state().hasActivePreset, 0);

  // A value whose value before is not known: the preset sets it.
  p.namLink(true, 9);
  p.namLearn(true);
  p.namEvent(1, param("reverb.level"), 25);
  p.press(5);
  CHECK_EQ(slotBytes(p, 3, 4), "03 7E");
  CHECK_EQ(bytesOf(p.storedPreset(126).messages[0]),
           bytesOf(namMsg(PRESS, OP_PARAM_SET, "reverb.level", 25)));
}

SCENARIO("nam: learn without an empty preset assigns nothing, and stops by itself") {
  Pedal p;
  p.factory();
  // Every preset has a name.
  for (uint8_t i = 0; i < 128; i++) {
    p.storePreset(i, makePreset("USED", {}));
  }
  bootIntoNamView(p);
  p.namLink(true, 0);
  p.namLearn(true);
  p.namEvent(1, param("delay.mix"), 50);
  p.mark();
  p.press(2);
  CHECK_EQ(p.namLearnLine(), "NO EMPTY PRESET: NOT SET");
  CHECK_EQ(slotBytes(p, 3, 1), "08 01");
  CHECK_EQ(p.framWrites(), "");
  // Nothing learned for 20 s: learn stops.
  p.namLearn(true);
  p.run(19000);
  CHECK_EQ(p.namLearnLine(), "CHANGE A VALUE OR PRESET");
  p.run(1500);
  CHECK_EQ(p.namLearnLine(), "001");
  // A touch on LEARN starts it, and again stops it; LEARN is lit meanwhile.
  p.touch(PERF_USER_LEARN_B);
  CHECK_EQ(p.namLearnLine(), "CHANGE A VALUE OR PRESET");
  CHECK_EQ(p.display.attr("learnB.picc"), pic(PIC_PERFUSER_NAM_LIT));
  CHECK_EQ(p.display.attr("learnT.pco"), "64325");
  p.touch(PERF_USER_LEARN_B);
  CHECK_EQ(p.namLearnLine(), "001");
  CHECK_EQ(p.display.attr("learnB.picc"), pic(PIC_PERFUSER_NAM));
  // Learn goes on when the view goes, and stops by itself there too.
  p.touch(PERF_USER_LEARN_B);
  p.open(MENU_PAGE);
  CHECK_EQ(p.namLearnLine(), "CHANGE A VALUE OR PRESET");
  p.run(20100);
  CHECK_EQ(p.namLearnLine(), "001");
  p.home();
  CHECK_EQ(p.display.attr("learnB.picc"), pic(PIC_PERFUSER_NAM));
}

// The pages (amp, ampParam, ampList) need the link and are not built here:
// what they are told of the footswitches' requests is (Pedal::namChanged).

static std::string namChange(const char *id, int value) {
  return "PARAM " + std::to_string(param(id)) + " " + std::to_string(value);
}

SCENARIO("nam: what the footswitches' SETs and LOADs did is passed on to the NAMplifire's pages, once the pedal has done it") {
  Pedal p;
  p.storePreset(0, makePreset("LOAD", {namMsg(PRESS, OP_LOAD, nullptr, 0, 0, 12)}));
  p.storePreset(1, makePreset("DLY ON", {namMsg(PRESS, OP_BLOCK_ON, "delay.on")}));
  p.storePreset(2, makePreset("MIX", {namMsg(PRESS, OP_PARAM_TOGGLE, "delay.mix", 20, 45)}));
  p.storePreset(3, makePreset("MODE -", {namMsg(PRESS, OP_PARAM_STEP, "delay.mode", 0, -1)}));
  p.storePreset(5, makePreset("NEXT", {namMsg(PRESS, OP_PRESET_UP)}));
  p.boot();
  p.namLink(true, 3);
  p.press(1);
  CHECK_EQ(p.namSent(), "LOAD 12");
  CHECK_EQ(p.namChanged(), "");
  p.namReply(0);
  CHECK_EQ(p.namChanged(), "PRESET 12");
  p.press(2);
  CHECK_EQ(p.namSent(), namSet("delay.on", 1));
  CHECK_EQ(p.namChanged(), "");
  p.namReplyValues({1});
  CHECK_EQ(p.namChanged(), namChange("delay.on", 1));
  // A toggle reads first: the read changes nothing, its SET does.
  p.press(3);
  CHECK_EQ(p.namSent(), namGet("delay.mix"));
  p.namReplyValues({20});
  CHECK_EQ(p.namChanged(), "");
  CHECK_EQ(p.namSent(), namSet("delay.mix", 45));
  p.namReplyValues({45});
  CHECK_EQ(p.namChanged(), namChange("delay.mix", 45));
  // The value the pedal says it has, held to the range: a step.
  p.press(4);
  CHECK_EQ(p.namSent(), namGet("delay.mode"));
  p.namReplyValues({0});
  CHECK_EQ(p.namSent(), namSet("delay.mode", 6));
  p.namReplyValues({6});
  CHECK_EQ(p.namChanged(), namChange("delay.mode", 6));
  // A SET the pedal refuses changed nothing.
  p.press(3);
  CHECK_EQ(p.namSent(), namSet("delay.mix", 20));
  p.namReply(afp::ST_REFUSED);
  CHECK_EQ(p.namChanged(), "");
  // The preset after: an empty slot passed is no load, the next one is.
  p.press(6);
  CHECK_EQ(p.namSent(), "LOAD 13");
  p.namReply(afp::ST_EMPTY);
  CHECK_EQ(p.namChanged(), "");
  CHECK_EQ(p.namSent(), "LOAD 14");
  p.namReply(0);
  CHECK_EQ(p.namChanged(), "PRESET 14");
}

SCENARIO("nam: a view's preset and block slots, a momentary block too, are passed on to the NAMplifire's pages") {
  Pedal p;
  p.factory();
  p.clearView(0);
  p.storeSlot(0, 0, LINK_NAM_PRESET, 4);
  p.storeSlot(0, 1, LINK_NAM_BLOCK, block("gate"));
  p.storeSlot(0, 2, LINK_NAM_BLOCK, block("comp"), true);
  p.boot();
  enterViews(p);
  FakeNam nam;
  nam.values[param("comp.on")] = 0;
  p.namLink(true, 2);
  serve(p, nam);
  p.namChanged();
  p.press(1);
  // The load, then the reads of what the new preset has.
  CHECK_EQ(serve(p, nam).compare(0, 6, "LOAD 4"), 0);
  CHECK_EQ(p.namChanged(), "PRESET 4");
  p.press(2);
  CHECK_EQ(serve(p, nam), namSet("gate.on", 1));
  CHECK_EQ(p.namChanged(), namChange("gate.on", 1));
  // Momentary: on while held, back off when let go.
  p.down(3);
  p.run(100);
  CHECK_EQ(serve(p, nam), namSet("comp.on", 1));
  CHECK_EQ(p.namChanged(), namChange("comp.on", 1));
  p.up(3);
  p.run(100);
  CHECK_EQ(serve(p, nam), namSet("comp.on", 0));
  CHECK_EQ(p.namChanged(), namChange("comp.on", 0));
}
