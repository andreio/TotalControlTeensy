#include "storage.h"
#include "nam_actions.h"
#include "pedal_state.h"
#include "rack.h"
#include <Adafruit_FRAM_SPI.h>

const uint8_t FRAM_CS = 10;

// MEMORY LOCATIONS
const uint32_t CONTROLLER_PRESETS_ADDRESS = 1000;
// Beside the presets (which end at 20712): 1 options byte per preset, then
// the pedal state. STATE_FORMAT at STATE_FORMAT_ADDRESS marks the area as
// written; without it the whole area is zeroed first.
const uint32_t STATE_AREA_ADDRESS = 21000;
const uint32_t STATE_AREA_SIZE = 400;
const uint32_t PRESET_OPTIONS_ADDRESS = 21000;
const uint32_t STATE_FORMAT_ADDRESS = 21128;
const uint32_t PEDAL_STATE_ADDRESS = 21200;
const uint32_t STATE_FORMAT = 0x31534354; // "TCS1"
const uint32_t SETTINGS_ADDRESS = 22000;
// In what was free until the links and user views came: two tables, each
// behind its format marker. A table without its marker was never written (a
// pedal that comes from an older firmware).
// The preset links: 2 bytes per preset (type, target), 23004-23259.
const uint32_t PRESET_LINKS_FORMAT_ADDRESS = 23000;
const uint32_t PRESET_LINKS_ADDRESS = 23004;
const uint32_t PRESET_LINKS_FORMAT = 0x314b4c54; // "TLK1"
// The views: 5 views of 8 slots of 2 bytes (type, target), 23504-23583:
// Views 1-3, the NAMplifire view, then the Looper view's slots (23568-23583).
// "TVW1" marked the 3 views of the firmware before the NAMplifire view,
// 23504-23551; "TVW2" the four of firmware 1.4, whose NAMplifire blocks are
// numbered as the NAMplifire's table 1.4 does; "TVW3" the same four with
// table 1.5's numbers (the Drop in front); "TVW4" those and the Looper's.
const uint32_t VIEWS_FORMAT_ADDRESS = 23500;
const uint32_t VIEWS_ADDRESS = 23504;
const uint32_t VIEWS_FORMAT = 0x34575654;         // "TVW4"
const uint32_t FOUR_VIEWS_FORMAT = 0x33575654;    // "TVW3"
const uint32_t NAM_1_4_VIEWS_FORMAT = 0x32575654; // "TVW2"
const uint32_t THREE_VIEWS_FORMAT = 0x31575654;   // "TVW1"
const uint8_t THREE_VIEWS = 3;
// The view flow: how many views (1-8), then 8 views, 23604-23612.
const uint32_t FLOW_FORMAT_ADDRESS = 23600;
const uint32_t FLOW_ADDRESS = 23604;
const uint32_t FLOW_FORMAT = 0x314c4654; // "TFL1"
const uint8_t FLOW_VIEWS = 8;
const uint32_t RACK_PRESETS_ADDRESS = 50000;
const uint32_t CONTROLLER_BANK_NAMES_ADDRESS = 60000;
const uint32_t RACK_BANK_NAMES_ADDRESS = 62000;
const uint32_t RACK_LOOP_NAMES_ADDRESS = 64000;

// The pedal state may grow, at its end, into the zeroed rest of its area.
static_assert(PEDAL_STATE_ADDRESS + sizeof(PedalState) <=
                  STATE_AREA_ADDRESS + STATE_AREA_SIZE,
              "The pedal state leaves its area");
static_assert(PRESET_LINKS_ADDRESS + sizeof(Link) * PRESET_COUNT <=
                  VIEWS_FORMAT_ADDRESS,
              "The preset links reach the user views");
static_assert(VIEWS_ADDRESS + sizeof(View) * STORED_VIEWS <= FLOW_FORMAT_ADDRESS,
              "The views reach the view flow");

static Adafruit_FRAM_SPI fram = Adafruit_FRAM_SPI(FRAM_CS);

static void readFram(uint32_t address, void *data, size_t size) {
  fram.read(address, (uint8_t *)data, size);
}

static void writeFram(uint32_t address, const void *data, size_t size) {
  fram.writeEnable(true);
  fram.write(address, (const uint8_t *)data, size);
  fram.writeEnable(false);
}

static uint32_t controllerPresetAddress(uint8_t index) {
  return CONTROLLER_PRESETS_ADDRESS + sizeof(ControllerPreset) * index;
}

static uint32_t rackPresetAddress(uint8_t index) {
  return RACK_PRESETS_ADDRESS + sizeof(RackPreset) * index;
}

static uint32_t nameAddress(uint32_t namesAddress, uint8_t index) {
  return namesAddress + sizeof(PresetName) * index;
}

// Which rack presets the Rack messages of each preset name, in RAM. Quick
// Save counts who else uses a rack preset: reading all 128 presets for that
// would stop the pedal for a moment. Bit i of rackMessages: message i is a
// Rack message, and rackTargets has its rack preset.
static uint8_t rackMessages[PRESET_COUNT] = {};
static uint8_t rackTargets[PRESET_COUNT][8] = {};

static void noteRackMessages(uint8_t index, const ControllerPreset *preset) {
  if (index >= PRESET_COUNT) {
    return;
  }
  rackMessages[index] = 0;
  for (uint8_t i = 0; i < 8; i++) {
    const Message *message = &preset->messages[i];
    if (message->type == TCPC) {
      rackMessages[index] |= 1 << i;
      rackTargets[index][i] = message->rackPreset;
    }
  }
}

void setupStorage() {
  fram.begin();
  ControllerPreset preset;
  for (uint8_t i = 0; i < PRESET_COUNT; i++) {
    readControllerPreset(i, &preset);
    noteRackMessages(i, &preset);
  }
}

// CONTROLLER PRESETS

void readControllerPreset(uint8_t index, ControllerPreset *preset) {
  readFram(controllerPresetAddress(index), preset, sizeof(ControllerPreset));
}

void writeControllerPreset(uint8_t index, const ControllerPreset *preset) {
  writeFram(controllerPresetAddress(index), preset, sizeof(ControllerPreset));
  noteRackMessages(index, preset);
}

bool hasRackMessage(uint8_t index, uint8_t rackPreset) {
  if (index >= PRESET_COUNT) {
    return false;
  }
  for (uint8_t i = 0; i < 8; i++) {
    if ((rackMessages[index] & (1 << i)) && rackTargets[index][i] == rackPreset) {
      return true;
    }
  }
  return false;
}

void readControllerBank(uint8_t bank, BankPresets presets) {
  readFram(controllerPresetAddress(bank * PRESETS_PER_BANK), presets,
           sizeof(BankPresets));
}

void readControllerPresetName(uint8_t index, PresetName name) {
  readFram(controllerPresetAddress(index) +
               offsetof(ControllerPreset, presetName),
           name, sizeof(PresetName));
}

void readControllerBankName(uint8_t bank, PresetName name) {
  readFram(nameAddress(CONTROLLER_BANK_NAMES_ADDRESS, bank), name,
           sizeof(PresetName));
}

void writeControllerBankName(uint8_t bank, const PresetName name) {
  writeFram(nameAddress(CONTROLLER_BANK_NAMES_ADDRESS, bank), name,
            sizeof(PresetName));
}

// RACK PRESETS

void readRackPreset(uint8_t index, RackPreset *preset) {
  readFram(rackPresetAddress(index), preset, sizeof(RackPreset));
}

void writeRackPreset(uint8_t index, const RackPreset *preset) {
  writeFram(rackPresetAddress(index), preset, sizeof(RackPreset));
}

void readRackPresetName(uint8_t index, PresetName name) {
  readFram(rackPresetAddress(index) + offsetof(RackPreset, presetName), name,
           sizeof(PresetName));
}

void readRackBankName(uint8_t bank, PresetName name) {
  readFram(nameAddress(RACK_BANK_NAMES_ADDRESS, bank), name,
           sizeof(PresetName));
}

void writeRackBankName(uint8_t bank, const PresetName name) {
  writeFram(nameAddress(RACK_BANK_NAMES_ADDRESS, bank), name,
            sizeof(PresetName));
}

// RACK LOOP NAMES

void readRackLoopName(uint8_t index, PresetName name) {
  readFram(nameAddress(RACK_LOOP_NAMES_ADDRESS, index), name,
           sizeof(PresetName));
}

void writeRackLoopName(uint8_t index, const PresetName name) {
  writeFram(nameAddress(RACK_LOOP_NAMES_ADDRESS, index), name,
            sizeof(PresetName));
}

void readRackLoopNames(PresetName *names) {
  readFram(RACK_LOOP_NAMES_ADDRESS, names,
           sizeof(PresetName) * RACK_LOOP_COUNT);
}

void writeRackLoopNames(const PresetName *names) {
  writeFram(RACK_LOOP_NAMES_ADDRESS, names,
            sizeof(PresetName) * RACK_LOOP_COUNT);
}

// PRESET OPTIONS AND PEDAL STATE

bool isStateAreaFormatted() {
  uint32_t format = 0;
  readFram(STATE_FORMAT_ADDRESS, &format, sizeof(format));
  return format == STATE_FORMAT;
}

void formatStateArea() {
  uint8_t zeros[STATE_AREA_SIZE] = {};
  writeFram(STATE_AREA_ADDRESS, zeros, sizeof(zeros));
  writeFram(STATE_FORMAT_ADDRESS, &STATE_FORMAT, sizeof(STATE_FORMAT));
}

void readPresetOptions(uint8_t *options) {
  readFram(PRESET_OPTIONS_ADDRESS, options, PRESET_COUNT);
}

void writePresetOptions(const uint8_t *options) {
  writeFram(PRESET_OPTIONS_ADDRESS, options, PRESET_COUNT);
}

void writePresetOption(uint8_t index, uint8_t option) {
  writeFram(PRESET_OPTIONS_ADDRESS + index, &option, sizeof(option));
}

void readPedalState(PedalState *state) {
  readFram(PEDAL_STATE_ADDRESS, state, sizeof(PedalState));
}

void writePedalState(const PedalState *state) {
  writeFram(PEDAL_STATE_ADDRESS, state, sizeof(PedalState));
}

// PRESET LINKS AND USER VIEWS

static bool hasFormat(uint32_t address, uint32_t format) {
  uint32_t stored = 0;
  readFram(address, &stored, sizeof(stored));
  return stored == format;
}

bool readPresetLinks(Link *links) {
  if (!hasFormat(PRESET_LINKS_FORMAT_ADDRESS, PRESET_LINKS_FORMAT)) {
    return false;
  }
  readFram(PRESET_LINKS_ADDRESS, links, sizeof(Link) * PRESET_COUNT);
  return true;
}

void writePresetLinks(const Link *links) {
  writeFram(PRESET_LINKS_ADDRESS, links, sizeof(Link) * PRESET_COUNT);
  writeFram(PRESET_LINKS_FORMAT_ADDRESS, &PRESET_LINKS_FORMAT,
            sizeof(PRESET_LINKS_FORMAT));
}

void writePresetLink(uint8_t index, const Link *link) {
  writeFram(PRESET_LINKS_ADDRESS + sizeof(Link) * index, link, sizeof(Link));
}

// The views of an older firmware keep every slot they had, once read in its
// own way: the 3 views of TVW1 get the NAMplifire view as it starts, the
// four of TVW2 their NAMplifire blocks renumbered (namBlocksFrom14), those of
// TVW3 nothing more. Then they are written as TVW4, with empty Looper slots
// (the FRAM there was never written before).
bool readViews(View *views) {
  if (hasFormat(VIEWS_FORMAT_ADDRESS, VIEWS_FORMAT)) {
    readFram(VIEWS_ADDRESS, views, sizeof(View) * STORED_VIEWS);
    return true;
  }
  if (hasFormat(VIEWS_FORMAT_ADDRESS, FOUR_VIEWS_FORMAT) ||
      hasFormat(VIEWS_FORMAT_ADDRESS, NAM_1_4_VIEWS_FORMAT)) {
    readFram(VIEWS_ADDRESS, views, sizeof(View) * VIEW_COUNT);
    if (hasFormat(VIEWS_FORMAT_ADDRESS, NAM_1_4_VIEWS_FORMAT)) {
      for (uint8_t view = 0; view < VIEW_COUNT; view++) {
        namBlocksFrom14(views[view]);
      }
    }
  } else if (hasFormat(VIEWS_FORMAT_ADDRESS, THREE_VIEWS_FORMAT)) {
    readFram(VIEWS_ADDRESS, views, sizeof(View) * THREE_VIEWS);
    namDefaultView(views[NAM_VIEW]);
  } else {
    return false;
  }
  for (uint8_t slot = 0; slot < VIEW_SLOTS; slot++) {
    views[LOOPER_VIEW][slot] = Link();
  }
  writeViews(views);
  return true;
}

void writeViews(const View *views) {
  writeFram(VIEWS_ADDRESS, views, sizeof(View) * STORED_VIEWS);
  writeFram(VIEWS_FORMAT_ADDRESS, &VIEWS_FORMAT, sizeof(VIEWS_FORMAT));
}

void writeView(uint8_t index, const View view) {
  writeFram(VIEWS_ADDRESS + sizeof(View) * index, view, sizeof(View));
}

bool readFlow(uint8_t *count, uint8_t *views) {
  if (!hasFormat(FLOW_FORMAT_ADDRESS, FLOW_FORMAT)) {
    return false;
  }
  readFram(FLOW_ADDRESS, count, 1);
  readFram(FLOW_ADDRESS + 1, views, FLOW_VIEWS);
  return true;
}

void writeFlow(uint8_t count, const uint8_t *views) {
  writeFram(FLOW_ADDRESS, &count, 1);
  writeFram(FLOW_ADDRESS + 1, views, FLOW_VIEWS);
  writeFram(FLOW_FORMAT_ADDRESS, &FLOW_FORMAT, sizeof(FLOW_FORMAT));
}

// SETTINGS

void readSettings(Settings *settings) {
  readFram(SETTINGS_ADDRESS, settings, sizeof(Settings));
}

void writeSettings(const Settings *settings) {
  writeFram(SETTINGS_ADDRESS, settings, sizeof(Settings));
}
