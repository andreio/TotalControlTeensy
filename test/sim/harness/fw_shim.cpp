// Built into the firmware image: what the harness calls and reads of it by
// name. The firmware itself is src/*.cpp, unchanged.

#include "pedal_state.h"
#include "settings.h"
#include "ui.h"
#include <Arduino.h>

void setup();
void loop();

extern "C" {
void sim_setup() { setup(); }
void sim_loop() { loop(); }
PedalState *sim_state() { return &pedalState; }
Settings *sim_settings() { return &settings; }
PseudoBank *sim_bank() { return &currentBank; }
uint8_t *sim_page() { return &nextionPage; }
}
