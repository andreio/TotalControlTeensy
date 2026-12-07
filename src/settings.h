#pragma once

#include "types.h"
#include <Arduino.h>

const char FIRMWARE_VERSION[] = "1.2";
const uint16_t LONG_PRESS_MIN_MS = 300;
const uint16_t LONG_PRESS_MAX_MS = 1500;
const uint16_t LONG_PRESS_STEP_MS = 50;
const uint16_t DOUBLE_TAP_MIN_MS = 150;
const uint16_t DOUBLE_TAP_MAX_MS = 600;
const uint16_t DOUBLE_TAP_STEP_MS = 25;
// Firmware 1.1 wrote "TSE1": the settings up to clockOut. The first round of
// 1.2 wrote "TSE2": up to taeCc. They are kept, and the ones added since get
// their defaults.
const uint32_t SETTINGS_FORMAT_1 = 0x31455354; // "TSE1"
const uint32_t SETTINGS_FORMAT_2 = 0x32455354; // "TSE2"
const uint32_t SETTINGS_FORMAT = 0x33455354;   // "TSE3"

extern Settings settings;

// At power-on; the first time it writes the defaults.
void loadSettings();
void saveSettings();
void resetSettings();
// A CC number the TAE takes for a function: 1-31 or 64-95, or 0 for off.
bool isTaeCc(uint8_t control);
