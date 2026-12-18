#pragma once

// The NAMplifire's looper (its firmware 1.5, amplifire-nam
// docs/notes/looper.md) from Total Control (docs/AMPLIFIRE-LINK.md, "The
// looper"): its controls as SETs of looper.cmd, its state from request
// LOOPER (32), and the Looper view (FOOTSWITCH_MODE LOOPER_MODE, page
// perfLooper) that shows it. The link is reached through nam_link.h, as
// nam_actions' is, and its replies come through namOnReply. Without a ready
// link (or without AMPLIFIRE_LINK) nothing goes out.

#include "types.h"
#include <stdint.h>

// ---- the controls -------------------------------------------------------------
// They are the NAM functions Loop ... Loop clear (nam_actions.h), in a slot
// of any view and on the Looper view's switches, which are such slots.

// The one-button control: Press when the press counts, Release when the
// switch is let go (after a Press that went out). The NAMplifire makes a
// press or a hold of them (firmware 1.5.1: no double press; every press does the next step).
void looperLoopDown();
void looperLoopUp();
void looperStop();
// The loop again from its start, overdubbing: Stop, Play (from the start),
// Rec/Dub (PLAY -> DUB), each sent when the one before is acknowledged. Only
// while a loop plays, overdubs or is stopped, and not while one is on its
// way.
void looperRestartDub();
void looperUndo();
// Clear goes out once its switch has been held this long.
const uint32_t LOOPER_CLEAR_HOLD_MS = 600;
void looperClear();
// The switch of a Clear is down, or up again: the Looper view's CLEAR is lit
// meanwhile.
void looperClearHeld(bool held);

// ---- the view -----------------------------------------------------------------
// Switches 2-4 are slots, set as a view's are (EDIT, then a tile: the assign
// page), each a NAMplifire preset or block or nothing; kept as the fifth
// view, LOOPER_VIEW (links.h).
inline bool isLooperSlot(uint8_t slot) { return slot >= 1 && slot <= 3; }
// What a switch (0-7) of the Looper view is: 1 Loop clear, 5 Loop, 6 Loop
// stop, 7 Loop restart+dub, 8 Loop undo (LINK_NAM_FUNCTION); 2-4 their slots.
Link looperViewSlot(uint8_t slot);
// The NAMplifire's state that the slots show changed: drawn again.
void looperSlotsChanged();
// Page perfLooper has loaded: everything is drawn.
void showPerfLooperPage();
// A tile does what its switch does on a short press (CLEAR needs a hold:
// none), or with EDIT on assigns a slot (2-4); the state goes on in the flow,
// as viewT on the other view pages; EDIT as on perfUser.
void onPerfLooperTouch(uint8_t id, bool pressed);

// ---- the link -----------------------------------------------------------------
// The operation byte of the looper's request tags (nam_link.h): no request
// has it, so namOnReply knows the reply is the looper's.
const uint8_t LOOPER_TAG = 0xf0;
void looperOnReply(uint32_t tag, uint8_t result, const uint8_t *data,
                   uint8_t length);
// The link's state changed: what was known of the looper is forgotten.
void looperOnLinkState();
// While the view shows and the link is ready: looper.on set (when the view
// comes, or the link while it shows), the state polled 10 times a second,
// the page kept drawn. Nothing is asked while it doesn't show.
void looperTick(uint32_t now);
