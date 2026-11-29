#include "midi_io.h"
#include "debug.h"
#include "rack.h"
#include "settings.h"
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
  if (channel == CC_RACK_CHANNEL && control == CC_RACK_PING) {
    DEBUG_PRINTLN("received");

    sendRackUpdate();
    return;
  }
  // Remote control is off at 0, which is no channel.
  if (channel != settings.remoteChannel) {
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
  // The display has one performance page now: page moves go back to it.
  case PAGE_MOVE_CC:
  case PAGE_CC:
  case TAP_MOVE_CC:
    showMain();
    break;
  case TAP_CC:
    updateTap();
    break;
  }
}

static bool sendsToDin() { return settings.sendTo != SEND_TO_USB; }

static bool sendsToUsb() { return settings.sendTo != SEND_TO_DIN; }

void sendMidiProgramChange(uint8_t program, uint8_t channel) {
  if (sendsToDin()) {
    MIDI.sendProgramChange(program, channel);
  }
  if (sendsToUsb()) {
    usbMIDI.sendProgramChange(program, channel);
    usbMIDI.send_now();
  }
}

void sendMidiControlChange(uint8_t control, uint8_t value, uint8_t channel) {
  if (sendsToDin()) {
    MIDI.sendControlChange(control, value, channel);
  }
  if (sendsToUsb()) {
    usbMIDI.sendControlChange(control, value, channel);
    usbMIDI.send_now();
  }
}

void sendMidiClock() {
  if (sendsToDin()) {
    MIDI.sendClock();
  }
  if (sendsToUsb()) {
    usbMIDI.sendRealTime(usbMIDI.Clock);
    usbMIDI.send_now();
  }
}

void applyMidiThru() {
  if (settings.midiThru) {
    MIDI.turnThruOn();
  } else {
    MIDI.turnThruOff();
  }
}
