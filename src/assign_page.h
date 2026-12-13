#pragma once

#include "types.h"
#include <Arduino.h>

// The assign page sets a link: the link of the preset being edited (none, a
// loop, a rack preset), or a slot of a user view (also a preset, a preset of
// the bank that is shown, a function, or the NAMplifire's: a block, a
// preset, a function). A loop, a rack preset or a NAMplifire block can be
// made momentary. Before it shows, its caller hands it the link to set.

const size_t ASSIGN_CAPTION_SIZE = 17; // topF0 holds 16 characters

// Opens the page for `link`. `slot`: it is a slot of a view. `onChanged` is
// called after every change; Back goes to `returnPage`.
void openAssign(Link *link, bool slot, const char *caption, uint8_t returnPage,
                void (*onChanged)());
void showAssignPage();
void onAssignTouch(uint8_t id, bool pressed);
