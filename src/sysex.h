#pragma once

#include <Arduino.h>

void onSysexUSB(const uint8_t *data, uint16_t length, bool complete);
// Factory reset: presets, rack presets and bank names get their defaults, all
// presets are scenes without a link, the views (the NAMplifire view too) are
// the default ones, and the settings are reset. Loop names stay.
void reset();
