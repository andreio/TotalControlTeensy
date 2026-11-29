#include "switches.h"
#include "debug.h"
#include "pedal_state.h"
#include "presets.h"
#include "settings.h"
#include "ui.h"
#include <Arduino.h>
#include <Bounce2.h>

uint SWITCH_COUNT = 8;
const uint DEBOUNCE_DURATION = 50;

uint switches[] = {17, 16, 15, 14, 21, 20, 19, 18};
Bounce2::Button bounces[8];

// What the rest of a press does, from the press until the release.
enum SWITCH_HOLD : byte {
  HOLD_SILENT,    // the press turned an On/Off preset off: nothing more
  HOLD_SHORT,     // the release sends the Release messages
  HOLD_WAIT_LONG, // held long enough, the Long Press messages go out
  HOLD_LONG,      // the release sends the Long Press Release messages
};

// A press fires the preset under the switch then: it is the one that gets
// the release, even if the bank changes meanwhile.
uint8_t heldPresets[8] = {};
SWITCH_HOLD holds[8] = {};

void setupSwitches() {
  for (uint i = 0; i < SWITCH_COUNT; i++) {
    bounces[i].attach(switches[SWITCH_COUNT - 1 - i], INPUT_PULLUP);
    bounces[i].interval(DEBOUNCE_DURATION);
    bounces[i].setPressedState(LOW);
  }
}

static void onSwitchPressed(uint i) {
  DEBUG_PRINTF("Switch %d pressed\n", i);
  uint8_t index = currentBank.index * PRESETS_PER_BANK + i;
  heldPresets[i] = index;
  if (!pressPreset(index)) {
    holds[i] = HOLD_SILENT;
  } else {
    holds[i] = hasLongPress(index) ? HOLD_WAIT_LONG : HOLD_SHORT;
  }
}

static void onSwitchHeld(uint i) {
  if (holds[i] == HOLD_WAIT_LONG &&
      bounces[i].currentDuration() >= settings.longPressMs) {
    holds[i] = HOLD_LONG;
    firePresetAction(heldPresets[i], LONG_PRESS);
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
  case HOLD_SILENT:
    break;
  }
}

void updateSwitches() {
  for (uint i = 0; i < SWITCH_COUNT; i++) {
    Bounce2::Button *sw = &bounces[i];
    sw->update();
    if (sw->pressed()) {
      onSwitchPressed(i);
    } else if (sw->released()) {
      onSwitchReleased(i);
    } else if (sw->isPressed()) {
      onSwitchHeld(i);
    }
  }
}
