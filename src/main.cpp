#include "looper.h"
#include "midi_io.h"
#include "nam_actions.h"
#include "nextion_main.h"
#include "nextion_passthrough.h"
#include "pedal_state.h"
#include "presets.h"
#include "rack_passthrough.h"
#include "settings.h"
#include "storage.h"
#include "switches.h"
#include "sysex.h"
#include "tap.h"
#include "view_page.h"
#include <Arduino.h>
#ifdef AMPLIFIRE_LINK
#include "amplifire_link.h"
#include "amplifire_pages.h"
#endif

void setup() {
  setupMidi();
  Serial.begin(9600);
  setupSwitches();
  MIDI.setHandleControlChange(onControlChange);
  usbMIDI.begin();
  usbMIDI.setHandleSysEx(onSysexUSB);
#ifdef AMPLIFIRE_LINK
  setupAmplifire();
#endif
  setupStorage();
  loadSettings();
  setupTap();
  setupNextion();
  restorePedalState();
  showModePage();
}
int i = 0;
void loop() {
#ifdef AMPLIFIRE_LINK
  processAmplifire(); // also while a pass-through holds the display
#endif
  if (processRackPassthrough() || processNextionPassthrough()) {
    return;
  }
  MIDI.read();
  usbMIDI.read();
  updateSwitches();
  processFires();
  updateNextionBuffer();
  processNextionRepeat();
  processPerfUser();
  namTick(millis()); // the NAMplifire's state and learn, also without a link
  looperTick(millis()); // the Looper view: the looper's state while it shows
  processTap();
  processClock();
#ifdef AMPLIFIRE_LINK
  processAmplifirePages();
#endif
}
