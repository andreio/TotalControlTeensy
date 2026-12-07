#pragma once

#include "nextion_main.h"
#include "types.h"
#include <Arduino.h>

// Preset links and user views.
//
// - A preset's link makes its button a loop or a rack preset: a press
//   toggles the target, and the tile shows the target's name and state.
// - A user view gives each of the 8 footswitches a slot: a loop, a rack
//   preset, a fixed preset, preset N of whichever bank is shown, or a
//   function (bank down, bank up, swap view, tap tempo, save).
// - A link or slot to a loop or a rack preset can be momentary: the release
//   of the switch toggles the target back.
//
// Both are references: what they do and show follows the target. They are
// kept in FRAM, the links beside the presets as the options bytes are.

const size_t LINK_TEXT_SIZE = 15; // a target as text: 14 characters

// At power-on. A pedal that has none yet gets no links, and the default
// views: View 1 with the bank's presets 1-4 over the loops L1-L4, Views 2
// and 3 empty.
void loadLinks();
// Factory reset: the same.
void clearLinks();

// A link as its two bytes go over SysEx: the type byte has LINK_MOMENTARY
// beside the type.
Link linkOfBytes(uint8_t type, uint8_t target);
uint8_t linkTypeByte(Link link);

Link presetLink(uint8_t index);
bool isPresetLinked(uint8_t index);
// Stores it. A link that can't be (a preset as target, a loop 9) is no link.
void setPresetLink(uint8_t index, Link link);

Link viewSlot(uint8_t view, uint8_t slot);
void setViewSlot(uint8_t view, uint8_t slot, Link link);
// All 8 slots at once (SysEx).
void setView(uint8_t view, const View slots);

// How many targets a type has: 9 loops, 128 rack presets, 5 functions ..; 0
// for none.
uint8_t linkTargetCount(uint8_t type);
// A bank preset as the fixed preset it is in the bank shown now; any other
// link as it is.
Link resolveLink(Link link);
// The target is on: the loop, the rack preset toggled on, the preset lit.
bool isLinkOn(Link link);
// "3 DRIVE", "012 CLEAN", "B04 A VERSE", "A VERSE" (a bank preset), "BANK
// DOWN" (a function), "-". Not escaped.
void linkTargetText(Link link, char *text);

// What a tile shows of a preset or of a slot.
struct Tile {
  // As it goes to the display: a name is escaped. A Save tile has two lines
  // (links.cpp).
  char text[NAME_TEXT_SIZE];
  // LINK_LOOP or LINK_RACK: the tile has that kind's look. LINK_NONE: the
  // plain look of a preset.
  LINK_TYPE kind;
  bool lit;
};

// A preset: its name (the toggle name while it is on), lit as main has it.
// With a link, what the link shows.
void presetTile(uint8_t index, Tile *tile);
// A link or slot: its target's name, lit while the target is on. An empty
// slot is a dark tile without text. A function says what it does ("BANK -",
// "TAP 120", SAVE over "B04 A") and is dark: its page lights it while it is
// held.
void linkTile(Link link, Tile *tile);
