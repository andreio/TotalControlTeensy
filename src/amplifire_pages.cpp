// The AmpliFIRE's pages: see amplifire_pages.h. What the display holds and
// what it reports is in display/FIRMWARE-INTERFACE.md, pages 21-23.
#ifdef AMPLIFIRE_LINK

#include "amplifire_pages.h"
#include "amplifire_link.h"
#include "confirm.h"
#include "links.h"
#include "nam_actions.h"
#include "nextion_fonts.h"
#include "nextion_main.h"
#include "tile_text.h"
#include "ui.h"
#include <math.h>
#include <string.h>

// The keyboard's report as it came (nextion_main.cpp): 23, page, field, the
// text, without the three NTs.
extern uint8_t nextionBuffer[24];
extern uint8_t nextionBufferLength;

namespace {

const uint8_t SLOTS = 16;  // the chain's slots on amp: bk%d, bc%d
const uint8_t ROWS = 5;    // ampParam's rows: n%d, v%d
const uint8_t ITEMS = 8;   // ampList's items: i%d
const uint8_t PART = 3;    // a tile with its text off centre: A, text, H
const uint8_t LABEL = 8;   // a chain tile's characters
const uint8_t NAME_LEN = afp::kNameLen;
const uint8_t TEXT = 24;   // the longest text sent here, unescaped
const uint16_t RANGE = 160; // values of one block and its parts
const uint8_t GETN_MAX = 29;
const uint8_t LIST_MAX = 4; // LIST, BIG_LIST: slots a request
const uint16_t POLL_SHOWN_MS = 100;
const uint16_t POLL_HIDDEN_MS = 250;
const uint16_t TRAVEL = 1000; // ampParam's row sliders: 0-1000 along a value's travel
const uint8_t TABS = 5;       // ampParam's tabs t0-t4: COMMON and up to four modes
const uint8_t TAB_LABEL = 10; // a tab's characters
const uint16_t NO_ROW = 0xffff;
// A tab's label in dinc24, the tab's design font, while it fits about 66 px
// of the chip; a longer one (MICROPITCH) in din13.
const uint8_t TAB_FONT = 8;
const uint8_t TAB_FONT_SMALL = 7;
const uint16_t TAB_FONT_WIDTH = 66;

enum Screen : uint8_t { SCREEN_NONE, SCREEN_AMP, SCREEN_PARAM, SCREEN_LIST };
enum Dirty : uint8_t {
  DRAW_AMP = 1,     // amp: header, what shows, the preset, the chain
  DRAW_ON = 2,      // amp: which blocks are on
  DRAW_PARAM = 4,   // ampParam: everything
  DRAW_VALUES = 8,  // ampParam: the values only
  DRAW_LIST = 16,   // ampList
};
enum ListMode : uint8_t { LIST_LOAD, LIST_STORE, LIST_ENUM, LIST_CAB, LIST_NAM, LIST_PRESET, LIST_FUNCTION };
enum SlotKind : int8_t { NOT_A_SLOT = -1, SLOT_CAB = 0, SLOT_NAM = 1 };

bool started = false;
Screen screen = SCREEN_NONE;
// Picking for another page (amplifire_pages.h): what is picked, where it goes
// and the page to go back to.
enum PickMode : uint8_t { PICK_NONE, PICK_PRESET, PICK_BLOCK, PICK_PARAM, PICK_FUNCTION, PICK_VALUE, PICK_STEP };
PickMode pickMode = PICK_NONE;
uint8_t pickReturn = MESSAGE_PAGE;
void (*pickDone)() = nullptr;
uint8_t *pickByte = nullptr;   // a preset, a block, a function
uint16_t *pickIndex = nullptr; // a parameter
int16_t *pickValue = nullptr;  // a value, or a step
uint16_t pickParam = 0;        // the parameter of that value
char pickCaption[15] = "";
uint8_t dirty = 0;
bool backToAmp = false; // the link went down under ampParam or ampList
// Every refresh starts a new generation: replies to an older one are late.
uint16_t generation = 0;

// ---- the chain ---------------------------------------------------------
uint8_t chain[afp::kBlockCount]; // the blocks that are no part of another
uint8_t chainCount = 0;
bool chainSwitched = false; // only the blocks with an on switch
uint8_t chainPage = 0;
int16_t onParam[afp::kBlockCount]; // its "on" switch, -1 for none
int8_t blockOn[afp::kBlockCount];  // -1 unknown
char presetName[NAME_LEN + 1] = "";

// ---- one block's parameters ----------------------------------------------
uint8_t paramBlock = 0;
// The block's parameters and its parts', ascending, and their values. A part
// can lie far behind its block (the Amp's settings are a global part).
uint16_t members[RANGE];
uint16_t memberCount = 0;
int16_t values[RANGE];
bool valuesKnown = false;
uint16_t rows[RANGE];
bool rowIsPart[RANGE];
// rowSel is NO_ROW while a value is picked whose row is on another tab.
uint16_t rowCount = 0, rowSel = 0, rowTop = 0;
// The row sliders s0-s4: whether each shows (-1 not said since the page
// loaded), its val as last written (-1: to be written, as after the finger
// moved it or another parameter came into its row), whether it has its lit
// look (as the page loads it hasn't), and where its last press or move left
// it.
int8_t rowSliderShown[ROWS];
int16_t rowSliderAt[ROWS];
int8_t rowSliderLit[ROWS];
uint16_t rowSliderPlace[ROWS];

// A block whose parameters split by one mode (findTabs) shows them by tabs:
// COMMON, then one per value of the mode. tabMode is that enumeration (-1:
// no tabs), tabShown the tab that shows (0 COMMON, v + 1 the mode's value
// v), tabBlock and tabModeAt the block and the mode in use it was chosen
// for: a block opened again keeps it while the mode is the same.
int16_t tabMode = -1;
uint8_t tabCount = 0;
uint8_t tabShown = 0;
int16_t tabBlock = -1;
int16_t tabModeAt = -1;
// How the tab is chosen once the values are known: the page opens, comes
// back (from ampList: the tab stays), or follows the mode.
enum TabStart : uint8_t { TAB_OPEN, TAB_KEEP, TAB_FOLLOW };
TabStart tabStart = TAB_OPEN;
// The header as drawn since the page loaded: the tabs (1) or topF0 and
// topF1 (0), -1 not said; what the tabs showed (block, tab, mode in use);
// the font of each.
int8_t tabsDrawn = -1;
int32_t tabsDrawnFor = -1;
uint8_t tabFont[TABS];

// One SET at a time; a newer one waits and the older wanted value goes.
bool setBusy = false, setWaiting = false;
uint16_t busyIndex = 0, waitingIndex = 0;
int16_t waitingValue = 0;

// The name of the cabinet or model a value of cab.ir / nam.model stands for.
int8_t slotKind = NOT_A_SLOT;
int16_t slotNumber = -1;
bool slotAsked = false;
char slotName[NAME_LEN + 1] = "";

// ---- the list ------------------------------------------------------------
ListMode listMode = LIST_LOAD;
uint8_t listFrom = AMP_PAGE;
uint16_t listParam = 0;
uint16_t listCount = 0;
uint16_t listFirst = 0;
int16_t listChosen = -1;
char itemName[ITEMS][NAME_LEN + 1];
uint8_t itemState[ITEMS];
bool itemsKnown = false;
bool namesKnown = false; // without the pedal a list of slots shows numbers only
uint8_t storeTarget = 0;

// ---- small helpers --------------------------------------------------------
void *tagged(uint8_t n) { return (void *)(uintptr_t)((uint32_t)generation << 8 | n); }

bool current(void *ctx, uint8_t &n) {
  const uint32_t v = (uint32_t)(uintptr_t)ctx;
  n = v & 0xff;
  return (v >> 8) == generation;
}

uint16_t word(const uint8_t *p) { return p[0] | p[1] << 8; }

void upper(char *text) {
  for (; *text; text++) {
    if (*text >= 'a' && *text <= 'z') {
      *text -= 'a' - 'A';
    }
  }
}

// A name of the pedal's: 12 characters, padded with spaces.
void copyName(char *out, const uint8_t *in) {
  memcpy(out, in, NAME_LEN);
  out[NAME_LEN] = '\0';
  for (int i = NAME_LEN - 1; i >= 0 && (out[i] == ' ' || !out[i]); i--) {
    out[i] = '\0';
  }
}

void sendText(const char *name, const char *text) {
  char escaped[2 * TEXT + 1];
  escapeText(text, TEXT, escaped);
  NEXTION_PRINT("%s.txt=\"%s\"", name, escaped);
}

void sendTextN(const char *pattern, uint8_t n, const char *text) {
  char name[12];
  snprintf(name, sizeof(name), pattern, n);
  sendText(name, text);
}

void visible(const char *pattern, uint8_t n, bool shown) {
  char name[12];
  snprintf(name, sizeof(name), pattern, n);
  NEXTION_PRINT("vis %s,%d", name, shown ? 1 : 0);
}

void picture(const char *pattern, uint8_t n, uint8_t pic) {
  char name[12];
  snprintf(name, sizeof(name), pattern, n);
  NEXTION_PRINT("%s.picc=%d", name, pic);
}

bool endsWith(const char *text, const char *end) {
  const size_t a = strlen(text), b = strlen(end);
  return a >= b && !strcmp(text + a - b, end);
}

// A block on a chain tile: its name when it fits, else its id ("Noise
// gate" is GATE, "Amp (NAM)" NAM).
void blockLabel(uint8_t block, char *out) {
  const afp::Block &b = afp::kBlocks[block];
  strlcpy(out, strlen(b.name) <= LABEL ? b.name : b.id, LABEL + 1);
  upper(out);
}

SlotKind slotKindOf(uint16_t index) {
  if (!strcmp(afp::kParams[index].id, "cab.ir")) {
    return SLOT_CAB;
  }
  if (!strcmp(afp::kParams[index].id, "nam.model")) {
    return SLOT_NAM;
  }
  return NOT_A_SLOT;
}

// raw x step in the parameter's unit, with its digits: "-24.5 dB".
void formatNumber(const afp::Param &p, int16_t raw, char *out, size_t size) {
  const uint8_t digits = p.decimals < 4 ? p.decimals : 4;
  long scale = 1;
  for (uint8_t i = 0; i < digits; i++) {
    scale *= 10;
  }
  const float exact = raw * p.step * scale;
  const long scaled = (long)(exact < 0 ? exact - 0.5f : exact + 0.5f);
  const unsigned long magnitude = scaled < 0 ? -scaled : scaled;
  char number[24];
  if (digits) {
    snprintf(number, sizeof(number), "%s%lu.%0*lu", scaled < 0 ? "-" : "",
             magnitude / scale, (int)digits, magnitude % scale);
  } else {
    snprintf(number, sizeof(number), "%ld", scaled);
  }
  snprintf(out, size, p.unit[0] ? "%s %s" : "%s", number, p.unit);
}

void requestSlotName(SlotKind kind, int16_t slot);

// `brief`: an enumeration's short name, where the table has one (a row's
// value holds 10 characters; valT the whole name).
void formatValue(uint16_t index, int16_t raw, char *out, size_t size, bool brief = false) {
  const afp::Param &p = afp::kParams[index];
  const SlotKind kind = slotKindOf(index);
  if (kind != NOT_A_SLOT) {
    if (slotKind == kind && slotNumber == raw && slotName[0]) {
      snprintf(out, size, "%02d %s", raw, slotName);
    } else {
      snprintf(out, size, "SLOT %02d", raw);
      requestSlotName(kind, raw);
    }
    return;
  }
  switch (p.type) {
  case afp::Type::Switch:
    strlcpy(out, raw ? "ON" : "OFF", size);
    return;
  case afp::Type::Enum:
    if (raw >= 0 && raw < p.nvalues) {
      strlcpy(out, brief && p.valuesShort ? p.valuesShort[raw] : p.values[raw], size);
    } else {
      snprintf(out, size, "%d", raw);
    }
    return;
  case afp::Type::Ref: {
    const int target = raw < 0 ? -1 : afp::findParam((uint16_t)raw);
    strlcpy(out, target < 0 ? "NONE" : afp::kParams[target].id, size);
    upper(out);
    return;
  }
  case afp::Type::Value:
    formatNumber(p, raw, out, size);
    return;
  }
}

// A step of the parameter, with its sign: "+1.5 dB", "-2".
void formatStep(uint16_t index, int16_t step, char *out, size_t size) {
  const afp::Param &p = afp::kParams[index];
  if (p.type != afp::Type::Value) {
    snprintf(out, size, "%+d", step);
    return;
  }
  char number[TEXT];
  formatNumber(p, step, number, sizeof(number));
  snprintf(out, size, "%s%s", step > 0 ? "+" : "", number);
}

// Where parameter `index` is among the block's members (ascending), -1:
// none.
int16_t memberOf(uint16_t index) {
  uint16_t lo = 0, hi = memberCount;
  while (lo < hi) {
    const uint16_t mid = (lo + hi) / 2;
    if (members[mid] < index) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  return lo < memberCount && members[lo] == index ? (int16_t)lo : -1;
}

int16_t valueOf(uint16_t index) {
  const int16_t at = memberOf(index);
  return at >= 0 ? values[at] : 0;
}

bool picking() { return pickMode != PICK_NONE; }
// Picking a value or a step: ampParam edits that one parameter.
bool pickingValue() { return pickMode == PICK_VALUE || pickMode == PICK_STEP; }

void clearPick() {
  pickMode = PICK_NONE;
  pickCaption[0] = '\0';
}

// The pick is over: with a choice, the page it is for hears of it first.
void endPick(bool picked) {
  const uint8_t back = pickReturn;
  void (*done)() = pickDone;
  clearPick();
  if (picked) {
    done();
  }
  showPage(back);
}

// ---- the chain -----------------------------------------------------------
// `switched`: only the blocks that can be switched on and off.
void buildChain(bool switched) {
  chainCount = 0;
  chainSwitched = switched;
  for (uint8_t b = 0; b < afp::kBlockCount; b++) {
    const afp::Block &block = afp::kBlocks[b];
    onParam[b] = -1;
    blockOn[b] = -1;
    for (uint16_t i = block.first; i < block.first + block.count; i++) {
      if (afp::kParams[i].type == afp::Type::Switch &&
          endsWith(afp::kParams[i].id, ".on")) {
        onParam[b] = i;
        break;
      }
    }
    if (block.of == b && (!switched || onParam[b] >= 0)) {
      chain[chainCount++] = b;
    }
  }
}

// Sixteen slots; with more blocks than that, the last slot is MORE.
uint8_t perPage() { return chainCount <= SLOTS ? SLOTS : SLOTS - 1; }
uint8_t chainPages() { return (chainCount + perPage() - 1) / perPage(); }
bool isMore(uint8_t slot) { return chainPages() > 1 && slot == SLOTS - 1; }
// The block in a slot of the page that shows, or -1.
int16_t slotBlock(uint8_t slot) {
  if (isMore(slot)) {
    return -1;
  }
  const uint16_t at = chainPage * perPage() + slot;
  return at < chainCount ? chain[at] : -1;
}

void fetchOn(uint8_t from);

void onOn(void *ctx, const amp::Reply &reply) {
  uint8_t at;
  if (!current(ctx, at)) {
    return;
  }
  if (reply.result == 0 && reply.len >= 2) {
    blockOn[chain[at]] = word(reply.data) ? 1 : 0;
    dirty |= DRAW_ON;
  }
  fetchOn(at + 1);
}

// Each block's on switch, one after the other.
void fetchOn(uint8_t from) {
  if (!amplifireSchemaMatches()) {
    return;
  }
  for (uint8_t at = from; at < chainCount; at++) {
    if (onParam[chain[at]] >= 0) {
      amplifireGet(onParam[chain[at]], onOn, tagged(at));
      return;
    }
  }
}

void onName(void *ctx, const amp::Reply &reply) {
  uint8_t unused;
  if (!current(ctx, unused)) {
    return;
  }
  if (reply.result == 0 && reply.len >= NAME_LEN) {
    copyName(presetName, reply.data);
    dirty |= DRAW_AMP;
  }
  fetchOn(0);
}

void refreshAmp() {
  generation++;
  presetName[0] = '\0';
  for (uint8_t b = 0; b < afp::kBlockCount; b++) {
    blockOn[b] = -1;
  }
  dirty |= DRAW_AMP | DRAW_ON;
  // A pick shows the blocks only: nothing is asked.
  if (amplifireConnected() && !picking()) {
    amplifireRequest(afp::OP_NAME_GET, nullptr, 0, onName, tagged(0));
  }
}

// ---- SET, one at a time -----------------------------------------------------
void onSet(void *, const amp::Reply &reply);

// Learn (nam_actions.h) hears of every value set here.
void sendSet(uint16_t index, int16_t value) {
  namNoteChange(index, value);
  if (setBusy) {
    setWaiting = true;
    waitingIndex = index;
    waitingValue = value;
    return;
  }
  setBusy = amplifireSet(index, value, onSet, nullptr);
  busyIndex = index;
}

void storeValue(uint16_t index, int16_t value) {
  const int16_t at = memberOf(index);
  if (at >= 0) {
    values[at] = value;
  }
  for (uint8_t b = 0; b < afp::kBlockCount; b++) {
    if (onParam[b] == index) {
      blockOn[b] = value ? 1 : 0;
    }
  }
}

// SET answers with the value the parameter has now (held to its range):
// shown, unless a newer value waits to be sent. A drag on a row's slider
// sends a value with each move: the reply to an older one, in flight while a
// newer one waits, would put the older value back into the row (and the
// slider after the release) while the newer one is on its way.
void onSet(void *, const amp::Reply &reply) {
  setBusy = false;
  if (setWaiting) {
    setWaiting = false;
    sendSet(waitingIndex, waitingValue);
    return;
  }
  if (reply.result == 0 && reply.len >= 2) {
    storeValue(busyIndex, (int16_t)word(reply.data));
    dirty |= screen == SCREEN_AMP ? DRAW_ON : DRAW_VALUES;
  }
}

// ---- one block's parameters ------------------------------------------------
// Rows hang on this parameter: a part's `when` names it, a member's own,
// or a member's second condition (afp::kAlsoWhen).
bool isWhenParam(uint16_t index) {
  for (uint8_t c = 0; c < afp::kBlockCount; c++) {
    if (afp::kBlocks[c].of == paramBlock && afp::kBlocks[c].whenParam == index) {
      return true;
    }
  }
  for (uint16_t k = 0; k < memberCount; k++) {
    if (afp::kParams[members[k]].whenParam == index) {
      return true;
    }
  }
  for (const afp::AlsoWhen *also = afp::kAlsoWhen; also->param != 0xffff; also++) {
    if (also->whenParam == index && memberOf(also->param) >= 0) {
      return true;
    }
  }
  return false;
}

bool applies(uint16_t index, uint8_t depth);

// Parameter `on` has one of the values of `mask`, and is shown itself.
bool holds(int16_t on, uint32_t mask, uint8_t depth) {
  const int16_t value = valueOf(on);
  // A `when` that came round again is taken as it is.
  return value >= 0 && value <= 31 && (mask >> value & 1) && (depth >= 8 || applies(on, depth + 1));
}

// A member does something at the values the block has now: its part's
// `when` holds, its own (one of several values) and its second condition
// if it has one (afp::kAlsoWhen), and the parameter each names is shown
// too, so that one hanging on a hidden one is hidden (the delay's Tempo
// hangs on Sync, which a mode hides). As the web editor's marks.live: the
// table has its conditions, also the two it adds to the schema's (the tri
// chorus's own parameters do nothing in Rotary, the Mod's Cell speed
// nothing outside Tremolo).
bool applies(uint16_t index, uint8_t depth = 0) {
  const afp::Param &p = afp::kParams[index];
  const afp::Block &part = afp::kBlocks[p.block];
  if (p.block != paramBlock && part.whenParam >= 0 &&
      (valueOf(part.whenParam) != part.whenValue || (depth < 8 && !applies(part.whenParam, depth + 1)))) {
    return false;
  }
  if (p.whenParam >= 0 && !holds(p.whenParam, p.whenValues, depth)) {
    return false;
  }
  for (const afp::AlsoWhen *also = afp::kAlsoWhen; also->param != 0xffff; also++) {
    if (also->param == index && !holds(also->whenParam, also->whenValues, depth)) {
      return false;
    }
  }
  return true;
}

// Without the pedal's values a pick can't tell which parts apply.
bool valuesOffline() { return !amplifireSchemaMatches(); }

// ---- the tabs ----------------------------------------------------------------
// A `when` of one value only: one bit of the mask.
bool singleValue(uint32_t mask) { return mask && !(mask & (mask - 1)); }

// A block shows its parameters by tabs when everything of it that depends
// on something depends on one enumeration of the block, each on a single
// value of it, and that enumeration has 2-4 values: COMMON and a tab per
// value (the Amp's engine, the wah's mode). The table says so, not a name:
// a part's `when` (Block::whenParam) and a parameter's own (Param::whenParam).
void findTabs() {
  tabMode = -1;
  tabCount = 0;
  int16_t mode = -1;
  for (uint16_t k = 0; k < memberCount; k++) {
    const afp::Param &p = afp::kParams[members[k]];
    const afp::Block &part = afp::kBlocks[p.block];
    const bool partDepends = p.block != paramBlock && part.whenParam >= 0;
    if (partDepends && (part.whenValue < 0 || part.whenValue > 31)) {
      return;
    }
    for (uint8_t which = 0; which < 2; which++) {
      const int16_t on = which ? (partDepends ? part.whenParam : -1) : p.whenParam;
      const uint32_t mask = which ? 1u << (partDepends ? part.whenValue : 0) : p.whenValues;
      if (on < 0) {
        continue;
      }
      if ((mode >= 0 && on != mode) || !singleValue(mask)) {
        return;
      }
      mode = on;
    }
    // A second condition is a dependence of its own: it splits the block
    // the same way, or the block has no tabs.
    for (const afp::AlsoWhen *also = afp::kAlsoWhen; also->param != 0xffff; also++) {
      if (also->param == members[k]) {
        if ((mode >= 0 && also->whenParam != mode) || !singleValue(also->whenValues)) {
          return;
        }
        mode = also->whenParam;
      }
    }
  }
  if (mode < 0) {
    return;
  }
  const afp::Param &m = afp::kParams[mode];
  if (m.type != afp::Type::Enum || m.block != paramBlock || m.nvalues < 2 || m.nvalues > TABS - 1) {
    return;
  }
  tabMode = mode;
  tabCount = m.nvalues + 1;
}

// The value of the mode a member belongs to, -1: none (COMMON).
int16_t modeValueOf(uint16_t index) {
  const afp::Param &p = afp::kParams[index];
  if (p.whenParam == tabMode && p.whenValues) {
    return (int16_t)__builtin_ctz(p.whenValues);
  }
  const afp::Block &part = afp::kBlocks[p.block];
  if (p.block != paramBlock && part.whenParam == tabMode) {
    return part.whenValue;
  }
  return -1;
}

// The mode in use, -1 when it is none of the tabs.
int16_t modeInUse() {
  const int16_t mode = valueOf(tabMode);
  return mode >= 0 && mode < tabCount - 1 ? mode : -1;
}

// The tab once the block's values are known. The page opens on the mode in
// use, or on the tab it had when it is the same block with the same mode;
// it comes back from ampList to the tab it was opened from. Picking a value,
// it opens on that parameter's tab. A mode's tab follows the mode when it
// changes elsewhere, but not while picking: a tab only shows then. Another
// tab starts at its first row.
void settleTab() {
  const TabStart start = tabStart;
  tabStart = TAB_FOLLOW;
  // A block without tabs leaves the last tabbed block's tab as it was.
  if (tabMode < 0) {
    return;
  }
  const int16_t mode = modeInUse();
  const uint8_t inUse = mode >= 0 ? mode + 1 : 0;
  uint8_t tab = tabShown;
  if (tabBlock != paramBlock || (start == TAB_OPEN && !pickingValue() && tabModeAt != mode)) {
    tab = inUse;
  }
  if (pickingValue() && (start == TAB_OPEN || tabBlock != paramBlock)) {
    tab = pickParam == tabMode || modeValueOf(pickParam) < 0 ? 0 : modeValueOf(pickParam) + 1;
  } else if (start == TAB_FOLLOW && !picking() && tab > 0 && tab != inUse && inUse > 0) {
    tab = inUse;
  }
  if (tab >= tabCount) {
    tab = 0;
  }
  if (tab != tabShown || tabBlock != paramBlock) {
    rowSel = 0;
    rowTop = 0;
  }
  tabShown = tab;
  tabBlock = paramBlock;
  tabModeAt = mode;
}

// ---- the rows ------------------------------------------------------------------
// The block's parameters, then its parts', those that apply at the values
// it has now (applies): a drive model's own while that model is chosen, the
// delay's Tempo while it is synced. A pick shows them all: a message may set
// a parameter of a mode that isn't the one in use, and a value being picked
// may be one that doesn't apply now. With tabs, the tab says: COMMON what
// depends on nothing, a mode's tab what belongs to that value. The mode
// itself is the tabs, but a pick finds it on COMMON (a message can set the
// engine).
void buildRows() {
  const bool all = picking();
  rowCount = 0;
  for (uint16_t k = 0; k < memberCount && rowCount < RANGE; k++) {
    const uint16_t i = members[k];
    const uint8_t c = afp::kParams[i].block;
    bool shown;
    if (tabMode >= 0) {
      shown = tabShown ? modeValueOf(i) == tabShown - 1 : modeValueOf(i) < 0 && (i != (uint16_t)tabMode || picking());
    } else {
      shown = all || applies(i);
    }
    if (shown) {
      rowIsPart[rowCount] = c != paramBlock && tabMode < 0;
      rows[rowCount++] = i;
    }
  }
  if (rowSel >= rowCount) {
    rowSel = rowCount ? rowCount - 1 : 0;
  }
  if (pickingValue()) {
    rowSel = NO_ROW;
    for (uint16_t r = 0; r < rowCount; r++) {
      if (rows[r] == pickParam) {
        rowSel = r;
      }
    }
  }
  if (rowSel != NO_ROW) {
    rowTop = rowSel - rowSel % ROWS;
  } else if (rowTop >= rowCount) {
    rowTop = 0;
  }
}

// The row of parameter `index` selected, and its page shown, if it is
// among the rows (not while picking a value: that one's row is selected).
void reselect(int16_t index) {
  for (uint16_t r = 0; index >= 0 && !pickingValue() && r < rowCount; r++) {
    if (rows[r] == (uint16_t)index) {
      rowSel = r;
      rowTop = rowSel - rowSel % ROWS;
      return;
    }
  }
}

// The rows again, a value they hang on having changed (here, on the pedal,
// by a footswitch): the selected parameter stays selected while it shows,
// else the row in its place is.
void rebuildRows() {
  const int16_t selected = rowSel < rowCount ? (int16_t)rows[rowSel] : -1;
  buildRows();
  reselect(selected);
  dirty |= DRAW_PARAM;
}

// The parameter to select again once the values are read anew: the one
// ampList was opened for, the selected one when a load reads them all.
int16_t selectAfterFetch = -1;

// The parameter valT shows and - + step: the selected row's, or the one
// picked (its row may be on another tab). -1: none.
int16_t selectedParam() {
  if (!valuesKnown) {
    return -1;
  }
  if (pickingValue()) {
    return memberOf(pickParam) >= 0 ? (int16_t)pickParam : -1;
  }
  return rowSel < rowCount ? (int16_t)rows[rowSel] : -1;
}

void fetchValues(uint16_t from);

// The members from `from` on that follow one another, GETN_MAX at most: one
// GETN.
uint8_t runFrom(uint16_t from) {
  uint8_t n = 1;
  while (from + n < memberCount && n < GETN_MAX && members[from + n] == members[from] + n) {
    n++;
  }
  return n;
}

void onValues(void *ctx, const amp::Reply &reply) {
  uint8_t from;
  if (!current(ctx, from) || reply.result != 0) {
    return;
  }
  const uint8_t n = runFrom(from);
  for (uint8_t k = 0; k < n && 2 * k + 1 < reply.len; k++) {
    values[from + k] = (int16_t)word(reply.data + 2 * k);
  }
  fetchValues(from + n);
}

// A value being picked shows as it is in the message, until it is changed.
void valuesFetched() {
  const int16_t at = memberOf(pickParam);
  if (pickMode == PICK_VALUE && at >= 0) {
    values[at] = *pickValue;
  }
}

// The members, a GETN for each run of them (29 values at most). A pick
// without the pedal starts from the parameters' defaults.
void fetchValues(uint16_t from) {
  if (from == 0 && valuesOffline()) {
    for (uint16_t k = 0; k < memberCount; k++) {
      values[k] = afp::kParams[members[k]].def;
    }
    from = memberCount;
  }
  if (from >= memberCount) {
    valuesFetched();
    valuesKnown = true;
    settleTab();
    buildRows();
    reselect(selectAfterFetch);
    selectAfterFetch = -1;
    dirty |= DRAW_PARAM;
    return;
  }
  amplifireGetN(members[from], runFrom(from), onValues, tagged((uint8_t)from));
}

// The block and its parts, in the table's order: their parameters come
// ascending.
void refreshParam() {
  generation++;
  valuesKnown = false;
  memberCount = 0;
  for (uint8_t c = 0; c < afp::kBlockCount; c++) {
    const afp::Block &part = afp::kBlocks[c];
    for (uint16_t i = part.first; part.of == paramBlock && i < part.first + part.count && memberCount < RANGE; i++) {
      members[memberCount++] = i;
    }
  }
  findTabs();
  dirty |= DRAW_PARAM;
  fetchValues(0);
}

// The mode changed (here, on the pedal, by a footswitch): a mode's tab
// follows it, COMMON marks it.
void followMode() {
  tabStart = TAB_FOLLOW;
  settleTab();
  buildRows();
  dirty |= DRAW_PARAM;
}

void openParams(uint8_t block) {
  if (paramBlock != block) {
    rowSel = 0;
  }
  paramBlock = block;
  showPage(AMP_PARAM_PAGE);
}

// A step of the selected parameter: fine or large, down or up.
int16_t stepped(uint16_t index, int16_t raw, int dir, bool large) {
  const afp::Param &p = afp::kParams[index];
  int32_t v = raw;
  switch (p.type) {
  case afp::Type::Switch:
    v = dir > 0 ? 1 : 0;
    break;
  case afp::Type::Enum:
    v += dir * (large ? 4 : 1);
    break;
  case afp::Type::Ref: {
    // Through the parameters in their order; -1 = none.
    int32_t target = raw < 0 ? -1 : afp::findParam((uint16_t)raw);
    target += dir * (large ? 10 : 1);
    target = target < -1 ? -1 : target >= afp::kParamCount ? afp::kParamCount - 1 : target;
    return target < 0 ? -1 : (int16_t)afp::kParams[target].id16;
  }
  case afp::Type::Value: {
    const int32_t magnitude = v < 0 ? -v : v;
    int32_t step;
    if (p.taper == afp::Taper::Log) {
      step = large ? magnitude / 8 : magnitude / 50; // about 1/6 and 1/35 octave
    } else {
      step = large ? (p.max - p.min) / 20 : 1;
    }
    v += dir * (step < 1 ? 1 : step);
    break;
  }
  }
  return (int16_t)(v < p.min ? p.min : v > p.max ? p.max : v);
}

// ---- the row sliders: a value along its travel ------------------------------
// The travel is the web editor's (position(), fromPosition() in its
// schema.ts): logarithmic where the table says so and the range allows one,
// else even. The even travel is reckoned in whole numbers, exact, a value
// half-way between two raw steps going up; the log taper in floats (the
// doubles' log and pow would put 8 KB of tables in RAM1).
bool logTaper(const afp::Param &p) { return p.taper == afp::Taper::Log && p.min > 0 && p.max > p.min; }

// Where a raw value sits on the travel, 0-TRAVEL.
int16_t travelOf(const afp::Param &p, int16_t raw) {
  if (p.max <= p.min) {
    return 0;
  }
  const int16_t r = raw < p.min ? p.min : raw > p.max ? p.max : raw;
  if (logTaper(p)) {
    const float at = logf((float)r / p.min) / logf((float)p.max / p.min);
    return (int16_t)floorf(at * TRAVEL + 0.5f);
  }
  const int32_t span = p.max - p.min;
  return (int16_t)((2 * (int32_t)(r - p.min) * TRAVEL + span) / (2 * span));
}

// The raw value at a place on the travel: the nearest raw step, held to the
// range.
int16_t valueAt(const afp::Param &p, uint16_t place) {
  if (place > TRAVEL) {
    place = TRAVEL;
  }
  int32_t raw;
  if (logTaper(p)) {
    raw = (int32_t)floorf(p.min * powf((float)p.max / p.min, (float)place / TRAVEL) + 0.5f);
  } else {
    raw = p.min + (2 * (int32_t)place * (p.max - p.min) + TRAVEL) / (2 * TRAVEL);
  }
  return (int16_t)(raw < p.min ? p.min : raw > p.max ? p.max : raw);
}

// An amount has a slider in its row: a parameter of type Value that is no
// cabinet or model slot (those name something). A switch, an enumeration
// and a reference show their value as text.
bool isAmount(uint16_t index) {
  return afp::kParams[index].type == afp::Type::Value && slotKindOf(index) == NOT_A_SLOT;
}

// The row at `at` shows its slider: never while a parameter or a step is
// picked (a touch picks), and picking a value, only on that parameter's row.
bool sliderOnRow(uint16_t at) {
  if (!valuesKnown || at >= rowCount || pickMode == PICK_PARAM || pickMode == PICK_STEP) {
    return false;
  }
  return isAmount(rows[at]) && (!pickingValue() || rows[at] == pickParam);
}

// The value being picked follows each change, which plays on the pedal.
void notePicked(uint16_t index, int16_t value) {
  if (pickMode == PICK_VALUE && index == pickParam) {
    *pickValue = value;
    pickDone();
  }
}

// A value of the block set here: shown at once, played on the pedal
// (sendSet: one at a time, the newest waiting), the pick told. The mode
// moves the tabs.
void changeParam(uint16_t index, int16_t value) {
  if (!valuesKnown || memberOf(index) < 0 || value == valueOf(index)) {
    return;
  }
  storeValue(index, value);
  sendSet(index, value);
  notePicked(index, value);
  if ((int16_t)index == tabMode) {
    followMode();
  } else if (isWhenParam(index)) {
    rebuildRows();
  } else {
    dirty |= DRAW_VALUES;
  }
}

void changeSelected(int16_t value) {
  const int16_t index = selectedParam();
  if (index >= 0) {
    changeParam(index, value);
  }
}

// The largest step a parameter can take: from one end to the other.
int16_t stepSpan(const afp::Param &p) {
  switch (p.type) {
  case afp::Type::Switch:
    return 1;
  case afp::Type::Enum:
    return p.nvalues > 1 ? p.nvalues - 1 : 1;
  case afp::Type::Value:
  case afp::Type::Ref:
    break;
  }
  return p.max - p.min;
}

// A step being picked: fine is one raw step (one item), large a twentieth of
// the range (four items). It stays on the Teensy: a step is no value.
void changeStep(int dir, bool large) {
  const afp::Param &p = afp::kParams[pickParam];
  const int16_t span = stepSpan(p);
  int32_t by = 1;
  if (large) {
    by = p.type == afp::Type::Enum ? 4 : p.type == afp::Type::Switch ? 1 : span / 20;
  }
  const int32_t step = *pickValue + dir * (by < 1 ? 1 : by);
  *pickValue = (int16_t)(step < -span ? -span : step > span ? span : step);
  pickDone();
  dirty |= DRAW_VALUES;
}

// ---- the list ----------------------------------------------------------------
void fetchItems(uint8_t from);

void onItems(void *ctx, const amp::Reply &reply) {
  uint8_t chunk;
  if (!current(ctx, chunk) || reply.result != 0) {
    return;
  }
  const uint8_t first = chunk * LIST_MAX;
  for (uint8_t k = 0; k < LIST_MAX && first + k < ITEMS && (k + 1) * (NAME_LEN + 1) <= reply.len; k++) {
    itemState[first + k] = reply.data[k * (NAME_LEN + 1)];
    copyName(itemName[first + k], reply.data + k * (NAME_LEN + 1) + 1);
  }
  fetchItems(first + LIST_MAX);
}

// The names of the eight that show: presets with LIST, cabinets and models
// with BIG_LIST, 4 a request.
void fetchItems(uint8_t from) {
  if (from >= ITEMS || listFirst + from >= listCount) {
    itemsKnown = true;
    dirty |= DRAW_LIST;
    return;
  }
  const uint16_t first = listFirst + from;
  const uint8_t n = listCount - first < LIST_MAX ? listCount - first : LIST_MAX;
  if (listMode == LIST_CAB || listMode == LIST_NAM) {
    const uint8_t args[] = {(uint8_t)(listMode == LIST_CAB ? afp::BANK_CAB : afp::BANK_NAM), (uint8_t)first, n};
    amplifireRequest(afp::OP_BIG_LIST, args, sizeof(args), onItems, tagged(from / LIST_MAX));
  } else {
    const uint8_t args[] = {(uint8_t)first, n};
    amplifireRequest(afp::OP_LIST, args, sizeof(args), onItems, tagged(from / LIST_MAX));
  }
}

void refreshList() {
  generation++;
  namesKnown = amplifireConnected();
  itemsKnown = listMode == LIST_ENUM || listMode == LIST_FUNCTION || !namesKnown;
  for (uint8_t k = 0; k < ITEMS; k++) {
    itemName[k][0] = '\0';
    itemState[k] = afp::SLOT_EMPTY;
  }
  dirty |= DRAW_LIST;
  if (!itemsKnown) {
    fetchItems(0);
  }
}

void openList(ListMode mode, uint8_t from, uint16_t param) {
  const amp::Client &client = amplifireClient();
  listMode = mode;
  listFrom = from;
  listParam = param;
  switch (mode) {
  case LIST_LOAD:
  case LIST_STORE:
    listCount = client.hasInfo() ? client.info().presets : afp::kPresetCount;
    listChosen = mode == LIST_LOAD ? amplifirePreset() : -1;
    break;
  case LIST_PRESET:
    listCount = client.hasInfo() ? client.info().presets : afp::kPresetCount;
    listChosen = *pickByte;
    break;
  case LIST_FUNCTION:
    listCount = NAM_FUNCTION_COUNT;
    listChosen = *pickByte;
    break;
  case LIST_CAB:
    listCount = client.hasInfo() ? client.info().cabs : afp::kCabCount;
    listChosen = valueOf(param);
    break;
  case LIST_NAM:
    listCount = client.hasInfo() ? client.info().nams : afp::kNamCount;
    listChosen = valueOf(param);
    break;
  case LIST_ENUM:
    listCount = afp::kParams[param].nvalues;
    listChosen = valueOf(param);
    break;
  }
  // The eight around the current choice (storing: the current preset).
  const int16_t around = listChosen >= 0 ? listChosen : mode == LIST_STORE && amplifirePreset() >= 0 ? amplifirePreset() : 0;
  listFirst = around - around % ITEMS;
  showPage(AMP_LIST_PAGE);
}

void onStored(void *, const amp::Reply &) { refreshAmp(); }

void storeYes() { amplifireStore(storeTarget, onStored, nullptr); }

// The footswitches' side reads the values again too: it can't tell a load of
// the same preset from the POLL (the client has the preset from the reply).
void onLoaded(void *, const amp::Reply &reply) {
  if (reply.result == 0 && amplifirePreset() >= 0) {
    namPresetLoaded(amplifirePreset());
  }
  refreshAmp();
}

void choose(uint16_t at) {
  switch (listMode) {
  case LIST_LOAD:
    amplifireLoad(at, onLoaded, nullptr);
    showPage(AMP_PAGE);
    return;
  case LIST_STORE: {
    storeTarget = at;
    const uint8_t k = at - listFirst;
    char detail[64];
    char escaped[2 * NAME_LEN + 1];
    escapeText(itemName[k], NAME_LEN, escaped);
    if (k < ITEMS && itemState[k] != afp::SLOT_EMPTY && escaped[0]) {
      snprintf(detail, sizeof(detail), "Over %03u %s.", at + 1, escaped);
    } else {
      snprintf(detail, sizeof(detail), "Into %03u, an empty slot.", at + 1);
    }
    askConfirm("Store preset?", detail, storeYes, nullptr, AMP_PAGE);
    return;
  }
  case LIST_ENUM:
  case LIST_CAB:
  case LIST_NAM:
    storeValue(listParam, at);
    sendSet(listParam, at);
    notePicked(listParam, at);
    if (isWhenParam(listParam)) {
      buildRows();
    }
    showPage(AMP_PARAM_PAGE);
    return;
  case LIST_PRESET:
  case LIST_FUNCTION:
    *pickByte = at;
    endPick(true);
    return;
  }
}

// ---- the name of a stored cabinet or model -----------------------------------------
void onSlotName(void *ctx, const amp::Reply &reply) {
  uint8_t unused;
  slotAsked = false;
  if (!current(ctx, unused) || reply.result != 0 || reply.len < NAME_LEN + 1) {
    slotNumber = -1; // asked again at the next drawing
    return;
  }
  if (reply.data[0] == afp::SLOT_OK) {
    copyName(slotName, reply.data + 1);
  } else {
    strlcpy(slotName, reply.data[0] == afp::SLOT_EMPTY ? "-" : "?", sizeof(slotName));
  }
  dirty |= DRAW_VALUES;
}

void requestSlotName(SlotKind kind, int16_t slot) {
  if (slotAsked || slot < 0 || (slotKind == kind && slotNumber == slot)) {
    return;
  }
  slotKind = kind;
  slotNumber = slot;
  slotName[0] = '\0';
  const uint8_t args[] = {(uint8_t)(kind == SLOT_CAB ? afp::BANK_CAB : afp::BANK_NAM), (uint8_t)slot, 1};
  slotAsked = amplifireRequest(afp::OP_BIG_LIST, args, sizeof(args), onSlotName, tagged(0));
}

// ---- drawing ----------------------------------------------------------------------
void stateTexts(const char *&state, const char *&title, const char *&detail) {
  switch (amplifireState()) {
  case amp::LINK_NONE:
    state = "NO PEDAL";
    title = "NO NAMPLIFIRE";
    detail = "Plug its USB cable into Total Control";
    return;
  case amp::LINK_CONNECTING:
    state = "CONNECTING";
    title = "CONNECTING";
    detail = "";
    return;
  case amp::LINK_SILENT:
    state = "DSP SILENT";
    title = "NAMPLIFIRE NOT READY";
    detail = "Its DSP has not started yet";
    return;
  case amp::LINK_STOCK:
    state = "ATOMIC FW";
    title = "ATOMIC FIRMWARE";
    detail = "Only the NAM firmware can be edited here";
    return;
  case amp::LINK_PROTOCOL:
    state = "OTHER FW";
    title = "OTHER FIRMWARE";
    detail = "Update Total Control to edit this NAMplifire";
    return;
  case amp::LINK_READY:
    state = amplifireSchemaMatches() ? "READY" : "OTHER SCHEMA";
    title = "OTHER SCHEMA";
    detail = "Update Total Control to edit its blocks";
    return;
  }
}

const char *const PRESET_PARTS[] = {"presetM", "presetT", "presetP", "pnameA", "pname", "pnameK", "store"};
// A row of ampParam and an item of ampList: the parts that show it, and
// those that show its state.
const char *const ROW_PARTS[] = {"n%dA", "n%d", "n%dH", "v%dA", "v%d", "v%dH"};
const char *const ROW_PICTURES[] = {"n%dA", "n%d", "v%dA", "v%d"};
const char *const ITEM_PARTS[] = {"i%dA", "i%d", "i%dH"};

void drawAmp() {
  const char *state = "", *title = "", *detail = "";
  stateTexts(state, title, detail);
  char firmware[16] = "";
  uint8_t version[3];
  const amp::Client &client = amplifireClient();
  if (amplifireFirmware(version)) {
    snprintf(firmware, sizeof(firmware), "%u.%u.%u", version[0], version[1], version[2]);
  } else if (client.hasVersions()) {
    const uint8_t *v = client.versions();
    snprintf(firmware, sizeof(firmware), "%u.%u.%u", v[4], v[5], v[6]);
  }
  // A pick shows the blocks of the parameter table, pedal or not.
  if (picking()) {
    state = pickMode == PICK_BLOCK ? "PICK A BLOCK" : "PICK PARAMETER";
    firmware[0] = '\0';
  }
  sendText("topF0", state);
  sendText("topF1", firmware);
  const bool presets = amplifireConnected() && !picking();
  const bool blocks = amplifireSchemaMatches() || picking();
  // The two lines and the chain share their place: one goes before the
  // other shows.
  if (blocks) {
    NEXTION_PRINT("vis msgT,0");
    NEXTION_PRINT("vis msgD,0");
  }
  for (const char *part : PRESET_PARTS) {
    NEXTION_PRINT("vis %s,%d", part, presets ? 1 : 0);
  }
  if (presets) {
    char number[8];
    const int16_t preset = amplifirePreset();
    if (preset >= 0) {
      snprintf(number, sizeof(number), "%03d", preset + 1);
    } else {
      strlcpy(number, "---", sizeof(number));
    }
    sendText("presetT", number);
    sendText("pname", presetName);
  }
  for (uint8_t s = 0; s < SLOTS; s++) {
    const int16_t block = slotBlock(s);
    const bool shown = blocks && (block >= 0 || isMore(s));
    visible("bk%d", s, shown);
    visible("bc%d", s, shown);
    if (!shown) {
      continue;
    }
    char label[LABEL + 5];
    if (block >= 0) {
      blockLabel(block, label);
    } else {
      snprintf(label, sizeof(label), "MORE %u/%u", chainPage + 1, chainPages());
    }
    sendTextN("bk%d", s, label);
  }
  if (!blocks) {
    sendText("msgT", title);
    sendText("msgD", detail);
    NEXTION_PRINT("vis msgT,1");
    NEXTION_PRINT("vis msgD,1");
  }
}

// The block that is chosen now, when picking: lit as a block that is on.
int16_t pickedBlock() {
  if (pickMode == PICK_BLOCK) {
    return *pickByte;
  }
  if (pickMode == PICK_PARAM && *pickIndex < afp::kParamCount) {
    return afp::kBlocks[afp::kParams[*pickIndex].block].of;
  }
  return -1;
}

void drawOn() {
  if (!amplifireSchemaMatches() && !picking()) {
    return;
  }
  for (uint8_t s = 0; s < SLOTS; s++) {
    const int16_t block = slotBlock(s);
    const bool on = block >= 0 && (picking() ? block == pickedBlock() : blockOn[block] == 1);
    if (block >= 0 || isMore(s)) {
      picture("bk%d", s, on ? PIC_GEN_AMP_SHEET_LIT : PIC_GEN_AMP_SHEET_NORMAL);
    }
  }
}

// The row sliders s0-s4. With `showing` false the sliders that go are
// hidden (before the rows change); with true each that stays or comes gets
// its val, unless it is under the finger, and its lit look, then shows. A
// val is written when the row's value, or the parameter in the row, has
// changed since.
void drawRowSliders(bool showing) {
  static uint16_t writtenFor[ROWS];
  for (uint8_t r = 0; r < ROWS; r++) {
    const uint16_t at = rowTop + r;
    const bool shown = sliderOnRow(at);
    if (!showing) {
      if (!shown && rowSliderShown[r] != 0) {
        visible("s%d", r, false);
        rowSliderShown[r] = 0;
      }
      continue;
    }
    if (!shown) {
      continue;
    }
    const uint16_t index = rows[at];
    if (!sliderHeld(AMP_PARAM_PAGE, AMP_PARAM_S0 + r)) {
      const int16_t place = travelOf(afp::kParams[index], valueOf(index));
      if (place != rowSliderAt[r] || index != writtenFor[r]) {
        NEXTION_PRINT("s%d.val=%d", r, place);
        rowSliderAt[r] = place;
        writtenFor[r] = index;
      }
    }
    // Lit with its row: the part passed orange, the knob with an orange dot.
    // The empty track (pic) is the same for all.
    const int8_t lit = at == rowSel ? 1 : 0;
    if (lit != rowSliderLit[r]) {
      NEXTION_PRINT("s%d.pic1=%d", r, lit ? PIC_SLIDER_ROW_PASSED_LIT : PIC_SLIDER_ROW_PASSED);
      NEXTION_PRINT("s%d.pic2=%d", r, lit ? PIC_SLIDER_ROW_KNOB_LIT : PIC_SLIDER_ROW_KNOB);
      rowSliderLit[r] = lit;
    }
    if (rowSliderShown[r] != 1) {
      visible("s%d", r, true);
      rowSliderShown[r] = 1;
    }
  }
}

// A tab's label: COMMON, or the mode's value in capitals ("PLEXI 50"), its
// short name when the whole one doesn't fit.
void tabLabel(uint8_t tab, char *out) {
  if (!tab) {
    strlcpy(out, "COMMON", TAB_LABEL + 1);
    return;
  }
  const afp::Param &mode = afp::kParams[tabMode];
  const char *name = mode.values[tab - 1];
  if (strlen(name) > TAB_LABEL && mode.valuesShort) {
    name = mode.valuesShort[tab - 1];
  }
  strlcpy(out, name, TAB_LABEL + 1);
  upper(out);
}

// A label's width in dinc24 (the first of the fitted fonts).
uint16_t tabLabelWidth(const char *label) {
  uint16_t width = 0;
  for (const char *c = label; *c; c++) {
    width += FIT_FONTS[0].widths[(*c >= 0x20 && *c <= 0x7e ? *c : '?') - 0x20];
  }
  return width;
}

// The page count in pageT, between up and down, on a tabbed block: "1/2",
// and while picking what for on a line above it ("VALUE A", "1/2"), the
// shorter line in the middle of the wider. The caption is the firmware's
// own text: nothing in it to escape.
void sendPageCount(const char *page) {
  if (!picking()) {
    sendText("pageT", page);
    return;
  }
  char lines[TEXT + 1];
  char padded[33];
  snprintf(lines, sizeof(lines), "%s\\r%s", pickCaption, page);
  NEXTION_PRINT("pageT.txt=\"%s\"", centreLines(lines, FIT_FONTS[0].id, padded, sizeof(padded)));
}

// The header: the tabs of a block that has them, in the place of topF0 (the
// block) and topF1 (the page), else those two; the texts first, then the
// one that goes hidden before the other shows. A tabbed block shows all five
// tabs, those beyond its modes blank (hidden, they would let the header's
// art come back). The tab that shows is lit; while COMMON shows, the mode
// in use has its tab's text in orange. A label that doesn't fit the chip in
// dinc24 gets din13. With tabs the page count is in pageT. `page`: "1/2",
// `pickPage` with what a pick is for ("VALUE A 1/2") where topF1 shows it.
void drawHeader(const char *page, const char *pickPage) {
  const bool tabbed = tabMode >= 0;
  char text[TEXT + 1];
  if (tabbed) {
    const int16_t mode = valuesKnown ? modeInUse() : -1;
    const uint8_t lit = valuesKnown ? tabShown : 0xff;
    const int32_t drawnFor = (int32_t)paramBlock << 16 | lit << 8 | (uint8_t)(mode + 1);
    for (uint8_t k = 0; k < TABS && drawnFor != tabsDrawnFor; k++) {
      char name[12];
      snprintf(name, sizeof(name), "t%d", k);
      if (k >= tabCount) {
        NEXTION_PRINT("%s.txt=\"\"", name);
        NEXTION_PRINT("%s.picc=%d", name, PIC_AMPPARAM_TABS_NONE);
        continue;
      }
      tabLabel(k, text);
      const uint8_t font = tabLabelWidth(text) <= TAB_FONT_WIDTH ? TAB_FONT : TAB_FONT_SMALL;
      if (font != tabFont[k]) {
        NEXTION_PRINT("%s.font=%d", name, font);
        tabFont[k] = font;
      }
      sendText(name, text);
      NEXTION_PRINT("%s.picc=%d", name, k == lit ? PIC_AMPPARAM_TABS_LIT : PIC_AMPPARAM_TABS);
      NEXTION_PRINT("%s.pco=%d", name,
                    lit == 0 && mode >= 0 && k == mode + 1 ? NEXTION_ACCENT_COLOR : NEXTION_TEXT_COLOR);
    }
    tabsDrawnFor = drawnFor;
    if (valuesKnown) {
      sendPageCount(page);
    } else {
      sendText("pageT", "");
    }
  } else {
    strlcpy(text, afp::kBlocks[paramBlock].name, sizeof(text));
    upper(text);
    sendText("topF0", text);
    sendText("topF1", valuesKnown ? pickPage : "");
    sendText("pageT", "");
  }
  if (tabsDrawn == (tabbed ? 1 : 0)) {
    return;
  }
  if (tabbed) {
    NEXTION_PRINT("vis topF0,0");
    NEXTION_PRINT("vis topF1,0");
  }
  for (uint8_t k = 0; k < TABS; k++) {
    visible("t%d", k, tabbed);
  }
  if (!tabbed) {
    NEXTION_PRINT("vis topF0,1");
    NEXTION_PRINT("vis topF1,1");
  }
  tabsDrawn = tabbed ? 1 : 0;
}

// The rows' values (an enumeration's short name), valT the selected one's in
// full, or the step being picked; then the sliders.
void drawParamValues() {
  char text[TEXT + 1];
  for (uint8_t r = 0; r < ROWS; r++) {
    const uint16_t at = rowTop + r;
    if (valuesKnown && at < rowCount) {
      formatValue(rows[at], valueOf(rows[at]), text, sizeof(text), true);
      sendTextN("v%d", r, text);
    }
  }
  text[0] = '\0';
  const int16_t selected = selectedParam();
  if (pickMode == PICK_STEP) {
    formatStep(pickParam, *pickValue, text, sizeof(text));
  } else if (selected >= 0) {
    formatValue(selected, valueOf(selected), text, sizeof(text));
  }
  sendText("valT", text);
  drawRowSliders(false);
  drawRowSliders(true);
}

void drawParam() {
  char text[TEXT + 1];
  char page[12];
  const uint16_t pages = rowCount ? (rowCount + ROWS - 1) / ROWS : 1;
  snprintf(page, sizeof(page), "%u/%u", rowTop / ROWS + 1, pages);
  // A pick says what it is for: "VALUE A 1/2".
  snprintf(text, sizeof(text), "%s%s%s", pickCaption, picking() ? " " : "", page);
  drawHeader(page, text);
  drawRowSliders(false);
  for (uint8_t r = 0; r < ROWS; r++) {
    const uint16_t at = rowTop + r;
    const bool shown = valuesKnown && at < rowCount;
    for (const char *pattern : ROW_PARTS) {
      visible(pattern, r, shown);
    }
    if (!shown) {
      continue;
    }
    // A part's parameters stand in a little: the drive model's own.
    snprintf(text, sizeof(text), "%s%s", rowIsPart[at] ? "  " : "", afp::kParams[rows[at]].name);
    sendTextN("n%d", r, text);
    const uint8_t pic = at == rowSel ? PIC_GEN_AMP_PARAM_SHEET_LIT : PIC_GEN_AMP_PARAM_SHEET_NORMAL;
    for (const char *pattern : ROW_PICTURES) {
      picture(pattern, r, pic);
    }
  }
  drawParamValues();
}

void drawList() {
  char text[TEXT + 1];
  switch (listMode) {
  case LIST_LOAD:
  case LIST_PRESET:
    strlcpy(text, "PRESET", sizeof(text));
    break;
  case LIST_FUNCTION:
    strlcpy(text, "FUNCTION", sizeof(text));
    break;
  case LIST_STORE:
    strlcpy(text, "STORE TO", sizeof(text));
    break;
  case LIST_CAB:
    strlcpy(text, "CABINET", sizeof(text));
    break;
  case LIST_NAM:
    strlcpy(text, "AMP MODEL", sizeof(text));
    break;
  case LIST_ENUM:
    strlcpy(text, afp::kParams[listParam].name, sizeof(text));
    upper(text);
    break;
  }
  sendText("topF0", text);
  const uint16_t last = listFirst + ITEMS <= listCount ? listFirst + ITEMS - 1 : listCount - 1;
  const bool presets = listMode == LIST_LOAD || listMode == LIST_STORE || listMode == LIST_PRESET;
  if (presets) {
    snprintf(text, sizeof(text), "%03u-%03u", listFirst + 1, last + 1);
  } else if (listMode == LIST_ENUM || listMode == LIST_FUNCTION) {
    snprintf(text, sizeof(text), "%u-%u OF %u", listFirst + 1, last + 1, listCount);
  } else {
    snprintf(text, sizeof(text), "%02u-%02u OF %u", listFirst, last, listCount);
  }
  sendText("pageT", text);
  for (uint8_t k = 0; k < ITEMS; k++) {
    const uint16_t at = listFirst + k;
    const bool shown = itemsKnown && at < listCount;
    for (const char *pattern : ITEM_PARTS) {
      visible(pattern, k, shown);
    }
    if (!shown) {
      continue;
    }
    if (listMode == LIST_ENUM) {
      strlcpy(text, afp::kParams[listParam].values[at], sizeof(text));
    } else if (listMode == LIST_FUNCTION) {
      // PRESET - and PRESET +, as their tiles say; the looper's as the assign page names them.
      strlcpy(text, at == NAM_FUNCTION_PRESET_DOWN ? "PRESET -" : at == NAM_FUNCTION_PRESET_UP ? "PRESET +" : namFunctionName(at), sizeof(text));
    } else {
      const char *name = !namesKnown ? "" : itemState[k] == afp::SLOT_OK ? itemName[k] : itemState[k] == afp::SLOT_EMPTY ? "-" : "?";
      snprintf(text, sizeof(text), presets ? "%03u %s" : "%02u %s", presets ? at + 1 : at, name);
    }
    sendTextN("i%d", k, text);
    const uint8_t pic = at == listChosen ? PIC_GEN_AMP_LIST_SHEET_LIT : PIC_GEN_AMP_LIST_SHEET_NORMAL;
    picture("i%dA", k, pic);
    picture("i%d", k, pic);
  }
}

uint8_t pageOf(Screen s) {
  return s == SCREEN_AMP ? AMP_PAGE : s == SCREEN_PARAM ? AMP_PARAM_PAGE : s == SCREEN_LIST ? AMP_LIST_PAGE : NO_PAGE;
}

// ---- from the link ------------------------------------------------------------------
// ampList shows a parameter's values: the one it has now is lit.
bool listOfValues() { return listMode == LIST_ENUM || listMode == LIST_CAB || listMode == LIST_NAM; }

// The value a load gave the listed parameter (ctx: that parameter).
void onListValue(void *ctx, const amp::Reply &reply) {
  if (screen != SCREEN_LIST || !listOfValues() || (uint16_t)(uintptr_t)ctx != listParam ||
      reply.result != 0 || reply.len < 2) {
    return;
  }
  listChosen = (int16_t)word(reply.data);
  storeValue(listParam, listChosen);
  dirty |= DRAW_LIST;
}

void onLinkState(amp::LinkState) {
  if (screen == SCREEN_AMP) {
    chainPage = 0;
    refreshAmp();
  } else if (screen != SCREEN_NONE && !amplifireSchemaMatches() && !picking()) {
    backToAmp = true;
  }
}

// The pedal's own changes, and since the footswitches' SETs and LOADs raise
// no event, theirs too (amplifireOwnChange).
void onPedalEvent(void *, uint8_t kind, uint16_t index, int16_t value) {
  if (kind == afp::EV_PARAM) {
    storeValue(index, value);
    if (screen == SCREEN_AMP) {
      dirty |= DRAW_ON;
    } else if (screen == SCREEN_PARAM && memberOf(index) >= 0 && valuesKnown) {
      if ((int16_t)index == tabMode) {
        followMode();
      } else if (isWhenParam(index)) {
        rebuildRows();
      } else {
        dirty |= DRAW_VALUES;
      }
    } else if (screen == SCREEN_LIST && listOfValues() && index == listParam) {
      listChosen = value;
      dirty |= DRAW_LIST;
    }
  } else if (kind == afp::EV_PRESET) {
    // A load changes the values without an event for each.
    if (screen == SCREEN_AMP) {
      refreshAmp();
    } else if (screen == SCREEN_PARAM) {
      selectAfterFetch = selectedParam();
      refreshParam();
    } else if (screen == SCREEN_LIST && listMode == LIST_LOAD) {
      listChosen = value;
      dirty |= DRAW_LIST;
    } else if (screen == SCREEN_LIST && listOfValues()) {
      amplifireGet(listParam, onListValue, (void *)(uintptr_t)listParam);
    }
  }
}

// ---- touches ----------------------------------------------------------------------------
void onAmpTouch(uint8_t id, bool pressed) {
  if (pressed) {
    return;
  }
  if (id == AMP_BACK) {
    if (picking()) {
      endPick(false);
    } else {
      showPage(MENU_PAGE);
    }
    return;
  }
  const uint16_t presets = amplifireClient().hasInfo() ? amplifireClient().info().presets : afp::kPresetCount;
  const int16_t preset = amplifirePreset();
  // A pick hides the preset row.
  if (!picking()) {
    switch (id) {
    case AMP_PRESET_M:
      amplifireLoad(preset > 0 ? preset - 1 : presets - 1, onLoaded, nullptr);
      return;
    case AMP_PRESET_P:
      amplifireLoad(preset >= 0 && preset + 1 < presets ? preset + 1 : 0, onLoaded, nullptr);
      return;
    case AMP_PRESET_T:
      openList(LIST_LOAD, AMP_PAGE, 0);
      return;
    case AMP_STORE:
      openList(LIST_STORE, AMP_PAGE, 0);
      return;
    }
  }
  const bool toggle = id >= AMP_BK0 && id <= AMP_BK15;
  const bool chevron = id >= AMP_BC0 && id <= AMP_BC15;
  if (!toggle && !chevron) {
    return;
  }
  const uint8_t slot = toggle ? id - AMP_BK0 : id - AMP_BC0;
  if (isMore(slot)) {
    chainPage = (chainPage + 1) % chainPages();
    dirty |= DRAW_AMP | DRAW_ON;
    return;
  }
  const int16_t block = slotBlock(slot);
  if (block < 0) {
    return;
  }
  // A pick takes the block, or opens it to take one of its parameters.
  if (pickMode == PICK_BLOCK) {
    if (onParam[block] >= 0) {
      *pickByte = block;
      endPick(true);
    }
    return;
  }
  if (picking()) {
    openParams(block);
    return;
  }
  // The body switches the block, the chevron opens it; a block without an
  // on switch opens from both.
  if (toggle && onParam[block] >= 0) {
    const int16_t on = blockOn[block] == 1 ? 0 : 1;
    blockOn[block] = on;
    sendSet(onParam[block], on);
    dirty |= DRAW_ON;
    return;
  }
  openParams(block);
}

// A choice's value touched: its list opens (an enumeration, a cabinet, an
// amp model), a switch switches. An amount or a reference does nothing.
void chooseValue(uint16_t index) {
  const SlotKind kind = slotKindOf(index);
  if (kind != NOT_A_SLOT) {
    openList(kind == SLOT_CAB ? LIST_CAB : LIST_NAM, AMP_PARAM_PAGE, index);
  } else if (afp::kParams[index].type == afp::Type::Enum) {
    openList(LIST_ENUM, AMP_PARAM_PAGE, index);
  } else if (afp::kParams[index].type == afp::Type::Switch) {
    changeParam(index, valueOf(index) ? 0 : 1);
  }
}

void onParamTouch(uint8_t id, bool pressed) {
  const bool fine = id == AMP_PARAM_FINE_M || id == AMP_PARAM_FINE_P;
  const bool large = id == AMP_PARAM_BIG_M || id == AMP_PARAM_BIG_P;
  // Picking a parameter changes no value; a step being picked is no value.
  // They step the selected row's value, or the one picked, whichever tab
  // shows.
  if (fine || large) {
    const int16_t index = selectedParam();
    if (!pressed || !valuesKnown || pickMode == PICK_PARAM || (pickMode != PICK_STEP && index < 0)) {
      return;
    }
    const int dir = id == AMP_PARAM_FINE_P || id == AMP_PARAM_BIG_P ? 1 : -1;
    if (pickMode == PICK_STEP) {
      changeStep(dir, large);
    } else {
      changeSelected(stepped(index, valueOf(index), dir, large));
    }
    repeatTouch();
    return;
  }
  if (pressed) {
    return;
  }
  // Picking a value, the selection stays on its parameter.
  switch (id) {
  case AMP_PARAM_BACK:
    if (pickingValue()) {
      endPick(false);
    } else {
      showPage(AMP_PAGE);
    }
    return;
  case AMP_PARAM_UP_B:
    if (rowTop >= ROWS) {
      rowTop -= ROWS;
      if (!pickingValue()) {
        rowSel = rowTop;
      }
      dirty |= DRAW_PARAM;
    }
    return;
  case AMP_PARAM_DOWN_B:
    if (rowTop + ROWS < rowCount) {
      rowTop += ROWS;
      if (!pickingValue()) {
        rowSel = rowTop;
      }
      dirty |= DRAW_PARAM;
    }
    return;
  case AMP_PARAM_VAL_T: {
    const int16_t index = selectedParam();
    if (index >= 0 && pickMode != PICK_PARAM && pickMode != PICK_STEP) {
      chooseValue(index);
    }
    return;
  }
  }
  // A tab shows its rows, from the first; a mode's tab chooses that mode (it
  // plays on the pedal), but while picking a tab only shows.
  if (id >= AMP_PARAM_T0 && id < AMP_PARAM_T0 + TABS) {
    const uint8_t tab = id - AMP_PARAM_T0;
    if (tabMode < 0 || tab >= tabCount || !valuesKnown) {
      return;
    }
    if (tab != tabShown) {
      tabShown = tab;
      rowSel = 0;
      rowTop = 0;
    }
    if (tab > 0 && !picking()) {
      changeParam(tabMode, tab - 1);
    }
    buildRows();
    dirty |= DRAW_PARAM;
    return;
  }
  // A row, through the touch part of its name or its value, is selected. A
  // pick of a parameter takes it. One touch for a choice: its value opens
  // its list, or switches a switch.
  for (uint8_t r = 0; r < ROWS; r++) {
    const bool valuePart = id == AMP_PARAM_V0_H + PART * r;
    if (id == AMP_PARAM_N0_H + PART * r || valuePart) {
      if (rowTop + r >= rowCount || pickingValue()) {
        return;
      }
      rowSel = rowTop + r;
      if (pickMode == PICK_PARAM) {
        *pickIndex = rows[rowSel];
        endPick(true);
        return;
      }
      dirty |= DRAW_PARAM;
      if (valuePart && !isAmount(rows[rowSel])) {
        chooseValue(rows[rowSel]);
      }
      return;
    }
  }
}

// A row's slider: its parameter at the finger's place on the travel, set at
// once on the press and each move, and played on the pedal at the link's
// pace (changeParam, sendSet); the press selects its row, and the row's
// value follows. The release has the slider drawn again, on the value the
// drag settled on; it sets the value only when its val is not the last
// move's (that move got lost), so that a change on the pedal while the
// finger rested stays. A slider the page doesn't show (yet, or any more)
// changes nothing.
void onRowSlider(uint8_t r, uint8_t event, uint16_t place) {
  const uint16_t at = rowTop + r;
  if (r >= ROWS || rowSliderShown[r] != 1 || !sliderOnRow(at)) {
    return;
  }
  if (!pickingValue() && rowSel != at) {
    rowSel = at;
    dirty |= DRAW_PARAM;
  }
  if (event != SLIDER_RELEASE || place != rowSliderPlace[r]) {
    changeParam(rows[at], valueAt(afp::kParams[rows[at]], place));
    rowSliderPlace[r] = place;
  }
  // The val is the finger's now: written again after the release.
  rowSliderAt[r] = -1;
  if (event == SLIDER_RELEASE) {
    dirty |= DRAW_VALUES;
  }
}

void onListTouch(uint8_t id, bool pressed) {
  if (id == AMP_LIST_PAGE_M || id == AMP_LIST_PAGE_P) {
    if (!pressed || listCount <= ITEMS) {
      return;
    }
    const uint16_t pages = (listCount + ITEMS - 1) / ITEMS;
    const uint16_t page = listFirst / ITEMS;
    listFirst = ((id == AMP_LIST_PAGE_P ? page + 1 : page + pages - 1) % pages) * ITEMS;
    refreshList();
    repeatTouch();
    return;
  }
  if (pressed) {
    return;
  }
  if (id == AMP_LIST_BACK) {
    if (listMode == LIST_PRESET || listMode == LIST_FUNCTION) {
      endPick(false);
    } else {
      showPage(listFrom);
    }
    return;
  }
  for (uint8_t k = 0; k < ITEMS; k++) {
    if (id == AMP_LIST_I0_H + PART * k) {
      if (itemsKnown && listFirst + k < listCount) {
        choose(listFirst + k);
      }
      return;
    }
  }
}

void start() {
  if (!started) {
    started = true;
    buildChain(false);
    amplifireListen(onLinkState, onPedalEvent, nullptr);
  }
}

} // namespace

// ---- from the dispatch and loop() ----------------------------------------------------------
// The display's pages of the pedal; a pick lasts while one of them shows.
static bool isAmplifirePage(uint8_t page) {
  return page == AMP_PAGE || page == AMP_PARAM_PAGE || page == AMP_LIST_PAGE;
}

void processAmplifirePages() {
  start();
  if (picking() && nextionPage != NO_PAGE && !isAmplifirePage(nextionPage)) {
    clearPick();
  }
  if (screen != SCREEN_NONE && nextionPage != pageOf(screen)) {
    // Another page shows: the link goes back to its quiet poll.
    screen = SCREEN_NONE;
    dirty = 0;
    backToAmp = false;
    amplifireClient().setPollInterval(POLL_HIDDEN_MS);
  }
  if (screen == SCREEN_NONE) {
    return;
  }
  if (backToAmp) {
    backToAmp = false;
    showPage(AMP_PAGE);
    return;
  }
  const uint8_t todo = dirty;
  dirty = 0;
  switch (screen) {
  case SCREEN_AMP:
    if (todo & DRAW_AMP) {
      drawAmp();
    }
    if (todo & (DRAW_AMP | DRAW_ON)) {
      drawOn();
    }
    break;
  case SCREEN_PARAM:
    if (todo & DRAW_PARAM) {
      drawParam();
    } else if (todo & DRAW_VALUES) {
      drawParamValues();
    }
    break;
  case SCREEN_LIST:
    if (todo & DRAW_LIST) {
      drawList();
    }
    break;
  case SCREEN_NONE:
    break;
  }
}

void onAmplifirePageShown(uint8_t page, uint8_t previous) {
  start();
  switch (page) {
  case AMP_PAGE:
    screen = SCREEN_AMP;
    if (chainSwitched != (pickMode == PICK_BLOCK)) {
      buildChain(pickMode == PICK_BLOCK);
      chainPage = 0;
    }
    if (previous != AMP_PARAM_PAGE && previous != AMP_LIST_PAGE &&
        previous != KEYBD_A_PAGE && previous != CONFIRM_PAGE) {
      chainPage = 0;
      // A pick opens on the page of what is chosen now.
      for (uint8_t at = 0; at < chainCount && picking(); at++) {
        if (chain[at] == pickedBlock()) {
          chainPage = at / perPage();
        }
      }
    }
    refreshAmp();
    break;
  // A pick needs no pedal: what it shows comes from the parameter table.
  case AMP_PARAM_PAGE:
    if (!amplifireSchemaMatches() && !picking()) {
      showPage(AMP_PAGE);
      return;
    }
    screen = SCREEN_PARAM;
    // It has loaded with the row sliders and the tabs hidden, topF0 and topF1
    // showing: all are said again. The sliders have their design's unlit
    // look, the tabs dinc24. From ampList it comes back to its tab.
    for (uint8_t r = 0; r < ROWS; r++) {
      rowSliderShown[r] = -1;
      rowSliderAt[r] = -1;
      rowSliderLit[r] = 0;
    }
    for (uint8_t k = 0; k < TABS; k++) {
      tabFont[k] = TAB_FONT;
    }
    tabsDrawn = -1;
    tabsDrawnFor = -1;
    tabStart = previous == AMP_LIST_PAGE ? TAB_KEEP : TAB_OPEN;
    selectAfterFetch = previous == AMP_LIST_PAGE ? (int16_t)listParam : -1;
    refreshParam();
    break;
  case AMP_LIST_PAGE:
    if (!amplifireConnected() && !picking()) {
      showPage(AMP_PAGE);
      return;
    }
    screen = SCREEN_LIST;
    refreshList();
    break;
  default:
    return;
  }
  amplifireClient().setPollInterval(POLL_SHOWN_MS);
}

void onAmplifireTouch(uint8_t page, uint8_t id, bool pressed) {
  start();
  switch (page) {
  case AMP_PAGE:
    onAmpTouch(id, pressed);
    break;
  case AMP_PARAM_PAGE:
    onParamTouch(id, pressed);
    break;
  case AMP_LIST_PAGE:
    onListTouch(id, pressed);
    break;
  }
}

// ampParam's row sliders s0-s4. valS (43) is retired: it never shows again.
void onAmplifireSlider(uint8_t page, uint8_t id, uint8_t event, uint16_t value) {
  start();
  if (page == AMP_PARAM_PAGE && screen == SCREEN_PARAM && id >= AMP_PARAM_S0 && id < AMP_PARAM_S0 + ROWS) {
    onRowSlider(id - AMP_PARAM_S0, event, value);
  }
}

// The preset's new name: printable ASCII, padded with spaces to 12.
void onAmplifireText(uint8_t page, uint8_t id) {
  if (page != AMP_PAGE || id != AMP_PNAME || nextionBufferLength < 3) {
    return;
  }
  uint8_t name[NAME_LEN];
  memset(name, ' ', sizeof(name));
  const uint8_t length = nextionBufferLength - 3 < NAME_LEN ? nextionBufferLength - 3 : NAME_LEN;
  memcpy(name, nextionBuffer + 3, length);
  copyName(presetName, name);
  amplifireRequest(afp::OP_NAME_SET, name, sizeof(name), nullptr, nullptr);
  dirty |= DRAW_AMP;
}

// ---- picking for another page ------------------------------------------------------------------
static void beginPick(PickMode mode, const char *caption, uint8_t returnPage, void (*onPicked)()) {
  start();
  pickMode = mode;
  pickReturn = returnPage;
  pickDone = onPicked;
  strlcpy(pickCaption, caption, sizeof(pickCaption));
}

void pickAmpPreset(uint8_t *preset, uint8_t returnPage, void (*onPicked)()) {
  beginPick(PICK_PRESET, "", returnPage, onPicked);
  pickByte = preset;
  openList(LIST_PRESET, returnPage, 0);
}

void pickAmpBlock(uint8_t *block, uint8_t returnPage, void (*onPicked)()) {
  beginPick(PICK_BLOCK, "", returnPage, onPicked);
  pickByte = block;
  showPage(AMP_PAGE);
}

void pickAmpParam(uint16_t *index, uint8_t returnPage, void (*onPicked)()) {
  beginPick(PICK_PARAM, "PICK", returnPage, onPicked);
  pickIndex = index;
  showPage(AMP_PAGE);
}

void pickAmpFunction(uint8_t *function, uint8_t returnPage, void (*onPicked)()) {
  beginPick(PICK_FUNCTION, "", returnPage, onPicked);
  pickByte = function;
  openList(LIST_FUNCTION, returnPage, 0);
}

void editAmpValue(uint16_t index, int16_t *value, bool step, const char *caption, uint8_t returnPage,
                  void (*onChanged)()) {
  if (index >= afp::kParamCount) {
    return;
  }
  beginPick(step ? PICK_STEP : PICK_VALUE, caption, returnPage, onChanged);
  pickParam = index;
  pickValue = value;
  openParams(afp::kBlocks[afp::kParams[index].block].of);
}

bool isAmplifirePickPage(uint8_t page) { return picking() && isAmplifirePage(page); }

#endif // AMPLIFIRE_LINK
