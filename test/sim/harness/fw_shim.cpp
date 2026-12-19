// Built into the firmware image: what the harness calls and reads of it by
// name. The firmware itself is src/*.cpp, unchanged.

#include "pedal_state.h"
#include "settings.h"
#include "ui.h"
#include <Arduino.h>

void setup();
void loop();

extern "C" {
void sim_setup() { setup(); }
void sim_loop() { loop(); }
PedalState *sim_state() { return &pedalState; }
Settings *sim_settings() { return &settings; }
PseudoBank *sim_bank() { return &currentBank; }
uint8_t *sim_page() { return &nextionPage; }
}

// The NAMplifire on the USB host port. The simulator is built without the
// link (AMPLIFIRE_LINK): a stand-in takes its place behind nam_link.h. It
// is ready or not as the scenario says, keeps the requests in their order,
// and answers them when the scenario does.

#include "nam_actions.h"
#include "nam_link.h"
#include <cstdio>
#include <deque>
#include <string>

namespace {

struct SimNamRequest {
  uint32_t tag;
  std::string text;
};

bool simNamReady = false;
int16_t simNamPreset = -1;
std::deque<SimNamRequest> simNamWaiting;
std::string simNamSent;

bool simNamIsReady() { return simNamReady; }
int16_t simNamPolledPreset() { return simNamPreset; }

// "SET 259 1", "GETN 27 1", "LOAD 5", "LIST 0 4", "LOOPER".
std::string simNamText(uint8_t op, const uint8_t *args, uint8_t length) {
  char text[48];
  uint16_t index = length >= 2 ? args[0] | args[1] << 8 : 0;
  switch (op) {
  case 3: // GET
    snprintf(text, sizeof(text), "GET %u", index);
    break;
  case 4: // SET
    snprintf(text, sizeof(text), "SET %u %d", index,
             length >= 4 ? (int16_t)(args[2] | args[3] << 8) : 0);
    break;
  case 5: // GETN
    snprintf(text, sizeof(text), "GETN %u %u", index, length >= 3 ? args[2] : 0);
    break;
  case 7: // LOAD
    snprintf(text, sizeof(text), "LOAD %u", length ? args[0] : 0);
    break;
  case 11: // LIST
    snprintf(text, sizeof(text), "LIST %u %u", length ? args[0] : 0,
             length >= 2 ? args[1] : 0);
    break;
  case 32: // LOOPER, no arguments
    snprintf(text, sizeof(text), length ? "LOOPER %u" : "LOOPER", length);
    break;
  default:
    snprintf(text, sizeof(text), "OP %u", op);
    break;
  }
  return text;
}

bool simNamRequest(uint8_t op, const uint8_t *args, uint8_t length,
                   uint32_t tag) {
  if (!simNamReady) {
    return false;
  }
  std::string text = simNamText(op, args, length);
  simNamWaiting.push_back({tag, text});
  simNamSent += (simNamSent.empty() ? "" : ", ") + text;
  return true;
}

void simNamFollow(bool) {}

// What the actions passed on to the link's other listener (the NAMplifire's
// pages, not built here): "PARAM 259 1", "PRESET 12".
std::string simNamChanged;

void simNamChange(uint8_t kind, uint16_t index, int16_t value) {
  char text[32];
  if (kind == 2) { // EV_PRESET
    snprintf(text, sizeof(text), "PRESET %d", value);
  } else {
    snprintf(text, sizeof(text), "PARAM %u %d", index, value);
  }
  simNamChanged += (simNamChanged.empty() ? "" : ", ") + std::string(text);
}

const NamLink SIM_NAM_LINK = {simNamIsReady, simNamPolledPreset, simNamRequest,
                              simNamFollow, simNamChange};

} // namespace

extern "C" {
void sim_nam_link(int ready, int preset) {
  namSetLink(&SIM_NAM_LINK);
  simNamReady = ready;
  simNamPreset = preset;
  // A link that goes away answers what waited with "cancelled".
  if (!ready) {
    simNamWaiting.clear();
  }
  namOnLinkState();
}
// The requests that wait for their answer, oldest first, as sim_nam_sent
// writes them.
const char *sim_nam_waiting() {
  static std::string waiting;
  waiting.clear();
  for (const SimNamRequest &request : simNamWaiting) {
    waiting += (waiting.empty() ? "" : ", ") + request.text;
  }
  return waiting.c_str();
}
const char *sim_nam_sent() {
  static std::string sent;
  sent = simNamSent;
  simNamSent.clear();
  return sent.c_str();
}
const char *sim_nam_changed() {
  static std::string changed;
  changed = simNamChanged;
  simNamChanged.clear();
  return changed.c_str();
}
int sim_nam_reply(uint8_t result, const uint8_t *data, uint8_t length) {
  if (simNamWaiting.empty()) {
    return 0;
  }
  SimNamRequest request = simNamWaiting.front();
  simNamWaiting.pop_front();
  namOnReply(request.tag, result, data, length);
  return 1;
}
void sim_nam_event(uint8_t kind, uint16_t index, int16_t value) {
  namOnEvent(kind, index, value);
}
void sim_nam_note(uint16_t index, int16_t value) { namNoteChange(index, value); }
void sim_nam_learn(int on) {
  if (on) {
    namLearnStart();
  } else {
    namLearnStop();
  }
}
const char *sim_nam_learn_line() { return namLearnLine(); }
}
