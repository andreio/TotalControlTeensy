#pragma once

// The AmpliFIRE's pages on Total Control's display (display pages 21-23,
// display/FIRMWARE-INTERFACE.md): editing the pedal from the floor, through
// the link (amplifire_link.h). Built only with AMPLIFIRE_LINK.
//
// - amp (21): is a pedal there, its firmware, the preset (load, name,
//   store), the chain: a toggle per block (on or off) and its parameters.
// - ampParam (22): one block's parameters, five rows at a time; an amount
//   has a slider in its row, a choice opens its list or switches with one
//   touch, the selected one steps fine and large. A block whose parameters
//   split by one mode (the Amp's engine) shows them by tabs: COMMON and one
//   per mode.
// - ampList (23): a list to choose from: presets to load or to store into,
//   an enumeration's values, the cabinets and amp models stored in the pedal.
// The three also pick for other pages (below): a NAM message's preset,
// block, parameter and values, and a view slot's NAMplifire target.
// Presets are numbered 1-128 here, as on the pedal.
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
// A slider of one of its pages (ampParam's valS): `event` is a
// NEXTION_SLIDE, `value` the slider's val.
void onAmplifireSlider(uint8_t page, uint8_t id, uint8_t event, uint16_t value);
// The keyboard's OK on one of its pages: the text is read from the report
// itself, which holds up to 12 characters here (the 8 of PresetName would
// cut a preset's name).
void onAmplifireText(uint8_t page, uint8_t id);

// Picking for another page (the assign page, the message page): the same
// pages show what there is to pick from, also without a pedal (then from the
// parameter table alone, and presets by number). A pick writes the choice,
// calls `onPicked` and goes back to `returnPage`; Back on the page the pick
// opened on goes back too and changes nothing. Home ends a pick as well.
//
// A preset (ampList), 0-127.
void pickAmpPreset(uint8_t *preset, uint8_t returnPage, void (*onPicked)());
// A block with an on switch (amp's chain: only those), an index into
// afp::kBlocks.
void pickAmpBlock(uint8_t *block, uint8_t returnPage, void (*onPicked)());
// A parameter, an index into afp::kParams: a block on amp, then one of its
// parameters on ampParam.
void pickAmpParam(uint16_t *index, uint8_t returnPage, void (*onPicked)());
// A NAM_FUNCTION (ampList: PRESET -, PRESET +, LOOP, LOOP STOP, RESTART+DUB,
// LOOP UNDO, LOOP CLEAR).
void pickAmpFunction(uint8_t *function, uint8_t returnPage, void (*onPicked)());
// ampParam's value editor on parameter `index`, from `*value`: fine and
// large steps, an enumeration's list, a switch. Each change is written to
// `*value`, `onChanged` called and the value set on the pedal (it plays).
// `step`: the value is a step, signed, which stays on the Teensy. `caption`
// (13 characters at most) says on the page what is edited ("VALUE A").
// Back goes back to `returnPage`.
void editAmpValue(uint16_t index, int16_t *value, bool step,
                  const char *caption, uint8_t returnPage,
                  void (*onChanged)());
// A pick is open, and `page` is one of its pages.
bool isAmplifirePickPage(uint8_t page);

#endif // AMPLIFIRE_LINK
