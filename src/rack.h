#pragma once

#include "types.h"
#include <Arduino.h>

const uint8_t CC_RACK_PING = 8;
// Restarts the rack into its bootloader, for an update (rack_passthrough.h).
const uint8_t CC_RACK_UPDATE = 9;
// The value CC_RACK_UPDATE needs, so that a stray CC doesn't restart the rack.
const uint8_t RACK_UPDATE_KEY = 0x55;
const uint8_t CC_RACK_RECEIVE_1 = 23;
const uint8_t CC_RACK_RECEIVE_2 = 24;
const uint8_t CC_RACK_CHANNEL = 15;
const uint8_t RACK_LOOP_COUNT = 9;
const uint8_t RACK_LOOPS = 7; // then the two channel switches, S1 and S2
const uint8_t LOOP_S1 = 7;
const uint8_t LOOP_S2 = 8;
const uint16_t ALL_LOOPS = 0x1ff;
const uint8_t RACK_PRESET_COUNT = 128;

// Loop toggles in slot order: UNCHANGED keeps, SET on, UNSET off, TOGGLE flips.
uint16_t applyLoopToggles(uint16_t loops, const Loops toggles);
// A hand change of the live loops (display, footswitches in Loops mode, rack
// page): no preset's doing.
void setRackLoops(uint16_t loops);
void toggleRackState(uint8_t index);
void sendRackUpdate();
// Sends the loops when they are not what the rack was sent last.
void sendRackChanges();

// The rack toggle: one rack preset can be toggled on, by a Rack message with
// the Toggle option or by a footswitch in Rack mode. Toggled again, the loops
// go back to what they were before the first toggle.
//
// Toggles the rack preset in the live loops. Sends nothing: for messages.
void toggleRackLoops(uint8_t index);
// The same by hand (Rack mode): sends the rack its loops and shows them.
void toggleRackPreset(uint8_t index);
// After the live loops changed: the toggle is over when they are no longer
// the loops of its rack preset.
void checkRackToggle();
// The stored name, or L1..L7, S1, S2 when it is empty.
void readLoopName(uint8_t index, PresetName name);
