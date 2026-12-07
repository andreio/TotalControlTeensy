#pragma once

#include <Arduino.h>
#include <MIDI.h>

enum MIDI_IN_CC : byte {
  BANK_MOVE_CC,
  PAGE_MOVE_CC,
  BANK_CC,
  PAGE_CC,
  TAP_MOVE_CC,
  TAP_CC,
};

// DIN MIDI on Serial1, created in midi_io.cpp with MIDI_CREATE_INSTANCE
extern MIDI_NAMESPACE::MidiInterface<MIDI_NAMESPACE::SerialMIDI<HardwareSerial>>
    MIDI;

void setupMidi();
void onControlChange(uint8_t channel, uint8_t control, uint8_t value);
// Preset messages and the clock go to DIN, USB or both (settings.sendTo).
// Channels are 1-16. The rack link stays on DIN.
void sendMidiProgramChange(uint8_t program, uint8_t channel);
void sendMidiControlChange(uint8_t control, uint8_t value, uint8_t channel);
void sendMidiNoteOn(uint8_t note, uint8_t velocity, uint8_t channel);
void sendMidiNoteOff(uint8_t note, uint8_t channel);
// Start, Stop or Continue, by its status byte.
void sendMidiRealTime(uint8_t status);
void sendMidiClock();
// The last program sent on a channel and the last value sent of a CC, for
// the scroll messages. -1 when none was sent since power-on.
int16_t lastProgramSent(uint8_t channel);
int16_t lastControlSent(uint8_t control, uint8_t channel);
void applyMidiThru();
