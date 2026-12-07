#pragma once

// The AmpliFIRE's pages on Total Control's display (display pages 21-23,
// display/FIRMWARE-INTERFACE.md): editing the pedal from the floor, through
// the link (amplifire_link.h). Built only with AMPLIFIRE_LINK.
//
// - amp (21): is a pedal there, its firmware, the preset (load, name,
//   store), the chain: a toggle per block (on or off) and its parameters.
// - ampParam (22): one block's parameters, five rows at a time; the chosen
//   one is changed in fine and large steps, or chosen from a list.
// - ampList (23): a list to choose from: presets to load or to store into,
//   an enumeration's values, the cabinets and amp models stored in the pedal.
// Nothing here knows a particular effect: blocks, parameters, names, ranges
// and units come from amplifire_params.h, the values from the pedal.
//
// The menu's AMPLIFIRE tile opens `amp` on the display's own; without a
// pedal (or without this firmware) the page says so.

#ifdef AMPLIFIRE_LINK

#include <Arduino.h>

// Every loop(), after the pass-throughs: draws what changed on the page
// that shows.
void processAmplifirePages();
// From the display's dispatch (nextion_main.cpp), for its pages; other pages
// are ignored.
void onAmplifirePageShown(uint8_t page, uint8_t previous);
void onAmplifireTouch(uint8_t page, uint8_t id, bool pressed);
// The keyboard's OK on one of its pages: the text is read from the report
// itself, which holds up to 12 characters here (the 8 of PresetName would
// cut a preset's name).
void onAmplifireText(uint8_t page, uint8_t id);

#endif // AMPLIFIRE_LINK
