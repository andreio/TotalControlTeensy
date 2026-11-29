#pragma once

#include "types.h"
#include <Arduino.h>

const uint8_t CC_RACK_PING = 8;
const uint8_t CC_RACK_RECEIVE_1 = 23;
const uint8_t CC_RACK_RECEIVE_2 = 24;
const uint8_t CC_RACK_CHANNEL = 15;
const uint8_t RACK_LOOP_COUNT = 9;
const uint8_t RACK_LOOPS = 7; // then the two channel switches, S1 and S2
const uint16_t ALL_LOOPS = 0x1ff;

// Loop toggles in slot order: UNCHANGED keeps, SET on, UNSET off, TOGGLE flips.
uint16_t applyLoopToggles(uint16_t loops, const Loops toggles);
// A hand change of the live loops (display, rack page): no preset's doing.
void setRackLoops(uint16_t loops);
void toggleRackState(uint8_t index);
void sendRackUpdate();
// The stored name, or L1..L7, S1, S2 when it is empty.
void readLoopName(uint8_t index, PresetName name);
