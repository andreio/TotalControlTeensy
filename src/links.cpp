#include "links.h"
#include "amplifire_params.h"
#include "flow.h"
#include "looper.h"
#include "nam_actions.h"
#include "nextion_fonts.h"
#include "pedal_state.h"
#include "perf_pages.h"
#include "presets.h"
#include "rack.h"
#include "storage.h"
#include "tap.h"
#include "tile_text.h"
#include "ui.h"
#include <ctype.h>

// View 1 on a pedal without views: song parts over loops, for every bank.
const uint8_t DEFAULT_VIEW_PRESETS = 4;
// A function as the assign page names it, in the order of VIEW_FUNCTION.
static const char *const FUNCTION_NAMES[VIEW_FUNCTION_COUNT] = {
    "BANK DOWN", "BANK UP", "NEXT VIEW", "TAP TEMPO", "SAVE"};
// The same for the NAMplifire's, in the order of NAM_FUNCTION (14
// characters at most), and on their tiles (two lines: `\r` between them).
static const char *const NAM_FUNCTION_NAMES[NAM_FUNCTION_COUNT] = {
    "PRESET DOWN", "PRESET UP",   "LOOP",      "LOOP STOP",
    "RESTART+DUB", "LOOP UNDO",   "LOOP CLEAR"};
static const char *const NAM_FUNCTION_TILES[NAM_FUNCTION_COUNT] = {
    "PRESET -",       "PRESET +",     "LOOP",         "LOOP\\rSTOP",
    "RESTART\\r+DUB", "LOOP\\rUNDO", "LOOP\\rCLEAR"};

static Link presetLinks[PRESET_COUNT];
static View views[STORED_VIEWS];

const char *namFunctionName(uint8_t function) {
  return function < NAM_FUNCTION_COUNT ? NAM_FUNCTION_NAMES[function] : "-";
}

uint8_t linkTargetCount(uint8_t type) {
  switch (type) {
  case LINK_LOOP:
    return RACK_LOOP_COUNT;
  case LINK_RACK:
    return RACK_PRESET_COUNT;
  case LINK_PRESET:
    return PRESET_COUNT;
  case LINK_BANK_PRESET:
    return PRESETS_PER_BANK;
  case LINK_FUNCTION:
    return VIEW_FUNCTION_COUNT;
  case LINK_NAM_BLOCK:
    return afp::kBlockCount;
  case LINK_NAM_PRESET:
    return afp::kPresetCount;
  case LINK_NAM_FUNCTION:
    return NAM_FUNCTION_COUNT;
  }
  return 0;
}

// Keeps a link that can't be right from reaching the rest of the firmware:
// it is no link then. `lastType` is the last type its place allows. A
// NAMplifire block has an "on" parameter. Only a loop, a rack preset or a
// NAMplifire block can be momentary.
static Link checkLink(Link link, uint8_t lastType) {
  if (link.type > lastType || link.target >= linkTargetCount(link.type)) {
    return Link();
  }
  if (link.type == LINK_NAM_BLOCK && namOnParam(link.target) < 0) {
    return Link();
  }
  if (link.type != LINK_LOOP && link.type != LINK_RACK &&
      link.type != LINK_NAM_BLOCK) {
    link.momentary = 0;
  }
  link.unused = 0;
  return link;
}

// A slot of a view, as checkLink has it. The Looper view's slots are
// switches 2-4, each a NAMplifire block or preset; its other switches are
// fixed (looper.h) and keep no slot.
static Link checkSlot(uint8_t view, uint8_t slot, Link link) {
  if (view == LOOPER_VIEW &&
      (!isLooperSlot(slot) ||
       (link.type != LINK_NAM_BLOCK && link.type != LINK_NAM_PRESET))) {
    return Link();
  }
  return checkLink(link, LINK_NAM_FUNCTION);
}

Link linkOfBytes(uint8_t type, uint8_t target) {
  Link link;
  uint8_t kind = type & ~LINK_MOMENTARY;
  if (kind > LINK_NAM_FUNCTION) {
    return link;
  }
  link.type = kind;
  link.momentary = (type & LINK_MOMENTARY) != 0;
  link.target = target;
  return link;
}

uint8_t linkTypeByte(Link link) {
  return link.type | (link.momentary ? LINK_MOMENTARY : 0);
}

static void clearPresetLinks() {
  for (uint8_t i = 0; i < PRESET_COUNT; i++) {
    presetLinks[i] = Link();
  }
  writePresetLinks(presetLinks);
}

// View 1, empty Views 2 and 3, the NAMplifire view as it starts, and empty
// Looper slots.
static void setDefaultViews() {
  for (uint8_t view = 0; view < STORED_VIEWS; view++) {
    for (uint8_t slot = 0; slot < VIEW_SLOTS; slot++) {
      views[view][slot] = Link();
    }
  }
  for (uint8_t slot = 0; slot < VIEW_SLOTS; slot++) {
    bool preset = slot < DEFAULT_VIEW_PRESETS;
    views[0][slot].type = preset ? LINK_BANK_PRESET : LINK_LOOP;
    views[0][slot].target = preset ? slot : slot - DEFAULT_VIEW_PRESETS;
  }
  namDefaultView(views[NAM_VIEW]);
  writeViews(views);
}

void loadLinks() {
  if (!readPresetLinks(presetLinks)) {
    clearPresetLinks();
  }
  if (!readViews(views)) {
    setDefaultViews();
  }
  for (uint8_t i = 0; i < PRESET_COUNT; i++) {
    presetLinks[i] = checkLink(presetLinks[i], LINK_RACK);
  }
  for (uint8_t view = 0; view < STORED_VIEWS; view++) {
    for (uint8_t slot = 0; slot < VIEW_SLOTS; slot++) {
      views[view][slot] = checkSlot(view, slot, views[view][slot]);
    }
  }
}

void clearLinks() {
  clearPresetLinks();
  setDefaultViews();
}

// Preset links

Link presetLink(uint8_t index) {
  return index < PRESET_COUNT ? presetLinks[index] : Link();
}

bool isPresetLinked(uint8_t index) {
  return presetLink(index).type != LINK_NONE;
}

void setPresetLink(uint8_t index, Link link) {
  if (index >= PRESET_COUNT) {
    return;
  }
  presetLinks[index] = checkLink(link, LINK_RACK);
  writePresetLink(index, &presetLinks[index]);
}

// User views

Link viewSlot(uint8_t view, uint8_t slot) {
  return view < STORED_VIEWS && slot < VIEW_SLOTS ? views[view][slot] : Link();
}

void setViewSlot(uint8_t view, uint8_t slot, Link link) {
  if (view >= STORED_VIEWS || slot >= VIEW_SLOTS) {
    return;
  }
  views[view][slot] = checkSlot(view, slot, link);
  writeView(view, views[view]);
}

void setView(uint8_t view, const View slots) {
  if (view >= STORED_VIEWS) {
    return;
  }
  for (uint8_t slot = 0; slot < VIEW_SLOTS; slot++) {
    views[view][slot] = checkSlot(view, slot, slots[slot]);
  }
  writeView(view, views[view]);
}

// Targets

Link resolveLink(Link link) {
  if (link.type == LINK_BANK_PRESET) {
    link.type = LINK_PRESET;
    link.target = currentBank.index * PRESETS_PER_BANK + link.target;
  }
  return link;
}

bool isLinkOn(Link link) {
  link = resolveLink(link);
  switch (link.type) {
  case LINK_LOOP:
    return pedalState.loops & (1 << link.target);
  case LINK_RACK:
    return pedalState.rackToggle == link.target + 1;
  case LINK_PRESET:
    return isPresetLit(link.target);
  case LINK_NAM_BLOCK:
    return namBlockOn(link.target) == 1;
  case LINK_NAM_PRESET:
    return namPreset() == link.target;
  }
  return false;
}

// "3 DRIVE", "S1 CLEAN": the loop as the rack numbers it, and its name. A
// loop without a name is "L3" or "S1".
static void loopTargetText(uint8_t index, char *text) {
  PresetName name = {};
  readRackLoopName(index, name);
  if (!name[0]) {
    readLoopName(index, name);
    strlcpy(text, name, LINK_TEXT_SIZE);
  } else if (index < RACK_LOOPS) {
    snprintf(text, LINK_TEXT_SIZE, "%d %.8s", index + 1, name);
  } else {
    snprintf(text, LINK_TEXT_SIZE, "S%d %.8s", index - RACK_LOOPS + 1, name);
  }
}

void linkTargetText(Link link, char *text) {
  PresetName name = {};
  char label[PRESET_LABEL_SIZE];
  switch (link.type) {
  case LINK_LOOP:
    loopTargetText(link.target, text);
    return;
  case LINK_RACK:
    readRackPresetName(link.target, name);
    if (name[0]) {
      snprintf(text, LINK_TEXT_SIZE, "%03d %.8s", link.target, name);
    } else {
      snprintf(text, LINK_TEXT_SIZE, "%03d", link.target);
    }
    return;
  case LINK_PRESET:
    readControllerPresetName(link.target, name);
    presetLabel(link.target, label);
    snprintf(text, LINK_TEXT_SIZE, "%s %.8s", label, name);
    return;
  // The letter, and the name it has in the bank shown now.
  case LINK_BANK_PRESET:
    snprintf(text, LINK_TEXT_SIZE, "%c %.8s", 'A' + link.target,
             currentBank.presets[link.target].presetName);
    return;
  case LINK_FUNCTION:
    strlcpy(text, FUNCTION_NAMES[link.target], LINK_TEXT_SIZE);
    return;
  case LINK_NAM_BLOCK:
    namBlockLabel(link.target, text, LINK_TEXT_SIZE);
    return;
  case LINK_NAM_PRESET: {
    char pedalName[afp::kNameLen + 1];
    if (namPresetName(link.target, pedalName) && pedalName[0]) {
      snprintf(text, LINK_TEXT_SIZE, "%03d %.10s", link.target + 1, pedalName);
    } else {
      snprintf(text, LINK_TEXT_SIZE, "%03d", link.target + 1);
    }
    return;
  }
  case LINK_NAM_FUNCTION:
    strlcpy(text, NAM_FUNCTION_NAMES[link.target], LINK_TEXT_SIZE);
    return;
  }
  strlcpy(text, "-", LINK_TEXT_SIZE);
}

// SAVE, and under it the preset Quick Save would write to ("B04 A"). The
// display reads the two characters `\r` in a text as a line break; they are
// written here and not escaped, as nothing of this text comes from a name.
static void saveTileText(char *text) {
  char label[PRESET_LABEL_SIZE];
  if (canQuickSave() && dirtyLoops()) {
    presetLabel(pedalState.activePreset, label);
    snprintf(text, NAME_TEXT_SIZE, "SAVE\\r%s", label);
  } else {
    strlcpy(text, "SAVE", NAME_TEXT_SIZE);
  }
}

// "BANK -", "BANK +", the view a swap goes to ("PRESETS", "VIEW 2"), the
// tempo ("TAP 120"), and what Save would write to.
static void functionTileText(uint8_t function, char *text) {
  switch (function) {
  case FUNCTION_BANK_DOWN:
    strlcpy(text, "BANK -", NAME_TEXT_SIZE);
    break;
  case FUNCTION_BANK_UP:
    strlcpy(text, "BANK +", NAME_TEXT_SIZE);
    break;
  case FUNCTION_NEXT_VIEW:
    strlcpy(text, flowLength() < 2 ? "SET UP" : footswitchModeLabel(nextFlowMode()),
            NAME_TEXT_SIZE);
    break;
  case FUNCTION_TAP:
    snprintf(text, NAME_TEXT_SIZE, "TAP %d", beatsPerMinute());
    break;
  case FUNCTION_SAVE:
    saveTileText(text);
    break;
  }
}

static void upperText(char *text) {
  for (; *text; text++) {
    *text = toupper((unsigned char)*text);
  }
}

// A NAMplifire block in capitals: its short name when that fits the tile in
// a font larger than the smallest, else the name on the pedal's own
// display ("NOISE GATE", "TS").
void namBlockLabel(uint8_t block, char *text, size_t size) {
  if (block >= afp::kBlockCount) {
    strlcpy(text, "-", size);
    return;
  }
  char label[afp::kShortLen + 1];
  strlcpy(label, afp::kBlocks[block].shortName, sizeof(label));
  upperText(label);
  if (fitFont(label, FIT_VIEW_TILE_W, FIT_VIEW_TILE_H, FIT_VIEW_LINE_H) ==
      FIT_FONTS[0].id) {
    strlcpy(label, afp::kBlocks[block].lcd, sizeof(label));
    upperText(label);
  }
  strlcpy(text, label, size);
}

// "012 CLEAN": the pedal's preset as it numbers them, 1-128, and its name
// once it is known, escaped as far as the tile holds.
static void namPresetTileText(uint8_t preset, char *text) {
  char pedalName[afp::kNameLen + 1];
  snprintf(text, NAME_TEXT_SIZE, "%03d", preset + 1);
  if (!namPresetName(preset, pedalName) || !pedalName[0]) {
    return;
  }
  size_t length = strlen(text);
  text[length++] = ' ';
  for (const char *c = pedalName; *c; c++) {
    bool escaped = *c == '"' || *c == '\\';
    if (length + (escaped ? 2 : 1) >= NAME_TEXT_SIZE) {
      break;
    }
    if (escaped) {
      text[length++] = '\\';
    }
    text[length++] = *c >= 0x20 && *c <= 0x7e ? *c : '?';
  }
  text[length] = '\0';
}

// Tiles

void presetTile(uint8_t index, Tile *tile) {
  Link link = presetLink(index);
  if (link.type != LINK_NONE) {
    linkTile(link, tile);
    return;
  }
  ControllerPreset preset;
  readPreset(index, &preset);
  // An On/Off preset that is on shows its toggle name, when it has one.
  bool toggled = isPresetOn(index) && preset.toggleName[0];
  escapeName(toggled ? preset.toggleName : preset.presetName, tile->text);
  tile->kind = LINK_NONE;
  tile->lit = isPresetLit(index);
}

// A rack preset without a name shows its number.
void linkTile(Link link, Tile *tile) {
  PresetName name = {};
  link = resolveLink(link);
  tile->text[0] = '\0';
  tile->kind = LINK_NONE;
  tile->lit = isLinkOn(link);
  switch (link.type) {
  case LINK_LOOP:
    readLoopName(link.target, name);
    escapeName(name, tile->text);
    tile->kind = LINK_LOOP;
    break;
  case LINK_RACK:
    readRackPresetName(link.target, name);
    escapeName(name, tile->text);
    if (!tile->text[0]) {
      snprintf(tile->text, NAME_TEXT_SIZE, "%03d", link.target);
    }
    tile->kind = LINK_RACK;
    break;
  // A preset's own link is never a preset: this goes one level deep.
  case LINK_PRESET:
    presetTile(link.target, tile);
    break;
  case LINK_FUNCTION:
    functionTileText(link.target, tile->text);
    break;
  case LINK_NAM_BLOCK:
    namBlockLabel(link.target, tile->text, NAME_TEXT_SIZE);
    tile->kind = LINK_NAM_BLOCK;
    break;
  case LINK_NAM_PRESET:
    namPresetTileText(link.target, tile->text);
    tile->kind = LINK_NAM_PRESET;
    break;
  case LINK_NAM_FUNCTION:
    strlcpy(tile->text, NAM_FUNCTION_TILES[link.target], NAME_TEXT_SIZE);
    tile->kind = LINK_NAM_FUNCTION;
    break;
  }
}
