#pragma once

#include "types.h"
#include <Arduino.h>

// The footswitch modes and the two performance pages beside main: perfLoops
// (the footswitches toggle the loops) and perfRack (they toggle 8 rack
// presets, paged through the 128). A third one, perfUser, shows the three
// user views and the NAMplifire view (view_page.h); perfLooper the Looper view
// (looper.h). The mode is set before its page is shown, or by one of these
// pages loading (main never sets it: see showHome). It is kept in the pedal
// state, with the mode before it.

const size_t LIVE_LOOPS_TEXT_SIZE = 21; // loopsT holds 20 characters
// The NAMplifire view's line (learnT): 32 characters.
const size_t LINE_TEXT_SIZE = 33;

// The page of the footswitch mode.
uint8_t modePage();
// View 1, 2, 3 or the NAMplifire view: page perfUser.
bool isViewMode(uint8_t mode);
// "PRESETS", "LOOPS", "RACK", "VIEW 1" .. "NAMPLIFIRE", "LOOPER": also the
// options of a Mode message.
const char *footswitchModeLabel(uint8_t mode);
// A performance page has loaded: its mode is the footswitch mode now.
void setFootswitchMode(FOOTSWITCH_MODE mode);
// Home on a setup page, where the firmware is asked: the page of the mode
// the footswitches are in. (Where the display goes by itself, it opens that
// page too: `page sys1`.)
void showHome();
// Sets the mode and shows its page (mode buttons, Mode messages).
void showMode(FOOTSWITCH_MODE mode);
// Page perfUser has loaded: the view it shows.
FOOTSWITCH_MODE viewModeToShow();

// The page of the footswitch mode: after the mode was set, as showMode does.
void showModeNow();

// By foot (switches.cpp): two switches together, or a function slot of a
// user view.
//
// 5 + 6 and 6 + 7: the bank, as main's bank buttons do; in Rack mode the 8
// rack presets shown; in Loops mode nothing.
void stepBankOrRackPage(int8_t step);

// viewT on the view page that shows: the name of the view.
void updateViewName();
// The NAMplifire view, while it shows: viewT (NAMPLIFIRE) and its line,
// learnT: the pedal's preset ("012 CLEAN TONE"), or what learn says.
void updateNamHeader();
// "1 2 4 S1": the live loops that are on, by number.
void liveLoopsText(char *text);

void showPerfLoopsPage();
void onPerfLoopsTouch(uint8_t id, bool pressed);
void showPerfRackPage();
void onPerfRackTouch(uint8_t id, bool pressed);
// The live loops or the rack toggle changed: redraws the page that shows.
void updatePerfPages();
