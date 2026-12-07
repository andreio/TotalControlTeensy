#include "midi_io.h"
#include "debug.h"
#include "rack.h"
#include "settings.h"
#include "tap.h"
#include "ui.h"

MIDI_CREATE_INSTANCE(HardwareSerial, Serial1, MIDI);

// Extra transmit buffer, so that loop() never waits for the port to send a
// press: its messages at their longest (a PC on all 16 channels is 32
// bytes) for the On Leave messages of the scene that is left, the preset's
// own 8, the 8 of the target of a Preset message and the 16 that may still
// have waited for a Delay; then the Tap messages and the rack's CC pair.
static uint8_t midiWriteBuffer[(8 + 8 + 8 + 16) * 32 + 64];

void setupMidi() {
  Serial1.addMemoryForWrite(midiWriteBuffer, sizeof(midiWriteBuffer));
  MIDI.begin(MIDI_CHANNEL_OMNI);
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

// What went out last, for the scroll messages: 1 + the program per channel
// and 1 + the value per channel and CC, 0 for none yet.
static uint8_t lastPrograms[16] = {};
static uint8_t lastValues[16][128] = {};

static bool sendsToDin() { return settings.sendTo != SEND_TO_USB; }

static bool sendsToUsb() { return settings.sendTo != SEND_TO_DIN; }

static bool isChannel(uint8_t channel) { return channel >= 1 && channel <= 16; }

void sendMidiProgramChange(uint8_t program, uint8_t channel) {
  if (isChannel(channel)) {
    lastPrograms[channel - 1] = (program & 0x7f) + 1;
  }
  if (sendsToDin()) {
    MIDI.sendProgramChange(program, channel);
  }
  if (sendsToUsb()) {
    usbMIDI.sendProgramChange(program, channel);
    usbMIDI.send_now();
  }
}

void sendMidiControlChange(uint8_t control, uint8_t value, uint8_t channel) {
  if (isChannel(channel)) {
    lastValues[channel - 1][control & 0x7f] = (value & 0x7f) + 1;
  }
  if (sendsToDin()) {
    MIDI.sendControlChange(control, value, channel);
  }
  if (sendsToUsb()) {
    usbMIDI.sendControlChange(control, value, channel);
    usbMIDI.send_now();
  }
}

void sendMidiNoteOn(uint8_t note, uint8_t velocity, uint8_t channel) {
  if (sendsToDin()) {
    MIDI.sendNoteOn(note, velocity, channel);
  }
  if (sendsToUsb()) {
    usbMIDI.sendNoteOn(note, velocity, channel);
    usbMIDI.send_now();
  }
}

// A real Note Off (0x80), not a Note On with velocity 0.
void sendMidiNoteOff(uint8_t note, uint8_t channel) {
  if (sendsToDin()) {
    MIDI.sendNoteOff(note, 0, channel);
  }
  if (sendsToUsb()) {
    usbMIDI.sendNoteOff(note, 0, channel);
    usbMIDI.send_now();
  }
}

void sendMidiRealTime(uint8_t status) {
  if (sendsToDin()) {
    MIDI.sendRealTime((MIDI_NAMESPACE::MidiType)status);
  }
  if (sendsToUsb()) {
    usbMIDI.sendRealTime(status);
    usbMIDI.send_now();
  }
}

int16_t lastProgramSent(uint8_t channel) {
  return isChannel(channel) ? lastPrograms[channel - 1] - 1 : -1;
}

int16_t lastControlSent(uint8_t control, uint8_t channel) {
  return isChannel(channel) ? lastValues[channel - 1][control & 0x7f] - 1 : -1;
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
