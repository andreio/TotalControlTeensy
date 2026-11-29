#include "switches.h"
#include "debug.h"
#include "rack.h"
#include "ui.h"
#include <Arduino.h>
#include <Bounce2.h>

uint SWITCH_COUNT = 8;
const uint DEBOUNCE_DURATION = 50;

uint switches[] = {17, 16, 15, 14, 21, 20, 19, 18};
Bounce2::Button bounces[8];

void setupSwitches() {
  for (uint i = 0; i < SWITCH_COUNT; i++) {
    bounces[i].attach(switches[SWITCH_COUNT - 1 - i], INPUT_PULLUP);
    bounces[i].interval(DEBOUNCE_DURATION);
    bounces[i].setPressedState(LOW);
  }
}

void updateSwitches() {
  for (uint i = 0; i < SWITCH_COUNT; i++) {
    Bounce2::Button *sw = &bounces[i];
    sw->update();
    if (sw->changed()) {
      if (sw->read()) {
        DEBUG_PRINTF("Switch %d pressed\n", i);
        updateNextionBlink(i);
        // toggleRackState(i);
      }
    }
  }
}
