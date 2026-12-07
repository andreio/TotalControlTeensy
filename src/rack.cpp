#include "rack.h"
#include "midi_io.h"
#include "pedal_state.h"
#include "storage.h"
#include "ui.h"

// What the rack was sent last. No loops value before the first time.
static uint16_t sentLoops = 0xffff;

uint16_t applyLoopToggles(uint16_t loops, const Loops toggles) {
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    switch (toggles[i]) {
    case SET:
      loops |= 1 << i;
      break;
    case UNSET:
      loops &= ~(1 << i);
      break;
    case TOGGLE:
      loops ^= 1 << i;
      break;
    case UNCHANGED:
      break;
    }
  }
  return loops;
}

void setRackLoops(uint16_t loops) {
  if (loops == pedalState.loops) {
    return;
  }
  pedalState.loops = loops;
  checkRackToggle();
  sendRackUpdate();
  savePedalState();
  updateNextionLoops();
}

void toggleRackState(uint8_t index) {
  setRackLoops(pedalState.loops ^ (1 << index));
}

// Loops 1-5 go in the first CC, 6, 7 and the channel switches in the second:
// the rack applies them once it has both.
void sendRackUpdate() {
  MIDI.sendControlChange(CC_RACK_RECEIVE_1, pedalState.loops & 0x1f,
                         CC_RACK_CHANNEL);
  MIDI.sendControlChange(CC_RACK_RECEIVE_2, pedalState.loops >> 5,
                         CC_RACK_CHANNEL);
  sentLoops = pedalState.loops;
}

void sendRackChanges() {
  if (pedalState.loops != sentLoops) {
    sendRackUpdate();
  }
}

// The live loops with a rack preset applied.
static uint16_t rackPresetLoops(uint8_t index) {
  RackPreset preset;
  readRackPreset(index, &preset);
  return applyLoopToggles(pedalState.loops, preset.loops);
}

void checkRackToggle() {
  uint8_t toggled = pedalState.rackToggle;
  if (toggled && rackPresetLoops(toggled - 1) != pedalState.loops) {
    pedalState.rackToggle = 0;
  }
}

void toggleRackLoops(uint8_t index) {
  if (index >= RACK_PRESET_COUNT) {
    return;
  }
  checkRackToggle();
  if (pedalState.rackToggle == index + 1) {
    pedalState.loops = pedalState.rackToggleBefore;
    pedalState.rackToggle = 0;
    return;
  }
  // From one toggled rack preset to the next, the loops to go back to stay.
  if (!pedalState.rackToggle) {
    pedalState.rackToggleBefore = pedalState.loops;
  }
  pedalState.loops = rackPresetLoops(index);
  pedalState.rackToggle = index + 1;
}

void toggleRackPreset(uint8_t index) {
  toggleRackLoops(index);
  sendRackChanges();
  savePedalState();
  updateNextionLoops();
}

void readLoopName(uint8_t index, PresetName name) {
  readRackLoopName(index, name);
  name[sizeof(PresetName) - 1] = '\0';
  if (name[0]) {
    return;
  }
  if (index < RACK_LOOPS) {
    snprintf(name, sizeof(PresetName), "L%d", index + 1);
  } else {
    snprintf(name, sizeof(PresetName), "S%d", index - RACK_LOOPS + 1);
  }
}
