#pragma once

#include "types.h"
#include <Arduino.h>

// The loops page sets the loops of a message (keep / on / off) or of a rack
// preset (on / off). Before it shows, its caller hands it the loops to edit
// and the flag to raise when they change.
void editLoops(LOOP_TOGGLE *loops, bool rackPreset, const char *caption,
               bool *edited);
void showLoopsPage();
void onLoopsTouch(uint8_t id, bool pressed);
