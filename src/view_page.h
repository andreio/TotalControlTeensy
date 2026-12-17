#pragma once

#include <Arduino.h>

// Page perfUser: the user view the footswitches are in (View 1, 2 or 3, or
// the NAMplifire view). A tile per footswitch shows its slot's target and
// does on a touch what the footswitch does on a short press; with Edit on, a
// touch opens the assign page for the slot instead. Edit stays on over the
// assign and pick pages, so that one slot after the other can be set. The
// NAMplifire view has LEARN (nam_actions.h) and its status line where the
// others show the bank and the loops.

// Fills the page: the view's name, Edit, and the rest.
void showPerfUserPage();
// The tiles, the bank and the live loops: after a preset, the bank, the
// loops or the rack toggle changed.
void updatePerfUser();
void onPerfUserTouch(uint8_t id, bool pressed);
// The tempo changed: a tap tempo tile shows it.
void updatePerfUserTempo();
// The footswitch of a function slot went down or up: its tile is lit
// meanwhile.
void holdViewFunction(uint8_t slot, bool held);
// A Save function saved, by foot: its tile says SAVED for a moment.
void showViewSaved(uint8_t slot);
// In loop(): ends that moment.
void processPerfUser();
// A page that is not the view's, nor one that sets its slots, shows: Edit
// is off.
void closeViewEdit();
// Edit, which perfLooper has too: there a touch on switch 2-4's tile
// assigns that slot of the Looper view.
bool isViewEditing();
void flipViewEdit();
// The assign page for a slot of a view (0-3, or LOOPER_VIEW), from the page
// that Back returns to.
void assignViewSlot(uint8_t view, uint8_t slot, uint8_t returnPage);
// A view was written from outside (SysEx).
void onViewWritten(uint8_t view);
