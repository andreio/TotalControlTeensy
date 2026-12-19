#pragma once

// The NAMplifire from Total Control's footswitches (docs/AMPLIFIRE-LINK.md,
// "Switches"): a NAM message in a preset, the NAMplifire view and its link
// kinds, and learning an assignment from the pedal. Everything here builds
// with and without AMPLIFIRE_LINK; without the link (or while it is not
// ready, or the pedal's schema is not this table's) nothing goes out.

#include "types.h"
#include <stdint.h>

// ---- a NAM message (Message.type == NAM_TYPE) -------------------------------
// SysEx carries a message's bytes as they are, so every byte stays below 0x80:
//   omni          NAM_OP
//   pcNumber      NAM_LOAD: the preset, 0-127
//   loops[0..2]   the parameter, by its id16 (afp::Param::id16, the same in
//                 every firmware version): 7, 7 and 2 bits, low bits first
//   loops[3..5]   value A: the raw value (int16_t), as 16 bits, split the same
//   loops[6..8]   value B (NAM_PARAM_TOGGLE) or the step (NAM_PARAM_STEP,
//                 signed), split the same
//   ccNumber, ccValue, midiChannel, rackPreset: 0
// The block operations name the block by its "on" parameter.
enum NAM_OP : uint8_t {
  NAM_LOAD,         // load preset pcNumber
  NAM_PRESET_DOWN,  // the preset before the pedal's (wrapping)
  NAM_PRESET_UP,    // the preset after it
  NAM_BLOCK_OFF,    // the parameter (a block's "on") to 0
  NAM_BLOCK_ON,     //   to 1
  NAM_BLOCK_TOGGLE, //   to the other
  NAM_PARAM_SET,    // the parameter to A
  NAM_PARAM_TOGGLE, // to B when it is A, else to A
  NAM_PARAM_STEP,   // by B: a value is held at its ends, an enumeration wraps
};
const uint8_t NAM_OP_COUNT = 9;

// What a LINK_NAM_FUNCTION slot does. The looper's (looper.h) are what the
// Looper view's switches do.
enum NAM_FUNCTION : uint8_t {
  NAM_FUNCTION_PRESET_DOWN,
  NAM_FUNCTION_PRESET_UP,
  NAM_FUNCTION_LOOP,             // the one-button control: Press, Release
  NAM_FUNCTION_LOOP_STOP,        // Stop
  NAM_FUNCTION_LOOP_RESTART_DUB, // Stop, Play, Rec/Dub
  NAM_FUNCTION_LOOP_UNDO,        // Undo/Redo
  NAM_FUNCTION_LOOP_CLEAR,       // Clear, once held LOOPER_CLEAR_HOLD_MS
};
const uint8_t NAM_FUNCTION_COUNT = 7;

// The NAMplifire view is the last view: views[NAM_VIEW] (VIEW_COUNT is 4).
const uint8_t NAM_VIEW = NAM_MODE - VIEW_1_MODE;

uint16_t namUnpack(const uint8_t *three);
void namPack(uint8_t *three, uint16_t value);
inline uint16_t namParamId(const Message &m) {
  return namUnpack((const uint8_t *)&m.loops[0]);
}
inline int16_t namValueA(const Message &m) {
  return (int16_t)namUnpack((const uint8_t *)&m.loops[3]);
}
inline int16_t namValueB(const Message &m) {
  return (int16_t)namUnpack((const uint8_t *)&m.loops[6]);
}
inline void namSetParamId(Message &m, uint16_t id16) {
  namPack((uint8_t *)&m.loops[0], id16);
}
inline void namSetValueA(Message &m, int16_t v) {
  namPack((uint8_t *)&m.loops[3], (uint16_t)v);
}
inline void namSetValueB(Message &m, int16_t v) {
  namPack((uint8_t *)&m.loops[6], (uint16_t)v);
}
// A NAM message as a new one starts: the given operation, every other byte 0.
void namClearMessage(Message &m, NAM_OP op);

// ---- the parameter table (amplifire_params.h) -------------------------------
int16_t namParamIndex(uint16_t id16); // -1: not in this firmware's table
uint16_t namIdOf(uint16_t index);     // the id16 of parameter `index`
int16_t namOnParam(uint8_t block);    // its "on" parameter's index, -1: none
int16_t namBlockOf(uint16_t onIndex); // the block whose "on" this is, -1: none

// ---- doing -------------------------------------------------------------------
// A NAM message of a preset goes out (presets.cpp, sendMessage).
void namFire(const Message &m);
// A NAM link of a view slot: pressed, and released (a momentary block turns
// back on its release, the looper's one-button control is let go). Loop
// clear does nothing on the press: switches.cpp sends it once held.
void namLinkPressed(Link link);
void namLinkReleased(Link link);
// A switch parameter (a block's "on") to 1 unless the NAMplifire has it on
// already: it is read first, and set only if it is off.
void namSwitchOn(uint16_t index);

// ---- what the NAMplifire is now, for tiles, texts and toggles ---------------
int8_t namBlockOn(uint8_t block); // 1 on, 0 off, -1 not known (it is asked)
int16_t namPreset();              // the pedal's preset, -1 not known
// The preset's name (12 characters at most, and a 0): false while it is not
// known (it is asked; the tiles are drawn again when it comes).
bool namPresetName(uint8_t preset, char *name13);

// ---- the view ----------------------------------------------------------------
// The starting layout: Preset -, Preset +, Comp, Drive, Mod, Delay, Reverb,
// Tuner.
void namDefaultView(View view);
// A view stored by firmware 1.4 ("TVW2") numbers the NAMplifire's blocks as
// its table 1.4.x did. Table 1.5 put the Drop in front of them (and the
// looper after them): the same block is one higher now.
void namBlocksFrom14(View view);
// The NAMplifire view's page shows / stops showing: read what its tiles need
// and follow the pedal while it shows. namTick calls them as it sees the
// page come and go; a second call does nothing. Learning goes on when the
// view goes (a value set on the NAMplifire pages is learned too).
void namViewShown();
void namViewHidden();

// ---- learn ---------------------------------------------------------------------
// LEARN on the NAMplifire view: what is changed on the pedal next (a block on
// or off, a preset, a value) goes to the footswitch pressed after it.
void namLearnStart();
void namLearnStop();
bool namLearning();
// A line for the view while learning ("" when not): what to do, or what was
// learned and waits for a footswitch.
const char *namLearnStatus();
// What the view's line (learnT) shows, made to fit it (32 characters,
// 196 px of dinc24): namLearnStatus while learning, for 3 s after it what
// learn did ("SW 3: DELAY", "NO EMPTY PRESET: NOT SET"), else the pedal's
// preset ("012 CLEAN TONE", 1-128) or NO NAMPLIFIRE without a ready link.
const char *namLearnLine();
// A footswitch pressed in the NAMplifire view while learning: true if it took
// the assignment (or the press is learn's: nothing else happens).
bool namLearnPress(uint8_t slot);
// The Teensy's own NAMplifire pages changed a value: learn sees it, and the
// state follows.
void namNoteChange(uint16_t index, int16_t value);
// The Teensy's own NAMplifire pages loaded a preset: its values are read
// again. POLL tells of another preset, not of the same one loaded again.
void namPresetLoaded(uint8_t preset);

// ---- the link (amplifire_link.cpp) ---------------------------------------------
// A POLL event: kind (1 param, 2 preset, ...), index, value.
void namOnEvent(uint8_t kind, uint16_t index, int16_t value);
void namOnLinkState(); // the link's state changed: forget what was known
void namTick(uint32_t now);
