#pragma once

#include <Arduino.h>

void onSysexUSB(const uint8_t *data, uint16_t length, bool complete);
