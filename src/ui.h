#pragma once

#include "types.h"
#include <Arduino.h>

extern PseudoBank currentBank;
// The page the display shows, as it reported it (or as the firmware sent it).
// The firmware sends a page's components only while that page shows.
extern uint8_t nextionPage;

void selectBank(uint8_t index);
// Draws main: the bank, its presets, the loops, Save and the tempo.
void updateUI();
void updateNextionPresets();
void updateNextionLoops();
void showMain();
void onMainTouch(uint8_t id, bool pressed);
// "B04 A": bank and preset letter.
void presetLabel(uint8_t index, char *label);
const size_t PRESET_LABEL_SIZE = 6;
