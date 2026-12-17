#pragma once

#include "types.h"
#include <Arduino.h>

// The assign page sets a link: the link of the preset being edited (none, a
// loop, a rack preset), a slot of a user view (also a preset, a preset of
// the bank that is shown, a function, or the NAMplifire's: a block, a
// preset, a function), or a slot of the Looper view (none, a NAMplifire
// block or preset). A loop, a rack preset or a NAMplifire block can be made
// momentary. Before it shows, its caller hands it the link to set.

const size_t ASSIGN_CAPTION_SIZE = 17; // topF0 holds 16 characters

// The types the page offers, a bit per LINK_TYPE; the others are hidden.
const uint16_t ASSIGN_LINK_TYPES = 1 << LINK_NONE | 1 << LINK_LOOP | 1 << LINK_RACK;
const uint16_t ASSIGN_SLOT_TYPES = 0x1ff; // all nine
const uint16_t ASSIGN_LOOPER_TYPES =
    1 << LINK_NONE | 1 << LINK_NAM_BLOCK | 1 << LINK_NAM_PRESET;

// Opens the page for `link`, with these `types`. `onChanged` is called after
// every change; Back goes to `returnPage`.
void openAssign(Link *link, uint16_t types, const char *caption,
                uint8_t returnPage, void (*onChanged)());
void showAssignPage();
void onAssignTouch(uint8_t id, bool pressed);
