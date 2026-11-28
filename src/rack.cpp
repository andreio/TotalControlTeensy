#include "rack.h"
#include "midi_io.h"
#include "nextion_main.h"

uint8_t rackTriggerState[2] = {0, 0};

void updateNextionLoop(uint8_t index, bool toggled) {
  NEXTION_PRINT("r%d.picc=%d", index, toggled ? 3 : 2);
}

void toggleRackState(uint8_t index) {

  if (index < 5) {
    updateRackState(index, !(rackTriggerState[0] & (1 << index)));
  } else {
    updateRackState(index, !((rackTriggerState[1] & (1 << (index - 5)))));
  }
}

void updateRackState(uint8_t index, bool triggered) {
  if (index < 5) {
    rackTriggerState[0] =
        (rackTriggerState[0] & ~(1 << index)) | (triggered << index);
  } else {
    rackTriggerState[1] = (rackTriggerState[1] & ~(1 << (index - 5))) |
                          (triggered << (index - 5));
  }
  sendRackUpdate();
  updateNextionLoop(index, triggered);
}

void sendRackUpdate() {
  Serial.println("times");
  MIDI.sendControlChange(CC_RACK_RECEIVE_1, rackTriggerState[0],
                         CC_RACK_CHANNEL);
  MIDI.sendControlChange(CC_RACK_RECEIVE_2, rackTriggerState[1],
                         CC_RACK_CHANNEL);
}
