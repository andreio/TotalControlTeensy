// The AmpliFIRE's pages: see amplifire_pages.h. What the display holds and
// what it reports is in display/FIRMWARE-INTERFACE.md, pages 21-23.
#ifdef AMPLIFIRE_LINK

#include "amplifire_pages.h"
#include "amplifire_link.h"
#include "confirm.h"
#include "nextion_main.h"
#include "ui.h"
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

enum Screen : uint8_t { SCREEN_NONE, SCREEN_AMP, SCREEN_PARAM, SCREEN_LIST };
enum Dirty : uint8_t {
  DRAW_AMP = 1,     // amp: header, what shows, the preset, the chain
  DRAW_ON = 2,      // amp: which blocks are on
  DRAW_PARAM = 4,   // ampParam: everything
  DRAW_VALUES = 8,  // ampParam: the values only
  DRAW_LIST = 16,   // ampList
};
enum ListMode : uint8_t { LIST_LOAD, LIST_STORE, LIST_ENUM, LIST_CAB, LIST_NAM };
enum SlotKind : int8_t { NOT_A_SLOT = -1, SLOT_CAB = 0, SLOT_NAM = 1 };

bool started = false;
Screen screen = SCREEN_NONE;
uint8_t dirty = 0;
bool backToAmp = false; // the link went down under ampParam or ampList
// Every refresh starts a new generation: replies to an older one are late.
uint16_t generation = 0;

// ---- the chain ---------------------------------------------------------
uint8_t chain[afp::kBlockCount]; // the blocks that are no part of another
uint8_t chainCount = 0;
uint8_t chainPage = 0;
int16_t onParam[afp::kBlockCount]; // its "on" switch, -1 for none
int8_t blockOn[afp::kBlockCount];  // -1 unknown
char presetName[NAME_LEN + 1] = "";

// ---- one block's parameters ----------------------------------------------
uint8_t paramBlock = 0;
uint16_t rangeLo = 0, rangeHi = 0;
int16_t values[RANGE];
bool valuesKnown = false;
uint16_t rows[RANGE];
bool rowIsPart[RANGE];
uint16_t rowCount = 0, rowSel = 0, rowTop = 0;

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

void formatValue(uint16_t index, int16_t raw, char *out, size_t size) {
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
      strlcpy(out, p.values[raw], size);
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

int16_t valueOf(uint16_t index) {
  return index >= rangeLo && index < rangeHi ? values[index - rangeLo] : 0;
}

// ---- the chain -----------------------------------------------------------
void buildChain() {
  chainCount = 0;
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
    if (block.of == b) {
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
  if (amplifireConnected()) {
    amplifireRequest(afp::OP_NAME_GET, nullptr, 0, onName, tagged(0));
  }
}

// ---- SET, one at a time -----------------------------------------------------
void onSet(void *, const amp::Reply &reply);

void sendSet(uint16_t index, int16_t value) {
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
  if (index >= rangeLo && index < rangeHi) {
    values[index - rangeLo] = value;
  }
  for (uint8_t b = 0; b < afp::kBlockCount; b++) {
    if (onParam[b] == index) {
      blockOn[b] = value ? 1 : 0;
    }
  }
}

// SET answers with the value the parameter has now (held to its range):
// shown, unless a newer value waits to be sent.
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
bool isWhenParam(uint16_t index) {
  for (uint8_t c = 0; c < afp::kBlockCount; c++) {
    if (afp::kBlocks[c].of == paramBlock && afp::kBlocks[c].whenParam == index) {
      return true;
    }
  }
  return false;
}

// The block's own parameters, then those of its parts that apply: a part
// for one drive model shows only while that model is chosen.
void buildRows() {
  rowCount = 0;
  for (uint8_t c = 0; c < afp::kBlockCount; c++) {
    const afp::Block &block = afp::kBlocks[c];
    if (block.of != paramBlock) {
      continue;
    }
    if (c != paramBlock && block.whenParam >= 0 &&
        valueOf(block.whenParam) != block.whenValue) {
      continue;
    }
    for (uint16_t i = block.first; i < block.first + block.count; i++) {
      if (i >= rangeLo && i < rangeHi && rowCount < RANGE) {
        rowIsPart[rowCount] = c != paramBlock;
        rows[rowCount++] = i;
      }
    }
  }
  if (rowSel >= rowCount) {
    rowSel = rowCount ? rowCount - 1 : 0;
  }
  rowTop = rowSel - rowSel % ROWS;
}

void fetchValues(uint16_t from);

void onValues(void *ctx, const amp::Reply &reply) {
  uint8_t chunk;
  if (!current(ctx, chunk) || reply.result != 0) {
    return;
  }
  const uint16_t from = chunk * GETN_MAX;
  for (uint8_t i = 0; i + 1 < reply.len && from + i / 2 < rangeHi - rangeLo; i += 2) {
    values[from + i / 2] = (int16_t)word(reply.data + i);
  }
  fetchValues(from + GETN_MAX);
}

// The whole range, 29 values a request.
void fetchValues(uint16_t from) {
  const uint16_t size = rangeHi - rangeLo;
  if (from >= size) {
    valuesKnown = true;
    buildRows();
    dirty |= DRAW_PARAM;
    return;
  }
  const uint8_t n = size - from < GETN_MAX ? size - from : GETN_MAX;
  amplifireGetN(rangeLo + from, n, onValues, tagged(from / GETN_MAX));
}

void refreshParam() {
  generation++;
  valuesKnown = false;
  const afp::Block &block = afp::kBlocks[paramBlock];
  rangeLo = block.first;
  rangeHi = block.first + block.count;
  for (uint8_t c = 0; c < afp::kBlockCount; c++) {
    const afp::Block &part = afp::kBlocks[c];
    if (part.of == paramBlock && part.first + part.count > rangeHi) {
      rangeHi = part.first + part.count;
    }
  }
  if (rangeHi - rangeLo > RANGE) {
    rangeHi = rangeLo + RANGE;
  }
  dirty |= DRAW_PARAM;
  fetchValues(0);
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

void changeSelected(int16_t value) {
  if (!valuesKnown || rowSel >= rowCount) {
    return;
  }
  const uint16_t index = rows[rowSel];
  if (value == valueOf(index)) {
    return;
  }
  storeValue(index, value);
  sendSet(index, value);
  if (isWhenParam(index)) {
    buildRows();
    dirty |= DRAW_PARAM;
  } else {
    dirty |= DRAW_VALUES;
  }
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
  itemsKnown = listMode == LIST_ENUM;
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

void onLoaded(void *, const amp::Reply &) { refreshAmp(); }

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
      snprintf(detail, sizeof(detail), "Over %03u %s.", at, escaped);
    } else {
      snprintf(detail, sizeof(detail), "Into %03u, an empty slot.", at);
    }
    askConfirm("Store preset?", detail, storeYes, nullptr, AMP_PAGE);
    return;
  }
  case LIST_ENUM:
  case LIST_CAB:
  case LIST_NAM:
    storeValue(listParam, at);
    sendSet(listParam, at);
    if (isWhenParam(listParam)) {
      buildRows();
    }
    showPage(AMP_PARAM_PAGE);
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
  sendText("topF0", state);
  sendText("topF1", firmware);
  const bool presets = amplifireConnected();
  const bool blocks = amplifireSchemaMatches();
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
      snprintf(number, sizeof(number), "%03d", preset);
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

void drawOn() {
  if (!amplifireSchemaMatches()) {
    return;
  }
  for (uint8_t s = 0; s < SLOTS; s++) {
    const int16_t block = slotBlock(s);
    const bool on = block >= 0 && blockOn[block] == 1;
    if (block >= 0 || isMore(s)) {
      picture("bk%d", s, on ? PIC_GEN_AMP_SHEET_LIT : PIC_GEN_AMP_SHEET_NORMAL);
    }
  }
}

void drawParamValues() {
  char text[TEXT + 1];
  for (uint8_t r = 0; r < ROWS; r++) {
    const uint16_t at = rowTop + r;
    if (valuesKnown && at < rowCount) {
      formatValue(rows[at], valueOf(rows[at]), text, sizeof(text));
      sendTextN("v%d", r, text);
    }
  }
  text[0] = '\0';
  if (valuesKnown && rowSel < rowCount) {
    formatValue(rows[rowSel], valueOf(rows[rowSel]), text, sizeof(text));
  }
  sendText("valT", text);
}

void drawParam() {
  char text[TEXT + 1];
  strlcpy(text, afp::kBlocks[paramBlock].name, sizeof(text));
  upper(text);
  sendText("topF0", text);
  const uint16_t pages = rowCount ? (rowCount + ROWS - 1) / ROWS : 1;
  snprintf(text, sizeof(text), "%u/%u", rowTop / ROWS + 1, pages);
  sendText("topF1", valuesKnown ? text : "");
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
    strlcpy(text, "PRESET", sizeof(text));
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
  if (listMode == LIST_LOAD || listMode == LIST_STORE) {
    snprintf(text, sizeof(text), "%03u-%03u", listFirst, last);
  } else if (listMode == LIST_ENUM) {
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
    } else {
      const char *name = itemState[k] == afp::SLOT_OK ? itemName[k] : itemState[k] == afp::SLOT_EMPTY ? "-" : "?";
      snprintf(text, sizeof(text), listMode == LIST_CAB || listMode == LIST_NAM ? "%02u %s" : "%03u %s", at, name);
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
void onLinkState(amp::LinkState) {
  if (screen == SCREEN_AMP) {
    chainPage = 0;
    refreshAmp();
  } else if (screen != SCREEN_NONE && !amplifireSchemaMatches()) {
    backToAmp = true;
  }
}

void onPedalEvent(void *, uint8_t kind, uint16_t index, int16_t value) {
  if (kind == afp::EV_PARAM) {
    storeValue(index, value);
    if (screen == SCREEN_AMP) {
      dirty |= DRAW_ON;
    } else if (screen == SCREEN_PARAM && index >= rangeLo && index < rangeHi) {
      if (isWhenParam(index)) {
        buildRows();
        dirty |= DRAW_PARAM;
      } else {
        dirty |= DRAW_VALUES;
      }
    }
  } else if (kind == afp::EV_PRESET) {
    // A load changes the values without an event for each.
    if (screen == SCREEN_AMP) {
      refreshAmp();
    } else if (screen == SCREEN_PARAM) {
      refreshParam();
    } else if (screen == SCREEN_LIST && listMode == LIST_LOAD) {
      listChosen = value;
      dirty |= DRAW_LIST;
    }
  }
}

// ---- touches ----------------------------------------------------------------------------
void onAmpTouch(uint8_t id, bool pressed) {
  if (pressed) {
    return;
  }
  const uint16_t presets = amplifireClient().hasInfo() ? amplifireClient().info().presets : afp::kPresetCount;
  const int16_t preset = amplifirePreset();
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

void onParamTouch(uint8_t id, bool pressed) {
  const bool fine = id == AMP_PARAM_FINE_M || id == AMP_PARAM_FINE_P;
  const bool large = id == AMP_PARAM_BIG_M || id == AMP_PARAM_BIG_P;
  if (fine || large) {
    if (!pressed || !valuesKnown || rowSel >= rowCount) {
      return;
    }
    const int dir = id == AMP_PARAM_FINE_P || id == AMP_PARAM_BIG_P ? 1 : -1;
    const uint16_t index = rows[rowSel];
    changeSelected(stepped(index, valueOf(index), dir, large));
    repeatTouch();
    return;
  }
  if (pressed) {
    return;
  }
  switch (id) {
  case AMP_PARAM_UP_B:
    if (rowTop >= ROWS) {
      rowTop -= ROWS;
      rowSel = rowTop;
      dirty |= DRAW_PARAM;
    }
    return;
  case AMP_PARAM_DOWN_B:
    if (rowTop + ROWS < rowCount) {
      rowTop += ROWS;
      rowSel = rowTop;
      dirty |= DRAW_PARAM;
    }
    return;
  case AMP_PARAM_VAL_T: {
    if (!valuesKnown || rowSel >= rowCount) {
      return;
    }
    const uint16_t index = rows[rowSel];
    const SlotKind kind = slotKindOf(index);
    if (kind != NOT_A_SLOT) {
      openList(kind == SLOT_CAB ? LIST_CAB : LIST_NAM, AMP_PARAM_PAGE, index);
    } else if (afp::kParams[index].type == afp::Type::Enum) {
      openList(LIST_ENUM, AMP_PARAM_PAGE, index);
    } else if (afp::kParams[index].type == afp::Type::Switch) {
      changeSelected(valueOf(index) ? 0 : 1);
    }
    return;
  }
  }
  // A row: its name or its value, through the touch part of either.
  for (uint8_t r = 0; r < ROWS; r++) {
    if (id == AMP_PARAM_N0_H + PART * r || id == AMP_PARAM_V0_H + PART * r) {
      if (rowTop + r < rowCount) {
        rowSel = rowTop + r;
        dirty |= DRAW_PARAM;
      }
      return;
    }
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
    showPage(listFrom);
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
    buildChain();
    amplifireListen(onLinkState, onPedalEvent, nullptr);
  }
}

} // namespace

// ---- from the dispatch and loop() ----------------------------------------------------------
void processAmplifirePages() {
  start();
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
    if (previous != AMP_PARAM_PAGE && previous != AMP_LIST_PAGE &&
        previous != KEYBD_A_PAGE && previous != CONFIRM_PAGE) {
      chainPage = 0;
    }
    refreshAmp();
    break;
  case AMP_PARAM_PAGE:
    if (!amplifireSchemaMatches()) {
      showPage(AMP_PAGE);
      return;
    }
    screen = SCREEN_PARAM;
    refreshParam();
    break;
  case AMP_LIST_PAGE:
    if (!amplifireConnected()) {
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

#endif // AMPLIFIRE_LINK
