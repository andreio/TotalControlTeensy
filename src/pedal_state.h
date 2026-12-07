#pragma once

#include "types.h"
#include <Arduino.h>

const uint8_t BANK_COUNT = 16;
const uint8_t PRESETS_PER_BANK = 8;
const uint8_t PRESET_COUNT = 128;

extern PedalState pedalState;
// Every preset's options byte, read from FRAM at power-on.
extern uint8_t presetOptions[PRESET_COUNT];

// At power-on: reads the state (the first time, zeroes its FRAM area) and the
// links and user views, shows its bank and sends the rack its loops. A state
// written by an older firmware is shorter: what came since reads as zero,
// which is Presets mode, rack page 0, no rack preset toggled on and Presets
// as the mode before.
void restorePedalState();
void savePedalState();
// Factory reset: all presets are scenes again and none is active or on, and
// no rack preset is toggled on. The loops, the bank and the footswitch modes
// (this one and the one before) stay as they are.
void clearPedalState();
void setPresetOptions(uint8_t index, uint8_t options);
bool isOnOffPreset(uint8_t index);
bool isPresetOn(uint8_t index);
void setPresetOn(uint8_t index, bool on);
