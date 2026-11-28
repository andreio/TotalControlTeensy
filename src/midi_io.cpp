#include "midi_io.h"
#include "debug.h"
#include "rack.h"
#include "tap.h"
#include "ui.h"

MIDI_CREATE_INSTANCE(HardwareSerial, Serial1, MIDI);

void setupMidi() {
  MIDI.begin();
  MIDI.turnThruOff();
}

// MIDI IN
void onControlChange(uint8_t channel, uint8_t control, uint8_t value) {
  DEBUG_PRINTLN("received");
  if (channel == CC_RACK_CHANNEL) {
    if (control == CC_RACK_PING) {
      DEBUG_PRINTLN("received");

      sendRackUpdate();
    }
    return;
  }

  switch ((MIDI_IN_CC)control) {
  case BANK_MOVE_CC:
    if (value) {
      selectBank(currentBank.index + 1);
    } else {
      selectBank(currentBank.index - 1);
    }
    break;
  case BANK_CC: {
    selectBank(value);
    break;
  }
  case PAGE_MOVE_CC:
    if (control) {
      setNextionPageRolled(nextionPage + 1);
    } else {
      setNextionPageRolled(nextionPage - 1);
    }
    break;
  case PAGE_CC:
    setNextionPageRolled(value);
    break;
  case TAP_MOVE_CC:
    setNextionPageAbsolute(value);
    break;
  case TAP_CC:
    updateTap();
    break;
  }
}
