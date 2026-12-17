#pragma once

#include "types.h"
#include <Arduino.h>

// The view flow: the list of views, 1 to 8 of them, that a tap of switches
// 7 + 8 steps through, and the page that builds it (page flow, the flow
// editor). Its first view is always Presets; a view may be in it more than
// once, so the pedal keeps its place in it as a position
// (pedalState.flowPosition). The flow is kept in FRAM; a pedal without one
// has Presets alone.

const uint8_t FLOW_MAX = 8;

// At power-on, after the pedal state is read.
void loadFlow();
// Factory reset: Presets alone.
void clearFlow();
uint8_t flowLength();
// The view a tap of 7 + 8 goes to. With a flow of one view there is none:
// the tap opens the editor.
FOOTSWITCH_MODE nextFlowMode();
// The first user view of the flow, or View 1: where the VIEWS buttons go.
FOOTSWITCH_MODE firstFlowUserView();
// The footswitches came to this view another way than by the flow: the
// position is its first place in the flow, or stays if it has none.
void followFlow(FOOTSWITCH_MODE mode);
// 7 + 8 tapped, and the Next view function: the next view of the flow, or
// the editor.
void showNextView();
// 5 + 6 tapped: the view before; nothing with a flow of one view.
void showPreviousView();
// 5 + 6 held: Presets, the first view of the flow.
void showFlowStart();

// The editor. It is open from the moment the pedal asks for its page, or
// its page shows; while it is, the footswitches are its tiles.
void openFlowEditor();
bool isFlowEditorOpen();
// Another page shows, or the page never came.
void closeFlowEditor();
void showFlowPage();
// A footswitch, 0-7: a view for the selected block, CLEAR or DONE. VIEW 3
// pressed again on the block it has just filled makes it the NAMplifire
// view, again the Looper view, and again VIEW 3: the page has no tiles of
// their own for them.
void pressFlowTile(uint8_t tile);
// Both of 7 + 8: DONE.
void finishFlowEditor();
// Both of 5 + 6: the last block goes, never the first.
void undoFlowBlock();
void onFlowTouch(uint8_t id, bool pressed);
