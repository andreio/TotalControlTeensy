#include "midi_io.h"
#include "nextion_firmware.h"
#include "nextion_main.h"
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
  MIDI.read();
  usbMIDI.read();
  updateSwitches();
  updateNextionBuffer();
  processTap();
}
