#pragma once

#include <Arduino.h>

// The rack page: the 128 rack presets, their names, loops (on the loops page)
// and rack bank names. Edits stay in RAM until Save.

void showRackPage();
void onRackTouch(uint8_t id, bool pressed);
void onRackText(uint8_t id, const char *text);
// The loops page is about to show the edited rack preset's loops.
void editRackPresetLoops();
// The display went from `previous` to `page`. Returns true when that leaves
// unsaved edits: the firmware asks to save them first (Cancel goes back).
bool leaveRackEditor(uint8_t page, uint8_t previous);
// Drops the edits.
void closeRackEditor();
