#include "quick_save.h"
#include "confirm.h"
#include "links.h"
#include "nextion_main.h"
#include "pedal_state.h"
#include "presets.h"
#include "rack.h"
#include "storage.h"
#include "ui.h"

// The preset a question was about: the answer counts only for it.
uint8_t askedPreset = 0;
// The page Save was asked for on (main, perfLoops or perfUser): a question
// goes back to it.
uint8_t savePage = MAIN_PAGE;

static bool runQuickSave(bool sceneConfirmed, bool rackConfirmed);

static void onSaveConfirmed() {
  if (pedalState.activePreset == askedPreset) {
    runQuickSave(true, true);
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

static bool isRackLink(Link link, uint8_t rackPreset) {
  return link.type == LINK_RACK && link.target == rackPreset;
}

// What else changes with this rack preset: the other presets that have a
// Rack message for it or are linked to it, and the slots of the user views
// that point to it.
static uint8_t countRackPresetUsers(uint8_t rackPreset, uint8_t except) {
  uint8_t count = 0;
  for (uint8_t index = 0; index < PRESET_COUNT; index++) {
    if (index != except && (isRackLink(presetLink(index), rackPreset) ||
                            hasRackMessage(index, rackPreset))) {
      count++;
    }
  }
  for (uint8_t view = 0; view < VIEW_COUNT; view++) {
    for (uint8_t slot = 0; slot < VIEW_SLOTS; slot++) {
      if (isRackLink(viewSlot(view, slot), rackPreset)) {
        count++;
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
  askConfirm(title, "All 8 messages are in use.", nullptr, nullptr, savePage);
}

static void askFullScene(uint8_t index) {
  char label[PRESET_LABEL_SIZE];
  char detail[48];
  presetLabel(index, label);
  snprintf(detail, sizeof(detail), "%s will set all 9 loops on or off.", label);
  askedPreset = index;
  askConfirm("Save as a full scene?", detail, onSaveConfirmed, nullptr,
             savePage);
}

static void askSharedRackPreset(uint8_t index, uint8_t rackPreset,
                                uint8_t users) {
  char title[32];
  char detail[32];
  snprintf(title, sizeof(title), "Save rack preset %03d?", rackPreset);
  snprintf(detail, sizeof(detail), "Also changes %d preset%s", users,
           users == 1 ? "" : "s");
  askedPreset = index;
  askConfirm(title, detail, onSaveConfirmed, nullptr, savePage);
}

// Writes the live loops into the active scene, as on or off: all 9, but for
// those an On/Off preset that is on holds, which keep their entry. The
// target is, in this order: the first Loops message with action Press, the
// rack preset of the first Rack message with action Press, a new Loops
// message in the first free slot. Two things are asked first, unless
// confirmed already: a Loops message that kept or toggled a loop becoming a
// full scene, and a rack preset that others use too. Returns whether it
// saved.
static bool runQuickSave(bool sceneConfirmed, bool rackConfirmed) {
  if (!canQuickSave() || !dirtyLoops()) {
    return false;
  }
  uint8_t index = pedalState.activePreset;
  ControllerPreset *preset = &currentBank.presets[index % PRESETS_PER_BANK];
  uint16_t loops = ALL_LOOPS & ~ownedLoops();

  int8_t slot = findMessage(preset, TCCC);
  if (slot >= 0) {
    Message *message = &preset->messages[slot];
    if (!sceneConfirmed && !isFullScene(message->loops)) {
      askFullScene(index);
      return false;
    }
    writeLiveLoops(message->loops, loops);
    writeControllerPreset(index, preset);
    onQuickSaved();
    return true;
  }

  slot = findMessage(preset, TCPC);
  if (slot >= 0) {
    uint8_t rackPreset = preset->messages[slot].rackPreset;
    uint8_t users = countRackPresetUsers(rackPreset, index);
    if (!rackConfirmed && users) {
      askSharedRackPreset(index, rackPreset, users);
      return false;
    }
    RackPreset rack;
    readRackPreset(rackPreset, &rack);
    writeLiveLoops(rack.loops, loops);
    writeRackPreset(rackPreset, &rack);
    onQuickSaved();
    return true;
  }

  slot = findFreeMessage(preset);
  if (slot < 0) {
    askNoFreeMessage(index);
    return false;
  }
  Message *message = &preset->messages[slot];
  *message = Message();
  message->type = TCCC;
  message->action = PRESS;
  writeLiveLoops(message->loops, loops);
  writeControllerPreset(index, preset);
  onQuickSaved();
  return true;
}

// Messages that wait for a Delay go out first, so that the loops saved are
// those of the whole fire.
void quickSave() {
  flushFires();
  savePage = nextionPage;
  runQuickSave(false, false);
}

// The hold is the Yes to a full scene. A rack preset that others use is
// still asked about, on the confirm page.
bool quickSaveByFoot() {
  flushFires();
  savePage = nextionPage;
  return runQuickSave(true, false);
}
