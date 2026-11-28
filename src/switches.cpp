#include "switches.h"
#include "rack.h"
#include <Arduino.h>
#include <Bounce2.h>

uint SWITCH_COUNT = 8;
const uint DEBOUNCE_DURATION = 50;

uint switches[] = {14, 15, 16, 17, 18, 19, 20, 21};
Bounce2::Button bounces[8];

void setupSwitches() {
  for (uint i = 0; i < SWITCH_COUNT; i++) {
    bounces[i].attach(switches[i], INPUT_PULLUP);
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
        // updateNextionBlink(i);
        toggleRackState(i);
      }
    }
  }
}
