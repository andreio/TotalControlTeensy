#pragma once

#include "types.h"
#include <Arduino.h>

// Everything the pedal keeps in FRAM. Only storage.cpp knows where.

void setupStorage();

// Controller presets (128, 8 per bank) and the names of their banks.
void readControllerPreset(uint8_t index, ControllerPreset *preset);
void writeControllerPreset(uint8_t index, const ControllerPreset *preset);
void readControllerBank(uint8_t bank, BankPresets presets);
// The preset has a Rack message, on any action, for this rack preset. From
// RAM, without a read of the FRAM: setupStorage and writeControllerPreset
// keep it.
bool hasRackMessage(uint8_t index, uint8_t rackPreset);
void readControllerPresetName(uint8_t index, PresetName name);
void readControllerBankName(uint8_t bank, PresetName name);
void writeControllerBankName(uint8_t bank, const PresetName name);

// Rack presets (128, 8 per bank) and the names of their banks.
void readRackPreset(uint8_t index, RackPreset *preset);
void writeRackPreset(uint8_t index, const RackPreset *preset);
void readRackPresetName(uint8_t index, PresetName name);
void readRackBankName(uint8_t bank, PresetName name);
void writeRackBankName(uint8_t bank, const PresetName name);

// The names of the rack's loops, as stored: one may be empty.
void readRackLoopName(uint8_t index, PresetName name);
void writeRackLoopName(uint8_t index, const PresetName name);
void readRackLoopNames(PresetName *names);
void writeRackLoopNames(const PresetName *names);

// The preset options (1 byte per preset) and the pedal state share an area.
// It is formatted (zeroed) once, the first time this firmware runs.
bool isStateAreaFormatted();
void formatStateArea();
void readPresetOptions(uint8_t *options);
void writePresetOptions(const uint8_t *options);
void writePresetOption(uint8_t index, uint8_t option);
void readPedalState(PedalState *state);
void writePedalState(const PedalState *state);

// The preset links (one per preset) and the views (Views 1-3, the
// NAMplifire view, the Looper slots), a table each. A read returns false,
// and reads nothing,
// while its table was never written: writing the whole table is what marks
// it as written. The views are STORED_VIEWS (the Looper view's slots last);
// those of an older firmware are read as it kept them (storage.cpp) and
// written again with empty Looper slots.
bool readPresetLinks(Link *links);
void writePresetLinks(const Link *links);
void writePresetLink(uint8_t index, const Link *link);
bool readViews(View *views);
void writeViews(const View *views);
void writeView(uint8_t index, const View view);

// The view flow: how many views it has and the 8 places for them. As the
// tables above: false while it was never written.
bool readFlow(uint8_t *count, uint8_t *views);
void writeFlow(uint8_t count, const uint8_t *views);

void readSettings(Settings *settings);
void writeSettings(const Settings *settings);
