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
