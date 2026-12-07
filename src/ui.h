#pragma once

#include "types.h"
#include <Arduino.h>

extern PseudoBank currentBank;
// The page the display shows, as it reported it (or as the firmware sent it).
// The firmware sends a page's components only while that page shows.
extern uint8_t nextionPage;
// At power-on, until the firmware has asked for a page: nothing is drawn.
const uint8_t NO_PAGE = 0xff;

void selectBank(uint8_t index);
// Draws main: the bank, its presets, the loops, Save and the tempo. The active scene's tile pulses while a loop differs
// from it.
void updateUI();
void updateNextionPresets();
// The live loops, on whichever performance page shows.
void updateNextionLoops();
// Puts the footswitches in Presets mode and shows main.
void showMain();
// There is an active preset, in another bank than the one shown: the pages
// that show the bank draw it quiet.
bool isActivePresetElsewhere();
void onMainTouch(uint8_t id, bool pressed);
// "B04 A": bank and preset letter.
void presetLabel(uint8_t index, char *label);
const size_t PRESET_LABEL_SIZE = 6;
