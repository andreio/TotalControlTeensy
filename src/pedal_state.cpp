#include "pedal_state.h"
#include "rack.h"
#include "storage.h"
#include "ui.h"

PedalState pedalState;
uint8_t presetOptions[PRESET_COUNT] = {};

// Keeps values that can't be right from reaching the rest of the firmware.
static void checkPedalState() {
  pedalState.loops &= ALL_LOOPS;
  pedalState.activeAfter &= ALL_LOOPS;
  if (pedalState.bank >= BANK_COUNT) {
    pedalState.bank = 0;
  }
  if (pedalState.activePreset >= PRESET_COUNT) {
    pedalState.hasActivePreset = 0;
  }
  for (uint8_t i = 0; i < PRESET_COUNT; i++) {
    if (isPresetOn(i) && !isOnOffPreset(i)) {
      setPresetOn(i, false);
    }
  }
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    uint8_t owner = pedalState.loopOwners[i];
    if (owner > PRESET_COUNT || (owner && !isPresetOn(owner - 1))) {
      pedalState.loopOwners[i] = 0;
    }
  }
}

void restorePedalState() {
  if (!isStateAreaFormatted()) {
    formatStateArea();
  }
  readPresetOptions(presetOptions);
  readPedalState(&pedalState);
  checkPedalState();
  selectBank(pedalState.bank);
  sendRackUpdate();
}

void savePedalState() { writePedalState(&pedalState); }

void clearPedalState() {
  memset(presetOptions, 0, sizeof(presetOptions));
  writePresetOptions(presetOptions);
  uint16_t loops = pedalState.loops;
  uint8_t bank = pedalState.bank;
  pedalState = PedalState();
  pedalState.loops = loops;
  pedalState.bank = bank;
  savePedalState();
}

void setPresetOptions(uint8_t index, uint8_t options) {
  if (index >= PRESET_COUNT) {
    return;
  }
  presetOptions[index] = options & ON_OFF_OPTION;
  writePresetOption(index, presetOptions[index]);
}

bool isOnOffPreset(uint8_t index) {
  return index < PRESET_COUNT && (presetOptions[index] & ON_OFF_OPTION);
}

bool isPresetOn(uint8_t index) {
  return index < PRESET_COUNT &&
         (pedalState.presetsOn[index / 8] & (1 << (index % 8)));
}

void setPresetOn(uint8_t index, bool on) {
  uint8_t bit = 1 << (index % 8);
  if (on) {
    pedalState.presetsOn[index / 8] |= bit;
  } else {
    pedalState.presetsOn[index / 8] &= ~bit;
  }
}
