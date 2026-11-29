#pragma once

#include "types.h"
#include <Arduino.h>

// Everything the pedal keeps in FRAM. Only storage.cpp knows where.

void setupStorage();

// Controller presets (128, 8 per bank) and the names of their banks.
void readControllerPreset(uint8_t index, ControllerPreset *preset);
void writeControllerPreset(uint8_t index, const ControllerPreset *preset);
void readControllerBank(uint8_t bank, BankPresets presets);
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

void readSettings(Settings *settings);
void writeSettings(const Settings *settings);
