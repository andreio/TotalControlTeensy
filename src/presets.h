#pragma once

#include "types.h"
#include <Arduino.h>

// Firing presets, as the footswitches and the display's preset tiles do.
// Each fire sends its messages in slot order, then one CC pair to the rack
// when the loops changed.
//
// - A Delay message makes the rest of the fire wait, without blocking: the
//   rack's CC pair goes out after the last message. The next fire sends what
//   still waits at once, before its own messages.
// - A Preset message presses its target inside the fire. The target's own
//   Preset messages are ignored.
// - The active preset is the scene chosen last. When another scene becomes
//   it, the On Leave messages of the one that was go out first.
// - An On/Off preset is an overlay on the scene: it turns on and off beside
//   it and is never the active preset, so its own On Leave messages are
//   never sent.
// - A utility preset (it has messages, and only Bank, View, Preset, Delay
//   and NAMplifire messages) leaves the loops alone: it keeps them, and the
//   active preset. A preset without any message is a scene: all loops off.
// - Bank and Mode messages do their work when the fire is over.
// - A preset with a link (links.h) toggles its target on a press, and sends
//   its Press or 2nd Press messages by the state the target got. It is never
//   the active preset.

// The shown bank's presets from RAM, the others from FRAM.
void readPreset(uint8_t index, ControllerPreset *preset);
// Returns false when the press turned an On/Off preset off (or the target of
// a linked preset): the rest of this press (release, long press) sends
// nothing.
bool pressPreset(uint8_t index);
// Release, Long Press, Long Press Release and Double Tap messages.
void firePresetAction(uint8_t index, MSG_ACTION action);
bool hasLongPress(uint8_t index);
bool hasDoubleTap(uint8_t index);
// In loop(): sends the messages whose Delay has passed.
void processFires();
// Sends the messages that wait for a Delay at once.
void flushFires();
// A preset was written (editor, paste, SysEx) and may no longer be On/Off,
// or have a link now, or no longer be a scene that can be the active one.
void onPresetWritten(uint8_t index);

// The loops an On/Off preset that is on has changed: they go back when it
// turns off.
uint16_t ownedLoops();
// The loops whose live state differs from the active scene's. Those an
// On/Off preset holds are its own business: they don't count.
uint16_t dirtyLoops();
// Lit on main: the active scene and every On/Off preset that is on. A linked
// preset while its target is on.
bool isPresetLit(uint8_t index);
// Quick Save can write to the active preset: it is in the shown bank.
bool canQuickSave();
// After Quick Save wrote the live loops into the active preset.
void onQuickSaved();
