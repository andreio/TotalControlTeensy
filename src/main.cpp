#include "midi_io.h"
#include "nextion_firmware.h"
#include "nextion_main.h"
#include "nextion_passthrough.h"
#include "storage.h"
#include "switches.h"
#include "sysex.h"
#include "tap.h"
#include <Arduino.h>

void setup() {
  MIDI.begin(MIDI_CHANNEL_OMNI);
  Serial.begin(9600);
  nextionFirmwareSetup();
  setupSwitches();
  MIDI.turnThruOff();
  MIDI.setHandleControlChange(onControlChange);
  usbMIDI.begin();
  usbMIDI.setHandleSysEx(onSysexUSB);
  fram.begin();
  setupNextion();
}
int i = 0;
void loop() {
  if (processNextionFirmware()) {
    return;
  }
  if (processNextionPassthrough()) {
    return;
  }
  MIDI.read();
  usbMIDI.read();
  updateSwitches();
  updateNextionBuffer();
  processTap();
}
