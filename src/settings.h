#pragma once

#include "types.h"
#include <Arduino.h>

const char FIRMWARE_VERSION[] = "1.1";
const uint16_t LONG_PRESS_MIN_MS = 300;
const uint16_t LONG_PRESS_MAX_MS = 1500;
const uint16_t LONG_PRESS_STEP_MS = 50;
const uint32_t SETTINGS_FORMAT = 0x31455354; // "TSE1"

extern Settings settings;

// At power-on; the first time it writes the defaults.
void loadSettings();
void saveSettings();
void resetSettings();
