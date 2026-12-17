#include "switches.h"
#include "debug.h"
#include "flow.h"
#include "links.h"
#include "looper.h"
#include "nam_actions.h"
#include "pedal_state.h"
#include "perf_pages.h"
#include "presets.h"
#include "quick_save.h"
#include "rack.h"
#include "settings.h"
#include "tap.h"
#include "ui.h"
#include "view_page.h"
#include <Arduino.h>
#include <Bounce2.h>

uint SWITCH_COUNT = 8;
// Bounce2 waits for a switch to stay as it is for this long before it
// reports the change: every press is seen that much late.
const uint DEBOUNCE_DURATION = 10;
// A contact may open and close again for a moment after it closed, and the
// other way round. After a press or a release that counted, the switch is
// left alone for this long; then it counts as Bounce2 has it. So chatter
// that is over 40 ms after the edge gives no second press, and a tap shorter
// than this is released when the time is up.
const uint32_t LOCKOUT_MS = 40;
// At power-on, before the pins are read to see which level is "released".
const uint32_t PULLUP_SETTLE_MS = 5;

// Two neighbours that go down together are a pair, with a job of its own
// (PAIRS, below). To tell a pair from a single press, a press of a switch
// that is in a pair waits this long for its neighbour before it counts. A
// switch that is in no pair with a job in the mode the pedal is in never
// waits, and with the pairs off (settings.footPairs) none does.
const uint32_t PAIR_MS = 50;
// A pair that is held does its job again and again. So does a bank function
// of a user view.
const uint32_t PAIR_REPEAT_MS = 400;
// 5 + 6 and 7 + 8 held this long do their second job (Presets, the flow
// editor); let go sooner, it was a tap.
const uint32_t PAIR_HOLD_MS = 1000;

uint switches[] = {17, 16, 15, 14, 21, 20, 19, 18};
Bounce2::Button bounces[8];
// The switches as they count: Bounce2's state behind the lock-out, and when
// each changed last.
bool switchDown[8] = {};
uint32_t switchChanged[8] = {};

// What the rest of a press does, from the press until the release.
enum SWITCH_HOLD : byte {
  HOLD_SILENT,    // nothing more: an On/Off preset turned off, a loop toggled
  HOLD_SHORT,     // the release sends the Release messages
  HOLD_WAIT_LONG, // held long enough, the Long Press messages go out
  HOLD_LONG,      // the release sends the Long Press Release messages
  HOLD_WAIT_TAP,  // the press waits for a second one, up or down
  HOLD_WAIT_S2,   // Loops mode, switch 8: S1 on release, S2 when held long
  HOLD_FUNCTION,  // a function of a user view: its tile is lit until then
  HOLD_BANK_STEP, // the same, and the bank steps again and again
  HOLD_WAIT_SAVE, // the same, and held long enough it saves
  // A momentary loop or rack preset: the release puts it back.
  HOLD_MOMENTARY,
  // A preset with a momentary link: to put its target back, the release is
  // a press again.
  HOLD_MOMENTARY_PRESET,
  // A momentary NAMplifire block: the release puts it back. The looper's
  // one-button control (Loop): the release lets it go.
  HOLD_NAM_MOMENTARY,
  // Loop clear: sent once held LOOPER_CLEAR_HOLD_MS; then held on.
  HOLD_LOOPER_CLEAR,
  HOLD_LOOPER_CLEARED,
};

// What a pair does.
enum SWITCH_PAIR : byte {
  NO_PAIR,
  PAIR_BANK_DOWN, // the bank or rack page before this one, again while held
  PAIR_BANK_UP,   // the next one
  PAIR_BACK,      // tap: the view before in the flow; held: Presets
  PAIR_FORWARD,   // tap: the next view of the flow; held: the flow editor
};

// The pairs: the first of the two switches, from 0, and the job.
struct SwitchPair {
  uint8_t first;
  SWITCH_PAIR job;
};
const SwitchPair PAIRS[] = {
    {0, PAIR_BANK_DOWN}, // 1 + 2
    {1, PAIR_BANK_UP},   // 2 + 3
    {4, PAIR_BACK},      // 5 + 6
    {6, PAIR_FORWARD},   // 7 + 8
};

// A press fires the preset under the switch then: it is the one that gets
// the release, even if the bank changes meanwhile.
uint8_t heldPresets[8] = {};
SWITCH_HOLD holds[8] = {};
// A press that waits for a second one: since when, and whether the switch
// is up again.
uint32_t tapStarts[8] = {};
bool tapReleased[8] = {};
// What a momentary press toggled, and whether that turned it on. The
// release puts it back only while it is still as the press left it:
// something else may have changed it meanwhile, and then it stays.
Link heldLinks[8];
bool heldOn[8] = {};
// A bank function that is held: down or up, and when it stepped last.
int8_t bankSteps[8] = {};
uint32_t bankStepped[8] = {};
// A press that still waits for its neighbour, and since
// when.
bool pressWaits[8] = {};
uint32_t pressStarts[8] = {};

// The pair that is down. It lasts until both its switches are up; its job
// ends when the first one goes up.
SWITCH_PAIR pair = NO_PAIR;
uint pairFirst = 0;
bool pairHeld = false;
uint32_t pairStart = 0;
uint32_t pairStepped = 0; // its job was done last
// How often its job was done. A pair that never lets go (a switch that
// sticks, a foot that rests on two) stops after one round of the 16 banks
// or rack pages. 5 + 6 and 7 + 8 are done when they were held long enough,
// or did their job in the flow editor: the release is no tap then.
uint pairSteps = 0;
bool pairDone = false;
// The footswitches may be wired either way: closed when pressed (the pin
// reads LOW) or open when pressed (it reads HIGH, and LOW at rest). At
// power-on most of them are at rest: the level that most pins read, once
// the pull-ups have settled, is "released". A switch that is held meanwhile
// is outvoted, and counts as down without a press. Four against four, LOW
// is pressed.
void setupSwitches() {
  uint high = 0;
  for (uint i = 0; i < SWITCH_COUNT; i++) {
    pinMode(switches[i], INPUT_PULLUP);
  }
  delay(PULLUP_SETTLE_MS);
  for (uint i = 0; i < SWITCH_COUNT; i++) {
    high += digitalRead(switches[i]) == HIGH;
  }
  bool pressedState = high * 2 < SWITCH_COUNT ? HIGH : LOW;
  DEBUG_PRINTF("Switches: %d of %d read high, pressed is %s\n", high,
               SWITCH_COUNT, pressedState == HIGH ? "high" : "low");
  for (uint i = 0; i < SWITCH_COUNT; i++) {
    bounces[i].attach(switches[SWITCH_COUNT - 1 - i], INPUT_PULLUP);
    bounces[i].interval(DEBOUNCE_DURATION);
    bounces[i].setPressedState(pressedState);
    switchDown[i] = bounces[i].isPressed();
  }
}

// The press of a preset, at once or after its wait for a second press. A
// preset with a momentary link is pressed again by the release, which puts
// its target back; its Release and Long Press messages have no place then.
static void pressHeldPreset(uint i) {
  uint8_t index = heldPresets[i];
  Link link = presetLink(index);
  if (link.momentary) {
    pressPreset(index);
    holds[i] = HOLD_MOMENTARY_PRESET;
    heldLinks[i] = link;
    heldOn[i] = isLinkOn(link);
  } else if (!pressPreset(index)) {
    holds[i] = HOLD_SILENT;
  } else {
    holds[i] = hasLongPress(index) ? HOLD_WAIT_LONG : HOLD_SHORT;
  }
}

// A switch whose job is a preset. Only a preset with Double Tap messages
// waits before it fires.
static void onPresetPressed(uint i, uint8_t index) {
  heldPresets[i] = index;
  if (hasDoubleTap(index)) {
    holds[i] = HOLD_WAIT_TAP;
    tapStarts[i] = millis();
    tapReleased[i] = false;
    return;
  }
  pressHeldPreset(i);
}

// Loops mode: switches 1-7 toggle L1-L7. Switch 8 is S1 or, held, S2.
static void onLoopSwitchPressed(uint i) {
  if (i < RACK_LOOPS) {
    holds[i] = HOLD_SILENT;
    toggleRackState(i);
  } else {
    holds[i] = HOLD_WAIT_S2;
  }
}

// Rack mode: the switches toggle the 8 rack presets of the rack page.
static void onRackSwitchPressed(uint i) {
  holds[i] = HOLD_SILENT;
  toggleRackPreset(pedalState.rackPage * PRESETS_PER_BANK + i);
}

// A loop or a rack preset, toggled as a hand does.
static void toggleLink(Link link) {
  if (link.type == LINK_LOOP) {
    toggleRackState(link.target);
  } else {
    toggleRackPreset(link.target);
  }
}

static void stepHeldBank(uint i) {
  bankStepped[i] = millis();
  stepBankOrRackPage(bankSteps[i]);
}

// A function slot. Its tile is lit while the switch is down, except after a
// swap, which shows another page.
static void onFunctionPressed(uint i, uint8_t function) {
  switch (function) {
  case FUNCTION_BANK_DOWN:
  case FUNCTION_BANK_UP:
    holds[i] = HOLD_BANK_STEP;
    bankSteps[i] = function == FUNCTION_BANK_UP ? 1 : -1;
    stepHeldBank(i);
    break;
  case FUNCTION_TAP:
    holds[i] = HOLD_FUNCTION;
    updateTap();
    break;
  // A short press does nothing.
  case FUNCTION_SAVE:
    holds[i] = HOLD_WAIT_SAVE;
    break;
  case FUNCTION_NEXT_VIEW:
    holds[i] = HOLD_SILENT;
    showNextView();
    return;
  default:
    holds[i] = HOLD_SILENT;
    return;
  }
  holdViewFunction(i, true);
}

// A NAMplifire slot: a block, a preset or a function. A momentary block and
// the looper's Loop get their release; Loop clear acts only once held.
static void onNamSlotPressed(uint i, Link slot) {
  heldLinks[i] = slot;
  bool function = slot.type == LINK_NAM_FUNCTION;
  if (function && slot.target == NAM_FUNCTION_LOOP_CLEAR) {
    holds[i] = HOLD_LOOPER_CLEAR;
    looperClearHeld(true);
    return;
  }
  bool released = slot.momentary || (function && slot.target == NAM_FUNCTION_LOOP);
  holds[i] = released ? HOLD_NAM_MOMENTARY : HOLD_SILENT;
  namLinkPressed(slot);
}

// A user view: the switch does what its slot says. A preset there is pressed
// as by its own switch in Presets mode, whichever bank it is in. In the
// NAMplifire view a press while learning is learn's: it assigns what was
// learned to the slot, and does nothing else.
static void onViewSwitchPressed(uint i) {
  if (pedalState.footswitchMode == NAM_MODE && namLearnPress(i)) {
    holds[i] = HOLD_SILENT;
    return;
  }
  Link slot = resolveLink(viewSlot(pedalState.footswitchMode - VIEW_1_MODE, i));
  switch (slot.type) {
  case LINK_LOOP:
  case LINK_RACK:
    holds[i] = slot.momentary ? HOLD_MOMENTARY : HOLD_SILENT;
    heldLinks[i] = slot;
    toggleLink(slot);
    heldOn[i] = isLinkOn(slot);
    break;
  case LINK_PRESET:
    onPresetPressed(i, slot.target);
    break;
  case LINK_FUNCTION:
    onFunctionPressed(i, slot.target);
    break;
  case LINK_NAM_BLOCK:
  case LINK_NAM_PRESET:
  case LINK_NAM_FUNCTION:
    onNamSlotPressed(i, slot);
    break;
  default:
    holds[i] = HOLD_SILENT;
    break;
  }
}

static void onSwitchPressed(uint i) {
  DEBUG_PRINTF("Switch %d pressed\n", i);
  // In the flow editor the switches are its tiles, and nothing else.
  if (isFlowEditorOpen()) {
    holds[i] = HOLD_SILENT;
    pressFlowTile(i);
    return;
  }
  // The second press came in time: only the Double Tap messages go out, and
  // its release sends nothing.
  if (holds[i] == HOLD_WAIT_TAP) {
    holds[i] = HOLD_SILENT;
    firePresetAction(heldPresets[i], DOUBLE_TAP);
    return;
  }
  switch (pedalState.footswitchMode) {
  case PRESETS_MODE:
    onPresetPressed(i, currentBank.index * PRESETS_PER_BANK + i);
    break;
  case LOOPS_MODE:
    onLoopSwitchPressed(i);
    break;
  case RACK_MODE:
    onRackSwitchPressed(i);
    break;
  // The Looper view: its switches are NAM functions of the looper.
  case LOOPER_MODE:
    onNamSlotPressed(i, looperViewSlot(i));
    break;
  default:
    onViewSwitchPressed(i);
    break;
  }
}

static void onSwitchHeld(uint i) {
  // From the switch going down, the pair window included.
  if (holds[i] == HOLD_LOOPER_CLEAR) {
    if (millis() - switchChanged[i] >= LOOPER_CLEAR_HOLD_MS) {
      holds[i] = HOLD_LOOPER_CLEARED;
      looperClear();
    }
    return;
  }
  if (holds[i] == HOLD_BANK_STEP) {
    if (millis() - bankStepped[i] >= PAIR_REPEAT_MS) {
      stepHeldBank(i);
    }
    return;
  }
  if (millis() - switchChanged[i] < settings.longPressMs) {
    return;
  }
  if (holds[i] == HOLD_WAIT_LONG) {
    holds[i] = HOLD_LONG;
    firePresetAction(heldPresets[i], LONG_PRESS);
  } else if (holds[i] == HOLD_WAIT_S2) {
    holds[i] = HOLD_SILENT;
    toggleRackState(LOOP_S2);
  } else if (holds[i] == HOLD_WAIT_SAVE) {
    // Its tile stays lit until the release, and says whether it saved.
    holds[i] = HOLD_FUNCTION;
    if (quickSaveByFoot()) {
      showViewSaved(i);
    }
  }
}

static void onSwitchReleased(uint i) {
  switch (holds[i]) {
  case HOLD_SHORT:
  case HOLD_WAIT_LONG:
    firePresetAction(heldPresets[i], RELEASE);
    break;
  case HOLD_LONG:
    firePresetAction(heldPresets[i], LONG_PRESS_RELEASE);
    break;
  case HOLD_WAIT_TAP:
    tapReleased[i] = true;
    break;
  case HOLD_WAIT_S2:
    holds[i] = HOLD_SILENT;
    toggleRackState(LOOP_S1);
    break;
  case HOLD_FUNCTION:
  case HOLD_BANK_STEP:
  case HOLD_WAIT_SAVE:
    holds[i] = HOLD_SILENT;
    holdViewFunction(i, false);
    break;
  case HOLD_MOMENTARY:
    holds[i] = HOLD_SILENT;
    if (isLinkOn(heldLinks[i]) == heldOn[i]) {
      toggleLink(heldLinks[i]);
    }
    break;
  case HOLD_MOMENTARY_PRESET:
    holds[i] = HOLD_SILENT;
    if (isLinkOn(heldLinks[i]) == heldOn[i]) {
      pressPreset(heldPresets[i]);
    }
    break;
  case HOLD_NAM_MOMENTARY:
    holds[i] = HOLD_SILENT;
    namLinkReleased(heldLinks[i]);
    break;
  case HOLD_LOOPER_CLEAR:
  case HOLD_LOOPER_CLEARED:
    holds[i] = HOLD_SILENT;
    looperClearHeld(false);
    break;
  case HOLD_SILENT:
    break;
  }
}

// No second press came: the first one counts now, as it would have at once
// without Double Tap messages. If the switch is up again, its release
// follows.
static void endTapWait(uint i) {
  pressHeldPreset(i);
  if (tapReleased[i]) {
    onSwitchReleased(i);
    holds[i] = HOLD_SILENT;
  }
}

// Pairs

// No neighbour came (or the switch is up again already): the press counts
// now.
static void endPressWait(uint i) {
  if (pressWaits[i]) {
    pressWaits[i] = false;
    onSwitchPressed(i);
  }
}

// This press of the switch does nothing, and neither does its release. A
// press before it that still waited for a second one was a press of its own:
// it counts.
static void silenceSwitch(uint i) {
  pressWaits[i] = false;
  if (holds[i] == HOLD_WAIT_TAP) {
    endTapWait(i);
  }
  holds[i] = HOLD_SILENT;
}

// The bank pairs step when they are found, and again while held.
static void stepPairBank() {
  pairStepped = millis();
  pairSteps++;
  stepBankOrRackPage(pair == PAIR_BANK_UP ? 1 : -1);
  pairDone = pairSteps >= BANK_COUNT;
}

// The job of the pair that starts with this switch, in the mode the pedal
// is in; NO_PAIR when it has none. The bank pairs have none in Loops mode,
// where nothing has a bank, in the Looper view, whose switch 1 is CLEAR and
// 2-4 nothing, nor in the flow editor, where every switch is a tile.
static SWITCH_PAIR pairJob(uint first) {
  for (const SwitchPair &next : PAIRS) {
    if (next.first != first) {
      continue;
    }
    bool bank = next.job == PAIR_BANK_DOWN || next.job == PAIR_BANK_UP;
    if (bank && (pedalState.footswitchMode == LOOPS_MODE ||
                 pedalState.footswitchMode == LOOPER_MODE ||
                 isFlowEditorOpen())) {
      return NO_PAIR;
    }
    return next.job;
  }
  return NO_PAIR;
}

// The bank pairs act at once. 5 + 6 and 7 + 8 wait to see whether it is a
// tap or a hold; in the flow editor they are undo and DONE, at once. Any
// other switch whose press still waited is ignored with the two.
static void startPair(uint first) {
  for (uint i = 0; i < SWITCH_COUNT; i++) {
    if (i == first || i == first + 1 || pressWaits[i]) {
      silenceSwitch(i);
    }
  }
  pair = pairJob(first);
  pairFirst = first;
  pairHeld = true;
  pairStart = millis();
  pairSteps = 0;
  pairDone = false;
  DEBUG_PRINTF("Switches %d + %d pressed\n", first, first + 1);
  if (pair == PAIR_BANK_DOWN || pair == PAIR_BANK_UP) {
    stepPairBank();
  } else if (isFlowEditorOpen()) {
    pairDone = true;
    if (pair == PAIR_FORWARD) {
      finishFlowEditor();
    } else {
      undoFlowBlock();
    }
  }
}

// A press: with a neighbour whose press still waits it is a pair, else it
// waits for one itself. A switch that is in no pair acts at once.
static void onPairSwitchPressed(uint i) {
  bool below = i > 0 && pairJob(i - 1) != NO_PAIR;
  bool above = pairJob(i) != NO_PAIR;
  if (below && pressWaits[i - 1]) {
    startPair(i - 1);
  } else if (above && pressWaits[i + 1]) {
    startPair(i);
  } else if (below || above) {
    pressWaits[i] = true;
    pressStarts[i] = millis();
  } else {
    onSwitchPressed(i);
  }
}

// While both are down: the bank pairs step again and again; 5 + 6 goes to
// Presets and 7 + 8 opens the flow editor once they are held long enough.
static void repeatPair() {
  uint32_t now = millis();
  if (pairDone) {
    return;
  }
  if (pair == PAIR_BANK_DOWN || pair == PAIR_BANK_UP) {
    if (now - pairStepped >= PAIR_REPEAT_MS) {
      stepPairBank();
    }
  } else if (now - pairStart >= PAIR_HOLD_MS) {
    pairDone = true;
    if (pair == PAIR_FORWARD) {
      openFlowEditor();
    } else {
      showFlowStart();
    }
  }
}

static void updatePair() {
  bool first = switchDown[pairFirst];
  bool second = switchDown[pairFirst + 1];
  if (pairHeld && !(first && second)) {
    pairHeld = false;
    // 5 + 6 or 7 + 8 let go before the hold was a tap: back or forward in
    // the flow.
    if (pair == PAIR_FORWARD && !pairDone) {
      showNextView();
    } else if (pair == PAIR_BACK && !pairDone) {
      showPreviousView();
    }
  }
  if (!first && !second) {
    pair = NO_PAIR;
  } else if (pairHeld) {
    repeatPair();
  }
}

// While a pair is down, any other press is ignored. With the pairs off
// every switch acts at once.
static void onSwitchDown(uint i) {
  if (pair != NO_PAIR) {
    silenceSwitch(i);
  } else if (settings.footPairs) {
    onPairSwitchPressed(i);
  } else {
    onSwitchPressed(i);
  }
}

void updateSwitches() {
  for (uint i = 0; i < SWITCH_COUNT; i++) {
    Bounce2::Button *sw = &bounces[i];
    sw->update();
    bool changed = sw->isPressed() != switchDown[i] &&
                   millis() - switchChanged[i] >= LOCKOUT_MS;
    if (changed) {
      switchDown[i] = !switchDown[i];
      switchChanged[i] = millis();
    }
    if (changed && switchDown[i]) {
      onSwitchDown(i);
    } else if (changed) {
      endPressWait(i);
      onSwitchReleased(i);
    } else if (switchDown[i] && !pressWaits[i]) {
      onSwitchHeld(i);
    }
    if (pressWaits[i] && millis() - pressStarts[i] >= PAIR_MS) {
      endPressWait(i);
    }
    // A second press that waits for a neighbour came in time already.
    if (!pressWaits[i] && holds[i] == HOLD_WAIT_TAP &&
        millis() - tapStarts[i] >= settings.doubleTapMs) {
      endTapWait(i);
    }
  }
  if (pair != NO_PAIR) {
    updatePair();
  }
}
