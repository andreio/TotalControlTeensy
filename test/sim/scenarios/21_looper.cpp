// The Looper view (docs/AMPLIFIRE-LINK.md, "The looper"): the NAMplifire's
// looper from the footswitches, on page perfLooper, and its controls as NAM
// functions of any view. The simulator is built without the link: a
// stand-in takes its place (Pedal::namLink), and serve() below answers it as
// a NAMplifire 1.5 would, its looper's state as the scenario sets it.

#include "fixtures.h"
#include "nam_actions.h"
#include <amplifire_params.h>
#include <cstdio>
#include <cstring>
#include <map>

// looper.cmd's values, as the schema numbers them.
enum { CMD_PRESS = 1, CMD_RELEASE, CMD_REC_DUB, CMD_PLAY, CMD_STOP, CMD_UNDO, CMD_CLEAR };
// Request LOOPER's state word (amplifire-nam docs/protocol.md): 'L' in bits
// 24-31, the state in 0-2, and the flags.
enum { EMPTY, REC, PLAY, DUB, STOP };
const uint32_t MARK = 0x4cu << 24;
const uint32_t HOLD = 1u << 3;
const uint32_t OFFERED = 1u << 4;
const uint32_t UNDONE = 1u << 5;
const uint32_t FULL = 1u << 6;
const uint32_t BAD = 1u << 7;
const uint32_t WAIT = 1u << 12;

static std::string pic(int number) { return std::to_string(number); }
static const std::string DARK = pic(PIC_GEN_PERF_LOOPER_SHEET_NORMAL);
static const std::string LIT = pic(PIC_GEN_PERF_LOOPER_SHEET_LIT);
static const std::string RED = pic(PIC_LOOPER_RED);
static const std::string YELLOW = pic(PIC_LOOPER_YELLOW);
static const std::string RED_YELLOW = pic(PIC_LOOPER_DUB);
static const std::string STOPPED = pic(PIC_LOOPER_STOP);
static const std::string CREAM = "63322";
static const std::string MUTED = "42161";

static std::string cmd(int value) {
  return "SET " + std::to_string(afp::P_LOOPER_CMD) + " " + std::to_string(value);
}
static const std::string GET_ON = "GETN " + std::to_string(afp::P_LOOPER_ON) + " 1";
static const std::string SET_ON = "SET " + std::to_string(afp::P_LOOPER_ON) + " 1";

// The NAMplifire's looper: its state word (0: DSP 2 has no looper), the
// loop's length and the playback's place in it (10 ms), looper.on, and
// whether its firmware has request LOOPER at all (an older one: bad_op).
// The commands change nothing here: the scenario says what the state is.
struct FakeLooper {
  uint32_t state = MARK | EMPTY;
  uint16_t length = 0;
  uint16_t position = 0;
  int16_t on = 1;
  bool hasRequest = true;
  // The other parameters (0 when not set), for the slots' blocks. Presets
  // load, and have no names.
  std::map<uint16_t, int16_t> values;
};

static uint16_t param(const char *id) {
  for (uint16_t i = 0; i < afp::kParamCount; i++) {
    if (!strcmp(afp::kParams[i].id, id)) {
      return i;
    }
  }
  fprintf(stderr, "sim: no parameter %s\n", id);
  exit(2);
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

static std::string viewBytes(Pedal &p, uint8_t view) {
  const uint8_t *bytes = p.fram() + layout::VIEWS + 16 * view;
  return hex(std::vector<uint8_t>(bytes, bytes + 16));
}

static std::string marker(Pedal &p, uint32_t address) {
  return std::string((const char *)p.fram() + address, 4);
}

static std::vector<std::string> items(const std::string &list) {
  std::vector<std::string> out;
  size_t start = 0;
  while (start < list.size()) {
    size_t comma = list.find(", ", start);
    out.push_back(list.substr(start, comma - start));
    start = comma == std::string::npos ? list.size() : comma + 2;
  }
  return out;
}

// The looper.cmd values among the requests: "1, 2".
static std::string commandsIn(const std::string &requests) {
  std::string prefix = "SET " + std::to_string(afp::P_LOOPER_CMD) + " ";
  std::string out;
  for (const std::string &item : items(requests)) {
    if (!item.compare(0, prefix.size(), prefix)) {
      out += (out.empty() ? "" : ", ") + item.substr(prefix.size());
    }
  }
  return out;
}

static int count(const std::string &requests, const std::string &request) {
  int n = 0;
  for (const std::string &item : items(requests)) {
    n += item == request;
  }
  return n;
}

// Answers the request that waits longest.
static void answer(Pedal &p, FakeLooper &looper, const std::string &request,
                   uint32_t runMs = 50) {
  if (request == "LOOPER") {
    if (!looper.hasRequest) {
      p.namReply(afp::ST_BAD_OP, {}, runMs);
      return;
    }
    std::vector<uint8_t> data;
    for (uint32_t word : {looper.state, (uint32_t)looper.length | (uint32_t)looper.position << 16}) {
      for (int k = 0; k < 4; k++) {
        data.push_back((uint8_t)(word >> (8 * k)));
      }
    }
    p.namReply(0, data, runMs);
  } else if (request == GET_ON) {
    p.namReply(0, {(uint8_t)looper.on, 0}, runMs);
  } else if (request == SET_ON) {
    looper.on = 1;
    p.namReply(0, {1, 0}, runMs);
  } else {
    char op[8] = "";
    int a = 0, b = 0;
    sscanf(request.c_str(), "%7s %d %d", op, &a, &b);
    std::string name = op;
    std::vector<uint8_t> data;
    if (name == "GETN") {
      for (int k = 0; k < b; k++) {
        uint16_t value = (uint16_t)looper.values[a + k];
        data.push_back((uint8_t)value);
        data.push_back((uint8_t)(value >> 8));
      }
    } else if (name == "SET" && a != afp::P_LOOPER_CMD) {
      looper.values[a] = (int16_t)b;
      data = {(uint8_t)b, (uint8_t)((uint16_t)b >> 8)};
    } else if (name == "LIST") {
      for (int k = 0; k < b; k++) {
        data.push_back(afp::SLOT_EMPTY);
        data.insert(data.end(), afp::kNameLen, ' ');
      }
    } else if (name == "SET") {
      // looper.cmd: taken, and None again.
      data = {0, 0};
    }
    p.namReply(0, data, runMs);
  }
}

// Answers every request that waits, oldest first, until none waits. Returns
// them all; namSent starts afresh.
static std::string serve(Pedal &p, FakeLooper &looper) {
  std::string all;
  for (int round = 0; round < 100; round++) {
    std::string waiting = p.namWaiting();
    if (waiting.empty()) {
      break;
    }
    std::string request = items(waiting)[0];
    all += (all.empty() ? "" : ", ") + request;
    answer(p, looper, request);
  }
  p.namSent();
  return all;
}

// Answers the LOOPER requests at the front of the queue, and nothing behind
// them.
static void servePolls(Pedal &p, FakeLooper &looper) {
  while (!p.namWaiting().empty() && items(p.namWaiting())[0] == "LOOPER") {
    answer(p, looper, "LOOPER");
  }
}

// The state as the NAMplifire has it now, and long enough for the next poll
// and the page.
static void settle(Pedal &p, FakeLooper &looper) {
  p.run(150);
  serve(p, looper);
  p.run(60);
}

// Into the Looper view by the flow, with a NAMplifire that is ready.
static void bootIntoLooper(Pedal &p, FakeLooper &looper) {
  storeFlow(p, {PRESETS_MODE, LOOPER_MODE});
  p.boot();
  p.namLink(true);
  p.pressPair(7, 8);
  p.run(100);
  serve(p, looper);
  settle(p, looper);
}

// The view, the flow, looper.on, the poll

SCENARIO("looper: the view by the flow; looper.on set when off; polled 10 times a second only while it shows") {
  Pedal p;
  FakeLooper looper;
  looper.on = 0;
  storeFlow(p, {PRESETS_MODE, LOOPER_MODE});
  p.boot();
  p.namLink(true);
  // Elsewhere nothing is asked of the looper.
  p.run(1000);
  CHECK_EQ(p.namWaiting(), "");
  p.pressPair(7, 8);
  p.run(100);
  CHECK_EQ(p.state().footswitchMode, LOOPER_MODE);
  CHECK_EQ(p.display.page(), PERF_LOOPER_PAGE);
  CHECK_EQ(p.display.sys(1), PERF_LOOPER_PAGE);
  // looper.on is read, and set because it is off.
  std::string asked = serve(p, looper);
  CHECK(asked.find(GET_ON) != std::string::npos);
  CHECK(asked.find(SET_ON) > asked.find(GET_ON));
  CHECK(asked.find(SET_ON) != std::string::npos);
  CHECK_EQ(looper.on, 1);
  CHECK(count(asked, "LOOPER") >= 1);
  // About 10 times a second.
  int polls = 0;
  double start = p.ms();
  while (p.ms() - start < 2000) {
    p.run(5);
    polls += count(serve(p, looper), "LOOPER");
  }
  CHECK(polls >= 18 && polls <= 22);
  // 5 + 6: the view before in the flow, Presets. Nothing more is asked.
  p.pressPair(5, 6);
  p.run(100);
  serve(p, looper);
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
  p.run(1000);
  CHECK_EQ(p.namWaiting(), "");
  // Back: looper.on is read again, and left as it is: on.
  p.pressPair(7, 8);
  p.run(100);
  asked = serve(p, looper);
  CHECK_EQ(count(asked, GET_ON), 1);
  CHECK_EQ(count(asked, SET_ON), 0);
  // Not while the menu shows; Home comes back to the view.
  p.open(MENU_PAGE);
  p.run(100);
  serve(p, looper);
  p.run(1000);
  CHECK_EQ(p.namWaiting(), "");
  p.home();
  CHECK_EQ(p.display.page(), PERF_LOOPER_PAGE);
  CHECK_EQ(p.state().footswitchMode, LOOPER_MODE);
  CHECK(count(serve(p, looper), "LOOPER") >= 1);
  // A NAMplifire that comes while the view shows: looper.on is set again.
  p.namLink(false);
  looper.on = 0;
  p.namLink(true);
  p.run(100);
  asked = serve(p, looper);
  CHECK(asked.find(SET_ON) != std::string::npos);
  // The view stays across power: without a NAMplifire it says so.
  p.powerCycle();
  CHECK_EQ(p.state().footswitchMode, LOOPER_MODE);
  CHECK_EQ(p.display.page(), PERF_LOOPER_PAGE);
  CHECK_EQ(p.display.text("stateT"), "NO NAMPLIFIRE");
}

SCENARIO("looper: a Mode message, the flow editor's VIEW 3 thrice, and the state's touch") {
  Pedal p;
  p.storePreset(2, makePreset("LOOPER", {modeMsg(PRESS, LOOPER_MODE)}));
  p.boot();
  p.press(3);
  p.run(100);
  CHECK_EQ(p.state().footswitchMode, LOOPER_MODE);
  CHECK_EQ(p.display.page(), PERF_LOOPER_PAGE);
  // The flow: Presets alone, so a touch on the state opens the flow editor.
  p.touch(PERF_LOOPER_STATE_T);
  p.run(100);
  CHECK_EQ(p.display.page(), FLOW_PAGE);
  p.press(6);
  p.press(6);
  p.press(6);
  CHECK_EQ(p.display.text("b1"), "LOOPER");
  CHECK_EQ(p.display.text("hint"), "VIEW 3 AGAIN: VIEW 3");
  p.press(8); // DONE
  p.run(100);
  p.pressPair(7, 8);
  p.run(100);
  CHECK_EQ(p.state().footswitchMode, LOOPER_MODE);
  CHECK_EQ(p.display.page(), PERF_LOOPER_PAGE);
  // The state's touch: the next view of the flow, Presets.
  p.touch(PERF_LOOPER_STATE_T);
  p.run(100);
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
}

// The switches

SCENARIO("looper: LOOP sends Press once its press counts and Release when let go; STOP; UNDO; CLEAR only held 0.6 s") {
  Pedal p;
  FakeLooper looper;
  looper.state = MARK | PLAY;
  looper.length = 800;
  bootIntoLooper(p, looper);
  // 5 is in the pair 5 + 6: its press waits the pair window (and the 10 ms
  // of the debounce) before it counts.
  p.down(5);
  p.run(45);
  CHECK_EQ(commandsIn(p.namWaiting()), "");
  p.run(25);
  CHECK_EQ(commandsIn(p.namWaiting()), "1");
  // Held: nothing more (the NAMplifire times a hold itself).
  p.run(800);
  CHECK_EQ(commandsIn(p.namWaiting()), "1");
  p.up(5);
  p.run(60);
  CHECK_EQ(commandsIn(serve(p, looper)), "1, 2");
  // A tap.
  p.press(5);
  CHECK_EQ(commandsIn(serve(p, looper)), "1, 2");
  p.press(6);
  CHECK_EQ(commandsIn(serve(p, looper)), "5");
  p.press(8);
  CHECK_EQ(commandsIn(serve(p, looper)), "6");
  // CLEAR: switch 1 has no pair here and counts at once; lit while held,
  // Clear once it has been held 0.6 s, and only once.
  CHECK_EQ(p.display.attr("fs0.picc"), DARK);
  p.down(1);
  p.run(550);
  CHECK_EQ(commandsIn(p.namWaiting()), "");
  CHECK_EQ(p.display.attr("fs0.picc"), LIT);
  p.run(100);
  CHECK_EQ(commandsIn(p.namWaiting()), "7");
  p.run(1000);
  CHECK_EQ(commandsIn(p.namWaiting()), "7");
  p.up(1);
  p.run(100);
  CHECK_EQ(commandsIn(serve(p, looper)), "7");
  CHECK_EQ(p.display.attr("fs0.picc"), DARK);
  p.press(1, 400);
  CHECK_EQ(commandsIn(serve(p, looper)), "");
  // 2-4 nothing; 1 + 2 and 2 + 3 are no pairs here: no bank step.
  p.press(2);
  p.press(3);
  p.press(4);
  p.pressPair(1, 2);
  p.pressPair(2, 3);
  CHECK_EQ(commandsIn(serve(p, looper)), "");
  CHECK_EQ(p.bank().index, 0);
  CHECK_EQ(p.state().footswitchMode, LOOPER_MODE);
  // A touch on a tile is a tap of its switch.
  p.touch(PERF_LOOPER_FS4);
  CHECK_EQ(commandsIn(serve(p, looper)), "1, 2");
  p.touch(PERF_LOOPER_FS7);
  CHECK_EQ(commandsIn(serve(p, looper)), "6");
  p.touch(PERF_LOOPER_FS0);
  CHECK_EQ(commandsIn(serve(p, looper)), "");
  // 5 + 6 together: the view before in the flow, and no Press.
  p.pressPair(5, 6);
  p.run(100);
  CHECK_EQ(commandsIn(serve(p, looper)), "");
  CHECK_EQ(p.state().footswitchMode, PRESETS_MODE);
}

SCENARIO("looper: RESTART+DUB sends Stop, Play, Rec/Dub, each at once on the answer to the one before; only with a loop") {
  Pedal p;
  FakeLooper looper;
  looper.length = 800;
  bootIntoLooper(p, looper);
  // Empty, recording: nothing.
  for (uint32_t state : {EMPTY, REC}) {
    looper.state = MARK | state;
    settle(p, looper);
    p.press(7);
    CHECK_EQ(commandsIn(serve(p, looper)), "");
  }
  // Playing, overdubbing, on a provisional press, stopped: the three.
  for (uint32_t state : {(uint32_t)PLAY, (uint32_t)DUB, PLAY | HOLD, (uint32_t)STOP}) {
    looper.state = MARK | state;
    settle(p, looper);
    p.press(7);
    servePolls(p, looper);
    // Stop alone, until it is answered; nothing goes between them, no poll
    // either, and a second press does nothing.
    CHECK_EQ(p.namWaiting(), cmd(CMD_STOP));
    p.run(300);
    p.press(7);
    CHECK_EQ(p.namWaiting(), cmd(CMD_STOP));
    // Each goes out on the answer to the one before, in the same pass.
    answer(p, looper, cmd(CMD_STOP), 0);
    CHECK_EQ(p.namWaiting(), cmd(CMD_PLAY));
    answer(p, looper, cmd(CMD_PLAY), 0);
    CHECK_EQ(p.namWaiting(), cmd(CMD_REC_DUB));
    answer(p, looper, cmd(CMD_REC_DUB), 0);
    CHECK_EQ(commandsIn(p.namWaiting()), "");
    serve(p, looper);
  }
  // One that is not taken ends it there.
  looper.state = MARK | PLAY;
  settle(p, looper);
  p.press(7);
  servePolls(p, looper);
  CHECK_EQ(p.namWaiting(), cmd(CMD_STOP));
  p.namReply(afp::ST_BAD_ARG, {}, 0);
  CHECK_EQ(commandsIn(p.namWaiting()), "");
  serve(p, looper);
  // Without a NAMplifire: nothing.
  p.namLink(false);
  p.press(7);
  p.press(5);
  CHECK_EQ(p.namSent(), "");
}

// What the page shows

SCENARIO("looper: the tiles and the strip follow the LOOPER answer") {
  Pedal p;
  FakeLooper looper;
  bootIntoLooper(p, looper);
  auto restart = centredLines("RESTART", "+DUB");
  // Empty: the tiles dark; STOP and RESTART+DUB dim, they would do nothing.
  CHECK_EQ(p.display.text("fs0"), "CLEAR");
  CHECK_EQ(p.display.text("fs1"), "");
  CHECK_EQ(p.display.text("fs4"), "LOOP");
  CHECK_EQ(p.display.text("fs5"), "STOP");
  CHECK_EQ(p.display.text("fs6"), restart);
  CHECK_EQ(p.display.text("fs7"), "UNDO");
  for (int i = 0; i < 8; i++) {
    CHECK_EQ(p.display.attr("fs" + std::to_string(i) + ".picc"), DARK);
  }
  CHECK_EQ(p.display.attr("fs4.pco"), CREAM);
  CHECK_EQ(p.display.attr("fs5.pco"), MUTED);
  CHECK_EQ(p.display.attr("fs6.pco"), MUTED);
  CHECK_EQ(p.display.text("stateT"), "EMPTY");
  CHECK_EQ(p.display.attr("stateT.pco"), MUTED);
  CHECK_EQ(p.display.text("timeT"), "");
  CHECK_EQ(p.display.attr("posBar.val"), "0");
  // Recording: LOOP red, the length so far.
  looper.state = MARK | REC;
  looper.length = 523;
  settle(p, looper);
  CHECK_EQ(p.display.attr("fs4.picc"), RED);
  CHECK_EQ(p.display.text("stateT"), "REC");
  CHECK_EQ(p.display.attr("stateT.pco"), "63943");
  CHECK_EQ(p.display.text("timeT"), "0:05.2");
  CHECK_EQ(p.display.attr("posBar.val"), "0");
  CHECK_EQ(p.display.attr("fs5.pco"), CREAM);
  CHECK_EQ(p.display.attr("fs6.pco"), MUTED);
  // Playing, an undo offered: LOOP and UNDO yellow, where the playback is.
  looper.state = MARK | PLAY | OFFERED;
  looper.length = 800;
  looper.position = 312;
  settle(p, looper);
  CHECK_EQ(p.display.attr("fs4.picc"), YELLOW);
  CHECK_EQ(p.display.attr("fs7.picc"), YELLOW);
  CHECK_EQ(p.display.text("fs7"), "UNDO");
  CHECK_EQ(p.display.text("stateT"), "PLAY");
  CHECK_EQ(p.display.attr("stateT.pco"), "65030");
  CHECK_EQ(p.display.text("timeT"), "0:03.1 / 0:08.0");
  CHECK_EQ(p.display.attr("posBar.val"), "39");
  CHECK_EQ(p.display.attr("fs5.pco"), CREAM);
  CHECK_EQ(p.display.attr("fs6.pco"), CREAM);
  // The place moves on: only the strip is sent again.
  looper.position = 400;
  p.run(150);
  p.display.setMark();
  serve(p, looper);
  p.run(60);
  CHECK_EQ(p.display.text("timeT"), "0:04.0 / 0:08.0");
  CHECK_EQ(p.display.attr("posBar.val"), "50");
  CHECK_EQ(p.display.count("fs"), 0);
  CHECK_EQ(p.display.count("stateT"), 0);
  // Overdubbing, and a provisional press: red and yellow.
  looper.state = MARK | DUB | OFFERED;
  settle(p, looper);
  CHECK_EQ(p.display.attr("fs4.picc"), RED_YELLOW);
  CHECK_EQ(p.display.text("stateT"), "DUB");
  CHECK_EQ(p.display.attr("stateT.pco"), "64325");
  looper.state = MARK | PLAY | HOLD;
  settle(p, looper);
  CHECK_EQ(p.display.attr("fs4.picc"), RED_YELLOW);
  CHECK_EQ(p.display.text("stateT"), "DUB");
  CHECK_EQ(p.display.attr("fs7.picc"), DARK);
  // Stopped, the last overdub undone: LOOP framed, UNDO says REDO in red,
  // STOP dim.
  looper.state = MARK | STOP | UNDONE;
  looper.position = 0;
  settle(p, looper);
  CHECK_EQ(p.display.attr("fs4.picc"), STOPPED);
  CHECK_EQ(p.display.text("fs7"), "REDO");
  CHECK_EQ(p.display.attr("fs7.picc"), RED);
  CHECK_EQ(p.display.text("stateT"), "STOP");
  CHECK_EQ(p.display.attr("stateT.pco"), CREAM);
  CHECK_EQ(p.display.text("timeT"), "0:00.0 / 0:08.0");
  CHECK_EQ(p.display.attr("fs5.pco"), MUTED);
  CHECK_EQ(p.display.attr("fs6.pco"), CREAM);
  // FULL and WAIT after the state.
  looper.state = MARK | PLAY | FULL;
  looper.length = 7990;
  looper.position = 7240;
  settle(p, looper);
  CHECK_EQ(p.display.text("stateT"), "PLAY FULL");
  CHECK_EQ(p.display.text("timeT"), "1:12.4 / 1:19.9");
  CHECK_EQ(p.display.attr("posBar.val"), "90");
  looper.state = MARK | PLAY | WAIT;
  settle(p, looper);
  CHECK_EQ(p.display.text("stateT"), "PLAY WAIT");
  // The SDRAM failed its check: the looper does not record.
  looper.state = MARK | EMPTY | BAD;
  settle(p, looper);
  CHECK_EQ(p.display.text("stateT"), "SDRAM BAD");
  CHECK_EQ(p.display.attr("fs4.pco"), MUTED);
  // DSP 2 without the looper, and a firmware without the request.
  looper.state = 0;
  settle(p, looper);
  CHECK_EQ(p.display.text("stateT"), "NO LOOPER");
  CHECK_EQ(p.display.attr("fs4.picc"), DARK);
  CHECK_EQ(p.display.attr("fs4.pco"), MUTED);
  CHECK_EQ(p.display.attr("fs0.pco"), MUTED);
  CHECK_EQ(p.display.text("timeT"), "");
  looper.state = MARK | PLAY;
  looper.hasRequest = false;
  settle(p, looper);
  CHECK_EQ(p.display.text("stateT"), "NO LOOPER");
  // No NAMplifire.
  looper.hasRequest = true;
  settle(p, looper);
  CHECK_EQ(p.display.attr("fs4.picc"), YELLOW);
  p.namLink(false);
  p.run(100);
  CHECK_EQ(p.display.text("stateT"), "NO NAMPLIFIRE");
  CHECK_EQ(p.display.attr("fs4.picc"), DARK);
  CHECK_EQ(p.display.attr("fs4.pco"), MUTED);
  CHECK_EQ(p.display.text("timeT"), "");
  CHECK_EQ(p.display.attr("posBar.val"), "0");
  // The page as it comes back from the menu: filled again.
  p.namLink(true);
  settle(p, looper);
  p.open(MENU_PAGE);
  p.home();
  serve(p, looper);
  p.run(100);
  CHECK_EQ(p.display.text("stateT"), "PLAY");
  CHECK_EQ(p.display.attr("fs4.picc"), YELLOW);
  CHECK_EQ(p.display.text("fs6"), restart);
}

// The NAM functions

SCENARIO("looper: the NAM functions in a view's slots; RESTART+DUB there asks the state first") {
  Pedal p;
  FakeLooper looper;
  p.factory();
  p.clearView(0);
  p.storeSlot(0, 0, LINK_NAM_FUNCTION, NAM_FUNCTION_LOOP_CLEAR);
  p.storeSlot(0, 4, LINK_NAM_FUNCTION, NAM_FUNCTION_LOOP);
  p.storeSlot(0, 5, LINK_NAM_FUNCTION, NAM_FUNCTION_LOOP_STOP);
  p.storeSlot(0, 6, LINK_NAM_FUNCTION, NAM_FUNCTION_LOOP_RESTART_DUB);
  p.storeSlot(0, 7, LINK_NAM_FUNCTION, NAM_FUNCTION_LOOP_UNDO);
  storeFlow(p, {PRESETS_MODE, VIEW_1_MODE});
  p.boot();
  p.namLink(true);
  p.pressPair(7, 8);
  p.run(100);
  CHECK_EQ(p.state().footswitchMode, VIEW_1_MODE);
  CHECK_EQ(p.display.text("fs0"), centredLines("LOOP", "CLEAR"));
  CHECK_EQ(p.display.text("fs4"), "LOOP");
  CHECK_EQ(p.display.text("fs5"), centredLines("LOOP", "STOP"));
  CHECK_EQ(p.display.text("fs6"), centredLines("RESTART", "+DUB"));
  CHECK_EQ(p.display.text("fs7"), centredLines("LOOP", "UNDO"));
  // Nothing is polled in a user view.
  p.run(1000);
  CHECK_EQ(p.namWaiting(), "");
  p.press(5);
  CHECK_EQ(commandsIn(serve(p, looper)), "1, 2");
  p.press(6);
  CHECK_EQ(commandsIn(serve(p, looper)), "5");
  p.press(8);
  CHECK_EQ(commandsIn(serve(p, looper)), "6");
  // Switch 1 waits for 1 + 2 here; Clear still after 0.6 s held.
  p.press(1, 400);
  CHECK_EQ(commandsIn(serve(p, looper)), "");
  p.press(1, 700);
  CHECK_EQ(commandsIn(serve(p, looper)), "7");
  // RESTART+DUB: the state first, then the three.
  looper.state = MARK | PLAY;
  p.press(7);
  CHECK_EQ(p.namWaiting(), "LOOPER");
  CHECK_EQ(serve(p, looper), "LOOPER, " + cmd(CMD_STOP) + ", " + cmd(CMD_PLAY) + ", " + cmd(CMD_REC_DUB));
  looper.state = MARK | REC;
  p.press(7);
  CHECK_EQ(serve(p, looper), "LOOPER");
  // A touch on a tile is a tap of its switch.
  p.touch(PERF_USER_FS4);
  CHECK_EQ(commandsIn(serve(p, looper)), "1, 2");
  // The assign page names them; the NAM functions are seven.
  p.touch(PERF_USER_EDIT);
  p.touch(PERF_USER_FS4);
  CHECK_EQ(p.display.page(), ASSIGN_PAGE);
  CHECK_EQ(p.display.text("tgtT"), "LOOP");
  const char *const names[] = {"LOOP STOP", "RESTART+DUB", "LOOP UNDO", "LOOP CLEAR", "PRESET DOWN", "PRESET UP", "LOOP"};
  for (const char *name : names) {
    p.touchDown(ASSIGN_TGT_P);
    p.touchUp(ASSIGN_TGT_P);
    CHECK_EQ(p.display.text("tgtT"), name);
  }
}

// Switches 2-4: slots

SCENARIO("looper: switches 2-4 are slots: set with EDIT on assign, they act at once, lit as the NAMplifire is; kept from TVW3 and over power") {
  Pedal p;
  FakeLooper looper;
  p.factory();
  // As the last firmware left the views: four behind TVW3 (table 1.5's
  // numbers: a delay in View 2), and the FRAM after them never written.
  memcpy(p.fram() + layout::VIEWS_FORMAT, "TVW3", 4);
  p.fram()[layout::VIEWS + 16] = LINK_NAM_BLOCK;
  p.fram()[layout::VIEWS + 17] = block("delay");
  memset(p.fram() + layout::VIEWS + 64, 0xa5, 16);
  const std::string view2 = hex({LINK_NAM_BLOCK, block("delay")}) + " 00 00 00 00 00 00 00 00 00 00 00 00 00 00";
  bootIntoLooper(p, looper);
  CHECK_EQ(marker(p, layout::VIEWS_FORMAT), "TVW4");
  CHECK_EQ(viewBytes(p, 1), view2);
  CHECK_EQ(viewBytes(p, 4), "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00");
  // Empty: dark, and a press does nothing.
  for (int i = 1; i <= 3; i++) {
    CHECK_EQ(p.display.text("fs" + std::to_string(i)), "");
    CHECK_EQ(p.display.attr("fs" + std::to_string(i) + ".picc"), DARK);
  }
  p.press(2);
  p.press(3);
  p.press(4);
  std::string asked = serve(p, looper);
  CHECK_EQ(commandsIn(asked), "");
  CHECK(asked.find("LOAD") == std::string::npos);
  CHECK(asked.find("SET") == std::string::npos);
  // EDIT, then the tile of switch 3: assign, with NONE, NAM BLOCK and NAM
  // PRESET only. A fixed switch's tile does nothing meanwhile.
  CHECK_EQ(p.display.attr("edit.picc"), DARK);
  p.touch(PERF_LOOPER_EDIT);
  CHECK_EQ(p.display.attr("edit.picc"), LIT);
  p.touch(PERF_LOOPER_FS4);
  p.touch(PERF_LOOPER_FS0);
  CHECK_EQ(p.display.page(), PERF_LOOPER_PAGE);
  CHECK_EQ(commandsIn(serve(p, looper)), "");
  p.touch(PERF_LOOPER_FS2);
  CHECK_EQ(p.display.page(), ASSIGN_PAGE);
  CHECK_EQ(p.display.text("topF0"), "LOOPER SW 3");
  CHECK(p.display.visible("kS0"));
  CHECK(p.display.visible("kS6"));
  CHECK(p.display.visible("kS7"));
  for (const char *hidden : {"kS1", "kS2", "kS3", "kS4", "kS5", "kS8"}) {
    CHECK(!p.display.visible(hidden));
  }
  CHECK_EQ(p.display.attr("kS0.picc"), pic(PIC_GEN_ASSIGN_SHEET_LIT));
  // A type it doesn't offer can't be chosen.
  p.touch(ASSIGN_K_S1);
  CHECK_EQ(viewBytes(p, 4), "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00");
  // NAM BLOCK, stepped to the delay.
  p.touch(ASSIGN_K_S6);
  CHECK(p.display.visible("mom"));
  for (int i = 0; i < afp::kBlockCount && p.fram()[layout::VIEWS + 64 + 5] != block("delay"); i++) {
    p.touchDown(ASSIGN_TGT_P);
    p.touchUp(ASSIGN_TGT_P);
  }
  CHECK_EQ(p.display.text("tgtT"), "DELAY");
  // Back: EDIT is still on; switch 2's tile, a NAMplifire preset, 005.
  p.touch(ASSIGN_BACK);
  p.run(100);
  CHECK_EQ(p.display.page(), PERF_LOOPER_PAGE);
  CHECK_EQ(p.display.attr("edit.picc"), LIT);
  p.touch(PERF_LOOPER_FS1);
  CHECK_EQ(p.display.text("topF0"), "LOOPER SW 2");
  p.touch(ASSIGN_K_S7);
  for (int i = 0; i < 4; i++) {
    p.touchDown(ASSIGN_TGT_P);
    p.touchUp(ASSIGN_TGT_P);
  }
  CHECK_EQ(p.display.text("tgtT"), "005");
  p.touch(ASSIGN_BACK);
  p.run(100);
  p.touch(PERF_LOOPER_EDIT);
  CHECK_EQ(p.display.attr("edit.picc"), DARK);
  const std::string slots = "00 00 07 04 " + hex({LINK_NAM_BLOCK, block("delay")}) +
                            " 00 00 00 00 00 00 00 00 00 00";
  CHECK_EQ(viewBytes(p, 4), slots);
  CHECK_EQ(viewBytes(p, 1), view2);
  // The tiles: the preset's number (its name once known), the block; dark
  // until the preset is the pedal's and the block is on.
  serve(p, looper);
  p.run(100);
  CHECK_EQ(p.display.text("fs1"), "005");
  CHECK_EQ(p.display.text("fs2"), "DELAY");
  CHECK_EQ(p.display.text("fs3"), "");
  CHECK_EQ(p.display.attr("fs1.picc"), DARK);
  CHECK_EQ(p.display.attr("fs2.picc"), DARK);
  // At once: no pair window (1 + 2 and 2 + 3 have no job here).
  serve(p, looper);
  p.down(2);
  p.run(20);
  CHECK(p.namWaiting().find("LOAD 4") != std::string::npos);
  p.up(2);
  p.run(60);
  serve(p, looper);
  p.run(100);
  CHECK_EQ(p.display.attr("fs1.picc"), LIT);
  const std::string delayOn = std::to_string(param("delay.on"));
  p.press(3);
  CHECK(serve(p, looper).find("SET " + delayOn + " 1") != std::string::npos);
  p.run(100);
  CHECK_EQ(p.display.attr("fs2.picc"), LIT);
  // A touch on the tile toggles it back; the empty slot does nothing.
  p.touch(PERF_LOOPER_FS2);
  CHECK(serve(p, looper).find("SET " + delayOn + " 0") != std::string::npos);
  p.run(100);
  CHECK_EQ(p.display.attr("fs2.picc"), DARK);
  p.press(4);
  asked = serve(p, looper);
  CHECK(asked.find("SET") == std::string::npos && asked.find("LOAD") == std::string::npos);
  // Kept over power, and read as they are: TVW4, no second shift.
  p.powerCycle();
  CHECK_EQ(marker(p, layout::VIEWS_FORMAT), "TVW4");
  CHECK_EQ(viewBytes(p, 4), slots);
  CHECK_EQ(viewBytes(p, 1), view2);
  CHECK_EQ(p.display.page(), PERF_LOOPER_PAGE);
  CHECK_EQ(p.display.text("fs1"), "005");
  CHECK_EQ(p.display.text("fs2"), "DELAY");
}
