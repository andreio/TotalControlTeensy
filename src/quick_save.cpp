#include "quick_save.h"
#include "confirm.h"
#include "nextion_main.h"
#include "pedal_state.h"
#include "presets.h"
#include "rack.h"
#include "storage.h"
#include "ui.h"

// The preset a question was about: the answer counts only for it.
uint8_t askedPreset = 0;

static void runQuickSave(bool confirmed);

static void onSaveConfirmed() {
  if (pedalState.activePreset == askedPreset) {
    runQuickSave(true);
  }
}

static int8_t findMessage(const ControllerPreset *preset, MSG_TYPE type) {
  for (uint8_t i = 0; i < 8; i++) {
    const Message *message = &preset->messages[i];
    if (message->type == type && message->action == PRESS) {
      return i;
    }
  }
  return -1;
}

// A Tap message has no type but is not free.
static int8_t findFreeMessage(const ControllerPreset *preset) {
  for (uint8_t i = 0; i < 8; i++) {
    const Message *message = &preset->messages[i];
    if (message->type == NONE_TYPE && message->action != TAP) {
      return i;
    }
  }
  return -1;
}

static bool isFullScene(const Loops loops) {
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    if (loops[i] != SET && loops[i] != UNSET) {
      return false;
    }
  }
  return true;
}

// The other presets whose rack preset message points to this rack preset.
static uint8_t countRackPresetUsers(uint8_t rackPreset, uint8_t except) {
  uint8_t count = 0;
  for (uint8_t index = 0; index < PRESET_COUNT; index++) {
    if (index == except) {
      continue;
    }
    ControllerPreset preset;
    readControllerPreset(index, &preset);
    for (uint8_t i = 0; i < 8; i++) {
      const Message *message = &preset.messages[i];
      if (message->type == TCPC && message->rackPreset == rackPreset) {
        count++;
        break;
      }
    }
  }
  return count;
}

static void writeLiveLoops(Loops loops, uint16_t which) {
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    if (which & (1 << i)) {
      loops[i] = pedalState.loops & (1 << i) ? SET : UNSET;
    }
  }
}

static void askNoFreeMessage(uint8_t index) {
  char label[PRESET_LABEL_SIZE];
  char title[32];
  presetLabel(index, label);
  snprintf(title, sizeof(title), "No free message on %s", label);
  askConfirm(title, "All 8 messages are in use.", nullptr, nullptr, MAIN_PAGE);
}

static void askFullScene(uint8_t index) {
  char label[PRESET_LABEL_SIZE];
  char detail[48];
  presetLabel(index, label);
  snprintf(detail, sizeof(detail), "%s will set all 9 loops on or off.", label);
  askedPreset = index;
  askConfirm("Save as a full scene?", detail, onSaveConfirmed, nullptr,
             MAIN_PAGE);
}

static void askSharedRackPreset(uint8_t index, uint8_t rackPreset,
                                uint8_t users) {
  char title[32];
  char detail[32];
  snprintf(title, sizeof(title), "Save rack preset %03d?", rackPreset);
  snprintf(detail, sizeof(detail), "Also changes %d preset%s", users,
           users == 1 ? "" : "s");
  askedPreset = index;
  askConfirm(title, detail, onSaveConfirmed, nullptr, MAIN_PAGE);
}

// Scene: all 9 loops as on/off. On/Off (on): only the dirty loops; the others
// keep their entry. The target is, in this order: the first Loops message
// with action Press, the rack preset of the first Rack message with action
// Press (always all 9 loops), a new Loops message in the first free slot.
static void runQuickSave(bool confirmed) {
  if (!canQuickSave() || !dirtyLoops()) {
    return;
  }
  uint8_t index = pedalState.activePreset;
  ControllerPreset *preset = &currentBank.presets[index % PRESETS_PER_BANK];
  uint16_t loops = isOnOffPreset(index) ? dirtyLoops() : ALL_LOOPS;

  int8_t slot = findMessage(preset, TCCC);
  if (slot >= 0) {
    Message *message = &preset->messages[slot];
    if (!confirmed && !isOnOffPreset(index) && !isFullScene(message->loops)) {
      askFullScene(index);
      return;
    }
    writeLiveLoops(message->loops, loops);
    writeControllerPreset(index, preset);
    onQuickSaved();
    return;
  }

  slot = findMessage(preset, TCPC);
  if (slot >= 0) {
    uint8_t rackPreset = preset->messages[slot].rackPreset;
    uint8_t users = countRackPresetUsers(rackPreset, index);
    if (!confirmed && users) {
      askSharedRackPreset(index, rackPreset, users);
      return;
    }
    RackPreset rack;
    readRackPreset(rackPreset, &rack);
    writeLiveLoops(rack.loops, ALL_LOOPS);
    writeRackPreset(rackPreset, &rack);
    onQuickSaved();
    return;
  }

  slot = findFreeMessage(preset);
  if (slot < 0) {
    askNoFreeMessage(index);
    return;
  }
  Message *message = &preset->messages[slot];
  *message = Message();
  message->type = TCCC;
  message->action = PRESS;
  writeLiveLoops(message->loops, loops);
  writeControllerPreset(index, preset);
  onQuickSaved();
}

void quickSave() { runQuickSave(false); }
