#pragma once

#include <Arduino.h>

// The setup pages for controller presets: presets (the library: bank name,
// copy, paste), preset (names, mode, link, messages, save), message (one of
// its 8 messages), types (all message types) and the loops of a Loops
// message. The pick page (pick_page.h) chooses the rack preset of a Rack
// message and the target of a Preset message, the assign page
// (assign_page.h) the preset's link. With the link, the NAMplifire's pages
// (amplifire_pages.h) pick a NAM message's preset, block, parameter and
// values. Edits stay in RAM until Save.

void showPresetsPage(uint8_t previous);
void onPresetsTouch(uint8_t id, bool pressed);
void onPresetsText(uint8_t id, const char *text);
void showPresetPage(uint8_t previous);
void onPresetTouch(uint8_t id, bool pressed);
void onPresetText(uint8_t id, const char *text);
void showMessagePage();
void onMessageTouch(uint8_t id, bool pressed);
// numS and valS: `event` is a NEXTION_SLIDE, `value` the slider's val.
void onMessageSlider(uint8_t id, uint8_t event, uint16_t value);
void showTypesPage();
void onTypesTouch(uint8_t id, bool pressed);
// The loops page is about to show the edited message's loops.
void editMessageLoops();
// The display went from `previous` to `page`. Returns true when that leaves
// unsaved edits: the firmware asks to save them first (Cancel goes back).
bool leavePresetEditor(uint8_t page, uint8_t previous);
// Drops the edits.
void closePresetEditor();
