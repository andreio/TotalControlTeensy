#include "nam_actions.h"
#include "amplifire_params.h"
#include "links.h"
#include "looper.h"
#include "nam_link.h"
#include "nextion_fonts.h"
#include "nextion_main.h"
#include "pedal_state.h"
#include "perf_pages.h"
#include "presets.h"
#include "storage.h"
#include "ui.h"
#include "view_page.h"
#include <ctype.h>
#include <string.h>

// The NAMplifire from the footswitches (docs/AMPLIFIRE-LINK.md, "Switches"):
// the packing of a NAM message, what the pedal is now (a cache of its
// values, its preset and the names of its presets), the actions, the view's
// tiles kept up to date, and learn. The link is reached through nam_link.h.

uint16_t namUnpack(const uint8_t *three) {
  return (uint16_t)((three[0] & 0x7f) | ((three[1] & 0x7f) << 7) |
                    ((three[2] & 0x03) << 14));
}

void namPack(uint8_t *three, uint16_t value) {
  three[0] = value & 0x7f;
  three[1] = (value >> 7) & 0x7f;
  three[2] = (value >> 14) & 0x03;
}

void namClearMessage(Message &m, NAM_OP op) {
  MSG_ACTION action = m.action;
  m = Message();
  m.type = NAM_TYPE;
  m.action = action;
  m.omni = op;
}

int16_t namParamIndex(uint16_t id16) {
  for (uint16_t i = 0; i < afp::kParamCount; i++) {
    if (afp::kParams[i].id16 == id16) {
      return i;
    }
  }
  return -1;
}

uint16_t namIdOf(uint16_t index) {
  return index < afp::kParamCount ? afp::kParams[index].id16 : 0;
}

static bool isOn(const char *id) {
  size_t n = strlen(id);
  return n > 3 && strcmp(id + n - 3, ".on") == 0;
}

int16_t namOnParam(uint8_t block) {
  if (block >= afp::kBlockCount) {
    return -1;
  }
  const afp::Block &b = afp::kBlocks[block];
  for (uint16_t i = b.first; i < b.first + b.count && i < afp::kParamCount;
       i++) {
    if (afp::kParams[i].block == block && isOn(afp::kParams[i].id)) {
      return i;
    }
  }
  return -1;
}

int16_t namBlockOf(uint16_t onIndex) {
  if (onIndex >= afp::kParamCount || !isOn(afp::kParams[onIndex].id)) {
    return -1;
  }
  return afp::kParams[onIndex].block;
}

static int16_t blockNamed(const char *id) {
  for (uint8_t b = 0; b < afp::kBlockCount; b++) {
    if (strcmp(afp::kBlocks[b].id, id) == 0) {
      return b;
    }
  }
  return -1;
}

void namDefaultView(View view) {
  static const char *const BLOCKS[] = {"comp",  "drive",  "mod",
                                       "delay", "reverb", "tuner"};
  for (uint8_t i = 0; i < VIEW_SLOTS; i++) {
    view[i] = Link();
  }
  view[0].type = LINK_NAM_FUNCTION;
  view[0].target = NAM_FUNCTION_PRESET_DOWN;
  view[1].type = LINK_NAM_FUNCTION;
  view[1].target = NAM_FUNCTION_PRESET_UP;
  for (uint8_t i = 0; i < 6; i++) {
    int16_t b = blockNamed(BLOCKS[i]);
    if (b >= 0) {
      view[2 + i].type = LINK_NAM_BLOCK;
      view[2 + i].target = b;
    }
  }
}

static_assert(NAM_VIEW == VIEW_COUNT - 1, "the NAMplifire view is the last");

// Table 1.4.x had 44 blocks, the gate (0) to the tuner (43); table 1.5 has
// the Drop at 0, the same 44 after it in the same order, then the looper.
const uint8_t BLOCKS_1_4 = 44;
static_assert(afp::B_DROP == 0 && afp::B_GATE == 1 && afp::B_TUNER == 44,
              "a table whose blocks are not table 1.4's one higher: "
              "namBlocksFrom14 must map them by name");

void namBlocksFrom14(View view) {
  for (uint8_t slot = 0; slot < VIEW_SLOTS; slot++) {
    if (view[slot].type == LINK_NAM_BLOCK && view[slot].target < BLOCKS_1_4) {
      view[slot].target++;
    }
  }
}

// ---- what the NAMplifire is now ---------------------------------------------

const uint16_t PARAMS = afp::kParamCount;
const uint8_t PRESETS = afp::kPresetCount;
const uint8_t NAME_LEN = afp::kNameLen;
const uint8_t GETN_MAX = 29; // values in one GETN
const uint8_t LIST_MAX = 4;  // names in one LIST
// GETN and LIST requests on their way at once: the link's queue (12) is
// shared with the NAMplifire pages and the actions.
const uint8_t READS_AT_ONCE = 2;
// After a read failed, or the queue was full.
const uint32_t RETRY_MS = 1000;
const uint32_t BUSY_MS = 100;
// Learn stops by itself when nothing was learned for this long.
const uint32_t LEARN_MS = 20000;
// What learn did shows for this long after it.
const uint32_t NOTICE_MS = 3000;
// The tiles and the header are drawn again at most this often.
const uint32_t DRAW_MS = 40;
const uint8_t PENDING_MAX = 8;
// learnT, the NAMplifire view's line: 200 px less its border, in the
// smallest fitted font (dinc24, FIT_FONTS[0]), 32 characters.
const uint16_t LINE_WIDTH = 196;
const size_t LINE_SIZE = 33;

// Bit per parameter, and per preset.
const uint16_t PARAM_BYTES = (PARAMS + 7) / 8;
const uint8_t PRESET_BYTES = (PRESETS + 7) / 8;

static bool bitOf(const uint8_t *bits, uint16_t i) {
  return bits[i >> 3] & (1 << (i & 7));
}

static void setBitOf(uint8_t *bits, uint16_t i, bool on) {
  if (on) {
    bits[i >> 3] |= 1 << (i & 7);
  } else {
    bits[i >> 3] &= ~(1 << (i & 7));
  }
}

// The values: known, read again (since learn started), asked for (a GETN on
// its way), wanted (a tile shows them: read again after a preset change)
// and needed once (an action waits for them).
static int16_t values[PARAMS];
static uint8_t known[PARAM_BYTES];
static uint8_t stale[PARAM_BYTES];
static uint8_t asked[PARAM_BYTES];
static uint8_t wanted[PARAM_BYTES];
static uint8_t needed[PARAM_BYTES];
static bool wantAll = false; // while learning: every value
// Something may be to read: the reads look for it.
static bool scanNeeded = true;
static uint8_t reads = 0;
static bool retrying = false;
static uint32_t retryAt = 0;

// The names of the pedal's presets: known, fresh (read since the view
// showed), wanted, asked for.
static char names[PRESETS][NAME_LEN + 1];
static uint8_t nameKnown[PRESET_BYTES];
static uint8_t nameFresh[PRESET_BYTES];
static uint8_t nameWanted[PRESET_BYTES];
static uint8_t nameAsked[PRESET_BYTES];

// The pedal's preset: from its preset events and our own loads, and from
// POLL when it changes there without an event (the NAMplifire pages' loads).
static int16_t trackedPreset = -1;
// The preset the last LOAD asked for while it waits for its reply, -1 for
// none: a step pressed meanwhile goes on from it, not from the pedal's.
static int16_t loadingPreset = -1;
static int16_t polledPreset = -1;

// A toggle or a step whose value is not known yet: it is read first.
struct Pending {
  uint16_t index;
  uint8_t op; // NAM_BLOCK_TOGGLE, NAM_PARAM_TOGGLE, NAM_PARAM_STEP; NAM_BLOCK_ON
              // (namSwitchOn: set only if off)
  int16_t a, b;
};
static Pending pending[PENDING_MAX];
static uint8_t pendingCount = 0;

// A momentary block that is held: what it was before the press.
enum HELD : uint8_t { HELD_NONE, HELD_OFF, HELD_ON, HELD_UNKNOWN };
static uint8_t held[afp::kBlockCount] = {};

// What is to be drawn again.
enum DRAW : uint8_t {
  DRAW_TILES = 1,  // the tiles of the view that shows
  DRAW_HEADER = 2, // the NAMplifire view's header and status line
};
static uint8_t dirty = 0;
static uint32_t drawnAt = 0;
static bool viewShown = false;

// The requests' tags: the operation, and what its reply needs to be read.
enum LOAD_STEP : uint8_t { STEP_NONE, STEP_DOWN, STEP_UP };

static uint32_t tagOf(uint8_t op, uint32_t a, uint32_t b) {
  return op | (a & 0xffff) << 8 | (b & 0xff) << 24;
}

static bool linkReady() {
  const NamLink *link = namLink();
  return link && link->ready();
}

static bool linkRequest(uint8_t op, const uint8_t *args, uint8_t length,
                        uint32_t tag) {
  const NamLink *link = namLink();
  return link && link->request(op, args, length, tag);
}

// A SET or a LOAD of ours that the pedal has done: the NAMplifire's pages
// show it as they show the pedal's own changes, which come as events.
static void tellChanged(uint8_t kind, uint16_t index, int16_t value) {
  const NamLink *link = namLink();
  if (link && link->changed) {
    link->changed(kind, index, value);
  }
}

static int16_t readWord(const uint8_t *data) {
  return (int16_t)(data[0] | data[1] << 8);
}

// A pedal's name (12 characters padded with spaces) as text.
static void copyName(char *out, const uint8_t *in) {
  memcpy(out, in, NAME_LEN);
  out[NAME_LEN] = '\0';
  for (int i = NAME_LEN - 1; i >= 0 && (out[i] == ' ' || !out[i]); i--) {
    out[i] = '\0';
  }
}

static void upper(char *text) {
  for (; *text; text++) {
    *text = toupper((unsigned char)*text);
  }
}

static bool wantedAt(uint16_t i) {
  return wantAll || bitOf(wanted, i) || bitOf(needed, i);
}

static bool toRead(uint16_t i) {
  return !bitOf(asked, i) &&
         (bitOf(stale, i) || (wantedAt(i) && !bitOf(known, i)));
}

static void want(uint8_t *bits, uint16_t i) {
  if (!bitOf(bits, i)) {
    setBitOf(bits, i, true);
    scanNeeded = true;
  }
}

static void applyAction(uint16_t index, uint8_t op, int16_t a, int16_t b);

static int8_t findPending(uint16_t index) {
  for (uint8_t k = 0; k < pendingCount; k++) {
    if (pending[k].index == index) {
      return k;
    }
  }
  return -1;
}

static void removePending(uint8_t k) {
  pendingCount--;
  memmove(&pending[k], &pending[k + 1], (pendingCount - k) * sizeof(Pending));
}

// The value is known now: what waited for it is done, in the order it came.
static void runPending(uint16_t index) {
  int8_t k;
  while ((k = findPending(index)) >= 0) {
    Pending next = pending[k];
    removePending(k);
    applyAction(next.index, next.op, next.a, next.b);
  }
}

// The value could not be read: what waited for it is dropped.
static void dropPending(uint16_t first, uint16_t count) {
  for (uint8_t k = 0; k < pendingCount;) {
    if (pending[k].index >= first && pending[k].index < first + count) {
      setBitOf(needed, pending[k].index, false);
      removePending(k);
    } else {
      k++;
    }
  }
}

// A block's "on" that changed lights or darkens its tiles.
static void storeValue(uint16_t index, int16_t value, bool run) {
  bool changed = !bitOf(known, index) || values[index] != value;
  values[index] = value;
  setBitOf(known, index, true);
  setBitOf(stale, index, false);
  setBitOf(needed, index, false);
  if (changed && namBlockOf(index) >= 0) {
    dirty |= DRAW_TILES;
  }
  if (run) {
    runPending(index);
  }
}

static void forgetValue(uint16_t index) {
  setBitOf(known, index, false);
  scanNeeded = true;
  if (namBlockOf(index) >= 0) {
    dirty |= DRAW_TILES;
  }
}

// A load changes the values of the preset without an event for each.
static void presetChanged() {
  for (uint16_t i = 0; i < afp::kPresetParamCount; i++) {
    setBitOf(known, i, false);
  }
  scanNeeded = true;
  dirty |= DRAW_TILES | DRAW_HEADER;
}

// SET: held to the parameter's range. The value counts at once, so that the
// tiles and the next toggle follow; the reply says what it is then.
static void setValue(uint16_t index, int32_t value) {
  const afp::Param &param = afp::kParams[index];
  value = value < param.min ? param.min : value > param.max ? param.max : value;
  const uint8_t args[] = {(uint8_t)index, (uint8_t)(index >> 8), (uint8_t)value,
                          (uint8_t)((uint16_t)value >> 8)};
  if (linkRequest(afp::OP_SET, args, sizeof(args),
                  tagOf(afp::OP_SET, index, 0))) {
    storeValue(index, (int16_t)value, false);
  }
}

// An enumeration goes round; a value is held at its ends (setValue).
static int32_t stepped(uint16_t index, int16_t value, int16_t step) {
  const afp::Param &param = afp::kParams[index];
  if (param.type != afp::Type::Enum) {
    return (int32_t)value + step;
  }
  int32_t range = (int32_t)param.max - param.min + 1;
  int32_t at = ((int32_t)value - param.min + step) % range;
  return param.min + (at < 0 ? at + range : at);
}

static void applyAction(uint16_t index, uint8_t op, int16_t a, int16_t b) {
  int16_t value = values[index];
  switch (op) {
  case NAM_BLOCK_TOGGLE:
    setValue(index, value ? 0 : 1);
    break;
  case NAM_PARAM_TOGGLE:
    setValue(index, value == a ? b : a);
    break;
  case NAM_PARAM_STEP:
    setValue(index, stepped(index, value, b));
    break;
  // namSwitchOn: only when it is off.
  case NAM_BLOCK_ON:
    if (!value) {
      setValue(index, 1);
    }
    break;
  }
}

// A toggle or a step needs the value: one that is not known is read first.
static void act(uint16_t index, uint8_t op, int16_t a, int16_t b) {
  if (bitOf(known, index)) {
    applyAction(index, op, a, b);
    return;
  }
  if (pendingCount == PENDING_MAX) {
    return;
  }
  pending[pendingCount++] = {index, op, a, b};
  want(needed, index);
}

static void load(uint8_t preset, uint8_t step, uint8_t tries) {
  if (linkRequest(afp::OP_LOAD, &preset, 1,
                  tagOf(afp::OP_LOAD, preset | step << 8, tries))) {
    loadingPreset = preset;
  }
}

// From the pedal's preset, round 127 and 0. Without one, up starts at 0 and
// down at 127.
static void stepPreset(bool up) {
  int16_t preset = loadingPreset >= 0 ? loadingPreset : namPreset();
  uint8_t to;
  if (preset < 0) {
    to = up ? 0 : PRESETS - 1;
  } else {
    to = (preset + (up ? 1 : PRESETS - 1)) % PRESETS;
  }
  load(to, up ? STEP_UP : STEP_DOWN, 1);
}

// ---- reading ----------------------------------------------------------------

enum ASK : uint8_t { ASK_NOTHING, ASK_SENT, ASK_BUSY };

// One GETN for the first value to read and those after it in reach.
static uint8_t askValues() {
  for (uint16_t first = 0; first < PARAMS; first++) {
    if (!toRead(first)) {
      continue;
    }
    uint16_t end = first + GETN_MAX < PARAMS ? first + GETN_MAX : PARAMS;
    uint16_t last = first;
    for (uint16_t i = first + 1; i < end; i++) {
      if (toRead(i)) {
        last = i;
      }
    }
    uint8_t count = last - first + 1;
    const uint8_t args[] = {(uint8_t)first, (uint8_t)(first >> 8), count};
    if (!linkRequest(afp::OP_GETN, args, sizeof(args),
                     tagOf(afp::OP_GETN, first, count))) {
      return ASK_BUSY;
    }
    for (uint16_t i = first; i <= last; i++) {
      setBitOf(asked, i, true);
    }
    reads++;
    return ASK_SENT;
  }
  return ASK_NOTHING;
}

// One LIST for the four presets around the first name to read.
static uint8_t askNames() {
  for (uint8_t preset = 0; preset < PRESETS; preset++) {
    if (!bitOf(nameWanted, preset) || bitOf(nameAsked, preset)) {
      continue;
    }
    uint8_t first = preset - preset % LIST_MAX;
    const uint8_t args[] = {first, LIST_MAX};
    if (!linkRequest(afp::OP_LIST, args, sizeof(args),
                     tagOf(afp::OP_LIST, first, LIST_MAX))) {
      return ASK_BUSY;
    }
    for (uint8_t i = first; i < first + LIST_MAX; i++) {
      setBitOf(nameAsked, i, true);
    }
    reads++;
    return ASK_SENT;
  }
  return ASK_NOTHING;
}

static void retryLater(uint32_t ms) {
  retrying = true;
  retryAt = millis() + ms;
  scanNeeded = true;
}

static void readWanted(uint32_t now) {
  if (!scanNeeded || (retrying && (int32_t)(now - retryAt) < 0)) {
    return;
  }
  retrying = false;
  while (reads < READS_AT_ONCE) {
    uint8_t sent = askValues();
    if (sent == ASK_NOTHING) {
      sent = askNames();
    }
    if (sent == ASK_BUSY) {
      retryLater(BUSY_MS);
      return;
    }
    if (sent == ASK_NOTHING) {
      scanNeeded = false;
      return;
    }
  }
}

// ---- replies ----------------------------------------------------------------

static void onValues(uint16_t first, uint8_t count, uint8_t result,
                     const uint8_t *data, uint8_t length) {
  for (uint16_t i = first; i < first + count && i < PARAMS; i++) {
    setBitOf(asked, i, false);
  }
  scanNeeded = true;
  if (result != 0 || length < 2 * count) {
    dropPending(first, count);
    retryLater(RETRY_MS);
    return;
  }
  for (uint8_t k = 0; k < count && first + k < PARAMS; k++) {
    storeValue(first + k, readWord(data + 2 * k), true);
  }
}

static void onNames(uint8_t first, uint8_t count, uint8_t result,
                    const uint8_t *data, uint8_t length) {
  for (uint8_t i = first; i < first + count && i < PRESETS; i++) {
    setBitOf(nameAsked, i, false);
  }
  scanNeeded = true;
  if (result != 0) {
    retryLater(RETRY_MS);
    return;
  }
  for (uint8_t k = 0;
       k < count && (k + 1) * (NAME_LEN + 1) <= length && first + k < PRESETS;
       k++) {
    uint8_t preset = first + k;
    const uint8_t *item = data + k * (NAME_LEN + 1);
    char name[NAME_LEN + 1] = "";
    if (item[0] == afp::SLOT_OK) {
      copyName(name, item + 1);
    }
    if (!bitOf(nameKnown, preset) || strcmp(name, names[preset])) {
      dirty |= DRAW_TILES | DRAW_HEADER;
    }
    strlcpy(names[preset], name, sizeof(names[preset]));
    setBitOf(nameKnown, preset, true);
    setBitOf(nameFresh, preset, true);
    setBitOf(nameWanted, preset, false);
  }
}

// A step through the presets passes those that can't be loaded.
static void onLoaded(uint8_t preset, uint8_t step, uint8_t tries,
                     uint8_t result) {
  // The last LOAD asked for has its answer.
  if (loadingPreset == preset) {
    loadingPreset = -1;
  }
  if (result == 0) {
    trackedPreset = preset;
    presetChanged();
    tellChanged(afp::EV_PRESET, 0, preset);
    return;
  }
  bool skip = result == afp::ST_EMPTY || result == afp::ST_INVALID ||
              result == afp::ST_NEWER;
  if (step != STEP_NONE && skip && tries < PRESETS - 1) {
    load((preset + (step == STEP_UP ? 1 : PRESETS - 1)) % PRESETS, step,
         tries + 1);
  }
}

void namOnReply(uint32_t tag, uint8_t result, const uint8_t *data,
                uint8_t length) {
  uint8_t op = tag & 0xff;
  if (op == LOOPER_TAG) {
    looperOnReply(tag, result, data, length);
    return;
  }
  uint16_t a = (tag >> 8) & 0xffff;
  uint8_t b = tag >> 24;
  switch (op) {
  case afp::OP_GETN:
    if (reads) {
      reads--;
    }
    onValues(a, b, result, data, length);
    break;
  case afp::OP_LIST:
    if (reads) {
      reads--;
    }
    onNames(a, b, result, data, length);
    break;
  case afp::OP_SET:
    if (a >= PARAMS) {
      break;
    }
    if (result == 0 && length >= 2) {
      tellChanged(afp::EV_PARAM, a, readWord(data));
      storeValue(a, readWord(data), true);
    } else {
      forgetValue(a);
    }
    break;
  case afp::OP_LOAD:
    onLoaded(a & 0xff, a >> 8, b, result);
    break;
  }
}

// ---- doing ------------------------------------------------------------------

void namFire(const Message &m) {
  if (!linkReady()) {
    return;
  }
  switch (m.omni) {
  case NAM_LOAD:
    load(m.pcNumber & 0x7f, STEP_NONE, 0);
    return;
  case NAM_PRESET_DOWN:
  case NAM_PRESET_UP:
    stepPreset(m.omni == NAM_PRESET_UP);
    return;
  }
  int16_t index = namParamIndex(namParamId(m));
  if (index < 0) {
    return;
  }
  switch (m.omni) {
  case NAM_BLOCK_OFF:
  case NAM_BLOCK_ON:
    setValue(index, m.omni == NAM_BLOCK_ON);
    break;
  case NAM_PARAM_SET:
    setValue(index, namValueA(m));
    break;
  case NAM_BLOCK_TOGGLE:
  case NAM_PARAM_TOGGLE:
  case NAM_PARAM_STEP:
    act(index, m.omni, namValueA(m), namValueB(m));
    break;
  }
}

// The preset steps, and the looper's controls (looper.h). Loop clear acts
// when held, not on the press.
static void pressFunction(uint8_t function) {
  switch (function) {
  case NAM_FUNCTION_PRESET_DOWN:
  case NAM_FUNCTION_PRESET_UP:
    stepPreset(function == NAM_FUNCTION_PRESET_UP);
    break;
  case NAM_FUNCTION_LOOP:
    looperLoopDown();
    break;
  case NAM_FUNCTION_LOOP_STOP:
    looperStop();
    break;
  case NAM_FUNCTION_LOOP_RESTART_DUB:
    looperRestartDub();
    break;
  case NAM_FUNCTION_LOOP_UNDO:
    looperUndo();
    break;
  }
}

void namLinkPressed(Link link) {
  if (!linkReady()) {
    return;
  }
  switch (link.type) {
  case LINK_NAM_BLOCK: {
    int16_t on = namOnParam(link.target);
    if (on < 0) {
      return;
    }
    if (link.momentary && !bitOf(known, on)) {
      held[link.target] = HELD_UNKNOWN;
    } else if (link.momentary) {
      held[link.target] = values[on] ? HELD_ON : HELD_OFF;
    }
    act(on, NAM_BLOCK_TOGGLE, 0, 0);
    break;
  }
  case LINK_NAM_PRESET:
    if (link.target < PRESETS) {
      load(link.target, STEP_NONE, 0);
    }
    break;
  case LINK_NAM_FUNCTION:
    pressFunction(link.target);
    break;
  }
}

// A momentary block goes back to what it was before the press; the looper's
// one-button control is let go.
void namLinkReleased(Link link) {
  if (link.type == LINK_NAM_FUNCTION && link.target == NAM_FUNCTION_LOOP) {
    looperLoopUp();
    return;
  }
  if (link.type != LINK_NAM_BLOCK || !link.momentary ||
      link.target >= afp::kBlockCount) {
    return;
  }
  uint8_t before = held[link.target];
  held[link.target] = HELD_NONE;
  int16_t on = namOnParam(link.target);
  if (before == HELD_NONE || on < 0 || !linkReady()) {
    return;
  }
  if (before == HELD_UNKNOWN) {
    act(on, NAM_BLOCK_TOGGLE, 0, 0);
  } else {
    setValue(on, before == HELD_ON);
  }
}

// Read again even when it is known: it may have changed on the NAMplifire
// without an event that reached us.
void namSwitchOn(uint16_t index) {
  if (!linkReady() || index >= PARAMS) {
    return;
  }
  forgetValue(index);
  act(index, NAM_BLOCK_ON, 0, 0);
}

// ---- what the NAMplifire is now ---------------------------------------------

int8_t namBlockOn(uint8_t block) {
  int16_t on = namOnParam(block);
  if (on < 0 || !linkReady()) {
    return -1;
  }
  want(wanted, on);
  return bitOf(known, on) ? values[on] != 0 : -1;
}

int16_t namPreset() {
  if (!linkReady()) {
    return -1;
  }
  return trackedPreset >= 0 ? trackedPreset : namLink()->preset();
}

bool namPresetName(uint8_t preset, char *name13) {
  name13[0] = '\0';
  if (preset >= PRESETS || !linkReady()) {
    return false;
  }
  if (!bitOf(nameFresh, preset)) {
    want(nameWanted, preset);
  }
  if (!bitOf(nameKnown, preset)) {
    return false;
  }
  strlcpy(name13, names[preset], NAME_LEN + 1);
  return true;
}

// ---- the view ---------------------------------------------------------------

// The names may have changed since (NAME_SET and STORE on the NAMplifire
// pages): they are read again as the tiles ask for them.
void namViewShown() {
  if (viewShown) {
    return;
  }
  viewShown = true;
  memset(nameFresh, 0, sizeof(nameFresh));
  dirty |= DRAW_TILES | DRAW_HEADER;
  const NamLink *link = namLink();
  if (link) {
    link->follow(true);
  }
}

void namViewHidden() {
  if (!viewShown) {
    return;
  }
  viewShown = false;
  const NamLink *link = namLink();
  if (link) {
    link->follow(false);
  }
}

// ---- learn ------------------------------------------------------------------

enum LEARNED : uint8_t {
  LEARNED_NOTHING,
  LEARNED_BLOCK,  // a block's "on": learnedIndex is the parameter
  LEARNED_PRESET, // learnedIndex is the preset
  LEARNED_VALUE,  // any other parameter
};

static bool learning = false;
static uint32_t learnStarted = 0;
static uint8_t learned = LEARNED_NOTHING;
static uint16_t learnedIndex = 0;
static bool beforeKnown = false;
static int16_t before = 0;
static int16_t after = 0;
static char notice[LINE_SIZE] = "";
static bool noticeShown = false;
static uint32_t noticeAt = 0;

static void showNotice(const char *text) {
  strlcpy(notice, text, sizeof(notice));
  noticeShown = true;
  noticeAt = millis();
  dirty |= DRAW_HEADER;
}

static uint16_t lineWidth(const char *text) {
  uint16_t width = 0;
  for (; *text; text++) {
    char c = *text >= 0x20 && *text <= 0x7e ? *text : '?';
    width += FIT_FONTS[0].widths[c - 0x20];
  }
  return width;
}

static bool fitsLine(const char *text) {
  return strlen(text) < LINE_SIZE && lineWidth(text) <= LINE_WIDTH;
}

// Cut at its end until it fits the line.
static void cutToLine(char *text) {
  size_t length = strlen(text);
  while (length && (!fitsLine(text) || text[length - 1] == ' ')) {
    text[--length] = '\0';
  }
}

static void joinText(char *out, size_t size, const char *first,
                     const char *second) {
  strlcpy(out, first, size);
  strlcat(out, second, size);
}

// A text for the line from the first of the titles (longest first) that fits
// after `start`; the last one cut, when none does.
static void fitTitle(char *line, const char *start, const char *const *titles,
                     uint8_t count) {
  for (uint8_t i = 0; i < count; i++) {
    joinText(line, LINE_SIZE, start, titles[i]);
    if (fitsLine(line)) {
      return;
    }
  }
  cutToLine(line);
}

// What was learned, and what to do: "DELAY ON: PRESS A SWITCH", shorter
// when the title is long ("DELAY WET LEVEL: PRESS A SW").
static void learnedLine(char *line, const char *const *titles,
                        uint8_t count) {
  static const char *const ENDS[] = {": PRESS A SWITCH", ": PRESS A SW"};
  for (const char *end : ENDS) {
    for (uint8_t i = 0; i < count; i++) {
      joinText(line, LINE_SIZE, titles[i], end);
      if (fitsLine(line)) {
        return;
      }
    }
  }
  char title[LINE_SIZE];
  strlcpy(title, titles[count - 1], sizeof(title));
  size_t length = strlen(title);
  do {
    title[length] = '\0';
    joinText(line, LINE_SIZE, title, ENDS[1]);
  } while (!fitsLine(line) && length--);
}

// The titles of what was learned, longest first: "NOISE GATE ON", "GATE
// ON"; "PRESET 012 CLEAN", "012 CLEAN", "PRESET 012" (the number as the
// NAMplifire shows it, 1-128); "DELAY WET LEVEL", "DELA WET LEVEL", "DELA
// WET LEV".
const uint8_t TITLES = 3;
typedef char Titles[TITLES][LINE_SIZE];

static uint8_t blockTitles(uint8_t block, Titles titles) {
  snprintf(titles[0], LINE_SIZE, "%s ON", afp::kBlocks[block].shortName);
  snprintf(titles[1], LINE_SIZE, "%s ON", afp::kBlocks[block].lcd);
  upper(titles[0]);
  upper(titles[1]);
  return 2;
}

static uint8_t presetTitles(uint8_t preset, Titles titles) {
  char name[NAME_LEN + 1];
  if (!namPresetName(preset, name) || !name[0]) {
    snprintf(titles[0], LINE_SIZE, "PRESET %03d", preset + 1);
    return 1;
  }
  snprintf(titles[0], LINE_SIZE, "PRESET %03d %s", preset + 1, name);
  snprintf(titles[1], LINE_SIZE, "%03d %s", preset + 1, name);
  snprintf(titles[2], LINE_SIZE, "PRESET %03d", preset + 1);
  for (uint8_t i = 0; i < TITLES; i++) {
    upper(titles[i]);
  }
  return 3;
}

static uint8_t valueTitles(uint16_t index, Titles titles) {
  const afp::Param &param = afp::kParams[index];
  const afp::Block &block = afp::kBlocks[param.block];
  snprintf(titles[0], LINE_SIZE, "%s %s", block.shortName, param.shortName);
  snprintf(titles[1], LINE_SIZE, "%s %s", block.lcd, param.shortName);
  snprintf(titles[2], LINE_SIZE, "%s %s", block.lcd, param.lcd);
  for (uint8_t i = 0; i < TITLES; i++) {
    upper(titles[i]);
  }
  return TITLES;
}

// The titles as learn's status (learnedSoFar), or after `start` as what
// learn did.
static void composeLine(char *out, const Titles titles, uint8_t count,
                        const char *start, bool learnedSoFar) {
  const char *pointers[TITLES];
  for (uint8_t i = 0; i < count; i++) {
    pointers[i] = titles[i];
  }
  if (learnedSoFar) {
    learnedLine(out, pointers, count);
  } else {
    fitTitle(out, start, pointers, count);
  }
}

void namLearnStart() {
  learning = true;
  learnStarted = millis();
  learned = LEARNED_NOTHING;
  noticeShown = false;
  // Every value is read now, so that what it was before a change is known.
  wantAll = true;
  memset(stale, 0xff, sizeof(stale));
  scanNeeded = true;
  dirty |= DRAW_HEADER;
}

void namLearnStop() {
  if (!learning) {
    return;
  }
  learning = false;
  learned = LEARNED_NOTHING;
  wantAll = false;
  memset(stale, 0, sizeof(stale));
  dirty |= DRAW_HEADER;
}

bool namLearning() { return learning; }

const char *namLearnStatus() {
  static char status[LINE_SIZE];
  Titles titles;
  if (!learning) {
    return "";
  }
  switch (learned) {
  case LEARNED_BLOCK:
    composeLine(status, titles,
                blockTitles(afp::kParams[learnedIndex].block, titles), "",
                true);
    break;
  case LEARNED_PRESET:
    composeLine(status, titles, presetTitles(learnedIndex, titles), "", true);
    break;
  case LEARNED_VALUE:
    composeLine(status, titles, valueTitles(learnedIndex, titles), "", true);
    break;
  default:
    strlcpy(status, "CHANGE A VALUE OR PRESET", sizeof(status));
    break;
  }
  return status;
}

// Not learning: the pedal's preset, "012 CLEAN TONE".
const char *namLearnLine() {
  static char text[LINE_SIZE];
  if (learning) {
    return namLearnStatus();
  }
  if (noticeShown) {
    return notice;
  }
  if (!linkReady()) {
    return "NO NAMPLIFIRE";
  }
  int16_t preset = namPreset();
  char name[NAME_LEN + 1];
  if (preset < 0) {
    return "";
  }
  if (namPresetName(preset, name) && name[0]) {
    snprintf(text, sizeof(text), "%03d %s", preset + 1, name);
    cutToLine(text);
  } else {
    snprintf(text, sizeof(text), "%03d", preset + 1);
  }
  return text;
}

// The same parameter changed again (a knob turned): it keeps what it was
// before the first change.
static void learnValue(uint16_t index, int16_t value) {
  bool again = (learned == LEARNED_BLOCK || learned == LEARNED_VALUE) &&
               learnedIndex == index;
  if (!again) {
    learnedIndex = index;
    beforeKnown = bitOf(known, index);
    before = values[index];
    learned = namBlockOf(index) >= 0 ? LEARNED_BLOCK : LEARNED_VALUE;
  }
  after = value;
  dirty |= DRAW_HEADER;
}

static void learnPreset(uint8_t preset) {
  learned = LEARNED_PRESET;
  learnedIndex = preset;
  dirty |= DRAW_HEADER;
}

// A preset nobody uses: no messages, no link, not On/Off, no view slot to
// it, and no name, or the one a factory reset gives it ("P3").
static bool isEmptyPreset(uint8_t index) {
  if (isPresetLinked(index) || isOnOffPreset(index)) {
    return false;
  }
  for (uint8_t view = 0; view < VIEW_COUNT; view++) {
    for (uint8_t slot = 0; slot < VIEW_SLOTS; slot++) {
      Link link = viewSlot(view, slot);
      if (link.type == LINK_PRESET && link.target == index) {
        return false;
      }
    }
  }
  ControllerPreset preset;
  readPreset(index, &preset);
  for (const Message &message : preset.messages) {
    if (message.type != NONE_TYPE) {
      return false;
    }
  }
  if (preset.toggleName[0]) {
    return false;
  }
  char factory[sizeof(PresetName)];
  snprintf(factory, sizeof(factory), "P%d", index % PRESETS_PER_BANK);
  return !preset.presetName[0] ||
         !strncmp(preset.presetName, factory, sizeof(PresetName));
}

// The highest-numbered empty preset gets one Press message that toggles the
// learned value between before and after (sets it, when before is not
// known), and a name from the parameter: "DELA WET". -1: there is none.
static int16_t writeLearnedPreset() {
  int16_t index = PRESET_COUNT - 1;
  while (index >= 0 && !isEmptyPreset(index)) {
    index--;
  }
  if (index < 0) {
    return -1;
  }
  const afp::Param &param = afp::kParams[learnedIndex];
  ControllerPreset preset;
  snprintf(preset.presetName, sizeof(preset.presetName), "%s %s",
           afp::kBlocks[param.block].lcd, param.shortName);
  upper(preset.presetName);
  Message &message = preset.messages[0];
  message.action = PRESS;
  if (beforeKnown && before != after) {
    namClearMessage(message, NAM_PARAM_TOGGLE);
    namSetValueA(message, before);
    namSetValueB(message, after);
  } else {
    namClearMessage(message, NAM_PARAM_SET);
    namSetValueA(message, after);
  }
  namSetParamId(message, param.id16);
  writeControllerPreset(index, &preset);
  if (index / PRESETS_PER_BANK == currentBank.index) {
    currentBank.presets[index % PRESETS_PER_BANK] = preset;
  }
  onPresetWritten(index);
  return index;
}

bool namLearnPress(uint8_t slot) {
  if (!learning) {
    return false;
  }
  if (learned == LEARNED_NOTHING || slot >= VIEW_SLOTS) {
    return true;
  }
  Link link;
  Titles titles;
  uint8_t count;
  switch (learned) {
  case LEARNED_BLOCK:
    link.type = LINK_NAM_BLOCK;
    link.target = afp::kParams[learnedIndex].block;
    namBlockLabel(link.target, titles[0], LINE_SIZE);
    count = 1;
    break;
  case LEARNED_PRESET:
    link.type = LINK_NAM_PRESET;
    link.target = learnedIndex;
    count = presetTitles(learnedIndex, titles);
    break;
  default: {
    int16_t index = writeLearnedPreset();
    if (index < 0) {
      namLearnStop();
      showNotice("NO EMPTY PRESET: NOT SET");
      return true;
    }
    link.type = LINK_PRESET;
    link.target = index;
    // "B15 H DELA WET", "DELA WET": the preset, as its tile names it.
    char label[PRESET_LABEL_SIZE];
    PresetName name = {};
    presetLabel(index, label);
    readControllerPresetName(index, name);
    snprintf(titles[0], LINE_SIZE, "%s %s", label, name);
    strlcpy(titles[1], name, LINE_SIZE);
    count = 2;
    break;
  }
  }
  setViewSlot(NAM_VIEW, slot, link);
  namLearnStop();
  char start[8];
  char text[LINE_SIZE];
  snprintf(start, sizeof(start), "SW %d: ", slot + 1);
  composeLine(text, titles, count, start, false);
  showNotice(text);
  dirty |= DRAW_TILES;
  return true;
}

void namNoteChange(uint16_t index, int16_t value) {
  if (index >= PARAMS) {
    return;
  }
  if (learning) {
    learnValue(index, value);
  }
  storeValue(index, value, true);
}

// As a preset the POLL shows changed (namTick): not learned.
void namPresetLoaded(uint8_t preset) {
  if (preset >= PRESETS) {
    return;
  }
  trackedPreset = preset;
  presetChanged();
}

// ---- the link ---------------------------------------------------------------

void namOnEvent(uint8_t kind, uint16_t index, int16_t value) {
  if (kind == afp::EV_PARAM && index < PARAMS) {
    if (learning) {
      learnValue(index, value);
    }
    storeValue(index, value, true);
  } else if (kind == afp::EV_PRESET && value >= 0 && value < PRESETS) {
    if (learning) {
      learnPreset(value);
    }
    trackedPreset = value;
    presetChanged();
  }
}

void namOnLinkState() {
  memset(known, 0, sizeof(known));
  memset(asked, 0, sizeof(asked));
  memset(needed, 0, sizeof(needed));
  memset(nameKnown, 0, sizeof(nameKnown));
  memset(nameFresh, 0, sizeof(nameFresh));
  memset(nameWanted, 0, sizeof(nameWanted));
  memset(nameAsked, 0, sizeof(nameAsked));
  memset(held, 0, sizeof(held));
  if (learning) {
    memset(stale, 0xff, sizeof(stale));
  }
  pendingCount = 0;
  reads = 0;
  retrying = false;
  scanNeeded = true;
  trackedPreset = -1;
  polledPreset = -1;
  loadingPreset = -1;
  dirty |= DRAW_TILES | DRAW_HEADER;
  looperOnLinkState();
}

// The view shows while the footswitches are in it and its page is there.
void namTick(uint32_t now) {
  bool shown =
      nextionPage == PERF_USER_PAGE && pedalState.footswitchMode == NAM_MODE;
  if (shown) {
    namViewShown();
  } else {
    namViewHidden();
  }
  // The NAMplifire pages set the poll back when they close, after this.
  const NamLink *link = namLink();
  if (shown && link) {
    link->follow(true);
  }
  if (linkReady()) {
    int16_t preset = link->preset();
    if (preset != polledPreset) {
      polledPreset = preset;
      if (preset >= 0 && preset != trackedPreset) {
        trackedPreset = preset;
        presetChanged();
      }
    }
    readWanted(now);
  }
  if (learning && learned == LEARNED_NOTHING &&
      now - learnStarted >= LEARN_MS) {
    namLearnStop();
  }
  if (noticeShown && now - noticeAt >= NOTICE_MS) {
    noticeShown = false;
    dirty |= DRAW_HEADER;
  }
  if (dirty && now - drawnAt >= DRAW_MS) {
    uint8_t todo = dirty;
    dirty = 0;
    drawnAt = now;
    if (todo & DRAW_TILES) {
      updatePerfUser();
      looperSlotsChanged();
    }
    if (todo & DRAW_HEADER) {
      updateNamHeader();
    }
  }
}
