#pragma once

#include "types.h"
#include <Arduino.h>

// Firing presets, as the footswitches and the display's preset tiles do.
// Each fire sends its messages in slot order, then one CC pair to the rack
// when the loops changed.

// The shown bank's presets from RAM, the others from FRAM.
void readPreset(uint8_t index, ControllerPreset *preset);
// Returns false when the press turned an On/Off preset off: the rest of this
// press (release, long press) sends nothing.
bool pressPreset(uint8_t index);
// Release, Long Press and Long Press Release messages.
void firePresetAction(uint8_t index, MSG_ACTION action);
bool hasLongPress(uint8_t index);
// A preset was written (editor, paste, SysEx) and may no longer be On/Off.
void onPresetWritten(uint8_t index);

// The loops whose live state differs from the active preset's.
uint16_t dirtyLoops();
// Lit on main: the active scene and every On/Off preset that is on.
bool isPresetLit(uint8_t index);
// Quick Save can write to the active preset: it is in the shown bank, and not
// an On/Off preset that is off.
bool canQuickSave();
// After Quick Save wrote the live loops into the active preset.
void onQuickSaved();
