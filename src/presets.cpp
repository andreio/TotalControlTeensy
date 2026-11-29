#include "presets.h"
#include "midi_io.h"
#include "pedal_state.h"
#include "rack.h"
#include "storage.h"
#include "tap.h"
#include "ui.h"

const uint8_t TAP_CC_VALUE = 127;

void readPreset(uint8_t index, ControllerPreset *preset) {
  if (index / PRESETS_PER_BANK == currentBank.index) {
    *preset = currentBank.presets[index % PRESETS_PER_BANK];
  } else {
    readControllerPreset(index, preset);
  }
}

static void sendMessage(const Message *message) {
  switch (message->type) {
  case PC:
    if (message->omni) {
      for (uint8_t channel = 1; channel <= 16; channel++) {
        sendMidiProgramChange(message->pcNumber, channel);
      }
    } else {
      sendMidiProgramChange(message->pcNumber, message->midiChannel + 1);
    }
    break;
  case CC:
    sendMidiControlChange(message->ccNumber, message->ccValue,
                          message->midiChannel + 1);
    break;
  case TCCC:
    pedalState.loops = applyLoopToggles(pedalState.loops, message->loops);
    break;
  case TCPC: {
    RackPreset rackPreset;
    readRackPreset(message->rackPreset, &rackPreset);
    pedalState.loops = applyLoopToggles(pedalState.loops, rackPreset.loops);
    break;
  }
  case NONE_TYPE:
    break;
  }
}

// Sends the messages of one action. Returns the loops they changed.
static uint16_t fireMessages(const ControllerPreset *preset,
                             MSG_ACTION action) {
  uint16_t loops = pedalState.loops;
  for (uint8_t i = 0; i < 8; i++) {
    if (preset->messages[i].action == action) {
      sendMessage(&preset->messages[i]);
    }
  }
  return loops ^ pedalState.loops;
}

// Tap messages tap the tempo on every press, whatever their type.
static void fireTaps(const ControllerPreset *preset) {
  for (uint8_t i = 0; i < 8; i++) {
    const Message *message = &preset->messages[i];
    if (message->action == TAP) {
      updateTap();
      sendMidiControlChange(message->ccNumber, TAP_CC_VALUE,
                            message->midiChannel + 1);
    }
  }
}

static bool hasMessages(const ControllerPreset *preset, MSG_ACTION action) {
  for (uint8_t i = 0; i < 8; i++) {
    if (preset->messages[i].action == action) {
      return true;
    }
  }
  return false;
}

// The preset turns dark without sending anything: its loops stay as they are.
static void turnOffSilently(uint8_t index) {
  setPresetOn(index, false);
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    if (pedalState.loopOwners[i] == index + 1) {
      pedalState.loopOwners[i] = 0;
    }
  }
}

// An On/Off preset that is on turns dark when another preset changes one of
// the loops it changed.
static void turnOffOwners(uint16_t loops, uint8_t index) {
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    uint8_t owner = pedalState.loopOwners[i];
    if ((loops & (1 << i)) && owner && owner != index + 1) {
      turnOffSilently(owner - 1);
    }
  }
}

// The loops an On/Off preset changed go back to `before` when it turns off.
static void claimLoops(uint8_t index, uint16_t loops, uint16_t before) {
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    uint16_t bit = 1 << i;
    if (!(loops & bit) || pedalState.loopOwners[i] == index + 1) {
      continue;
    }
    pedalState.loopOwners[i] = index + 1;
    pedalState.loopsBefore = (pedalState.loopsBefore & ~bit) | (before & bit);
  }
}

static void restoreLoops(uint8_t index) {
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    uint16_t bit = 1 << i;
    if (pedalState.loopOwners[i] == index + 1) {
      pedalState.loops =
          (pedalState.loops & ~bit) | (pedalState.loopsBefore & bit);
    }
  }
  turnOffSilently(index);
}

static void finishFire(uint8_t index, uint16_t loops) {
  if (pedalState.hasActivePreset && pedalState.activePreset == index) {
    pedalState.activeAfter = pedalState.loops;
  }
  if (pedalState.loops != loops) {
    sendRackUpdate();
  }
  savePedalState();
  updateNextionPresets();
  updateNextionLoops();
}

bool pressPreset(uint8_t index) {
  ControllerPreset preset;
  readPreset(index, &preset);
  uint16_t loops = pedalState.loops;
  bool turnsOff = isOnOffPreset(index) && isPresetOn(index);
  fireTaps(&preset);
  if (turnsOff) {
    restoreLoops(index);
    turnOffOwners(fireMessages(&preset, SECOND_PRESS), index);
  } else {
    uint16_t changed = fireMessages(&preset, PRESS);
    turnOffOwners(changed, index);
    if (isOnOffPreset(index)) {
      setPresetOn(index, true);
      claimLoops(index, changed, loops);
    }
  }
  pedalState.hasActivePreset = 1;
  pedalState.activePreset = index;
  finishFire(index, loops);
  return !turnsOff;
}

void firePresetAction(uint8_t index, MSG_ACTION action) {
  ControllerPreset preset;
  readPreset(index, &preset);
  if (!hasMessages(&preset, action)) {
    return;
  }
  uint16_t loops = pedalState.loops;
  uint16_t changed = fireMessages(&preset, action);
  turnOffOwners(changed, index);
  if (isPresetOn(index)) {
    claimLoops(index, changed, loops);
  }
  finishFire(index, loops);
}

bool hasLongPress(uint8_t index) {
  ControllerPreset preset;
  readPreset(index, &preset);
  return hasMessages(&preset, LONG_PRESS) ||
         hasMessages(&preset, LONG_PRESS_RELEASE);
}

void onPresetWritten(uint8_t index) {
  if (isPresetOn(index) && !isOnOffPreset(index)) {
    turnOffSilently(index);
    savePedalState();
  }
}

uint16_t dirtyLoops() {
  if (!pedalState.hasActivePreset) {
    return 0;
  }
  return pedalState.loops ^ pedalState.activeAfter;
}

bool isPresetLit(uint8_t index) {
  bool active = pedalState.hasActivePreset && pedalState.activePreset == index;
  return (active && !isOnOffPreset(index)) || isPresetOn(index);
}

bool canQuickSave() {
  uint8_t index = pedalState.activePreset;
  return pedalState.hasActivePreset &&
         index / PRESETS_PER_BANK == currentBank.index &&
         (!isOnOffPreset(index) || isPresetOn(index));
}

// The dirty loops of an On/Off preset that is on are now its own: they go
// back when it turns off, to what they were before the hand change.
void onQuickSaved() {
  uint8_t index = pedalState.activePreset;
  if (isPresetOn(index)) {
    uint16_t dirty = dirtyLoops();
    turnOffOwners(dirty, index);
    claimLoops(index, dirty, pedalState.activeAfter);
  }
  pedalState.activeAfter = pedalState.loops;
  savePedalState();
  updateNextionPresets();
  updateNextionLoops();
}
