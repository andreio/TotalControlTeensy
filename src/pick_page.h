#pragma once

#include <Arduino.h>

// The pick page: 8 rack presets, or the 8 presets of a bank, at a time, to
// choose one of the 128 from. For the rack preset of a Rack message and the
// target of a Preset message (message page), and for the target of a link or
// of a view's slot (assign page).

// Opens the page on the 8 that hold `*choice`. `rack`: rack presets, else
// controller presets. A tile sets `*choice`, calls `onPicked` and goes back
// to `returnPage`; Back goes there too, and changes nothing.
void openPick(bool rack, uint8_t *choice, uint8_t returnPage,
              void (*onPicked)());
void showPickPage();
void onPickTouch(uint8_t id, bool pressed);
// The page picks for another one: pick, or a NAMplifire page while it picks
// (amplifire_pages.h). The editing that opened it goes on over it.
bool isPickingPage(uint8_t page);
