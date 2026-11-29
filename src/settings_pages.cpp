#include "settings_pages.h"
#include "confirm.h"
#include "midi_io.h"
#include "nextion_main.h"
#include "rack.h"
#include "settings.h"
#include "storage.h"
#include "sysex.h"
#include "tap.h"
#include "ui.h"

// Loop names page: ln0-ln8 have the ids 5, 7 .. 21.

void showLoopNamesPage() {
  if (nextionPage != LOOP_NAMES_PAGE) {
    return;
  }
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    PresetName name;
    char text[NAME_TEXT_SIZE];
    readLoopName(i, name);
    escapeName(name, text);
    NEXTION_PRINT("ln%d.txt=\"%s\"", i, text);
  }
}

// An empty name falls back to L1..L7, S1, S2.
void onLoopNameText(uint8_t id, const char *text) {
  if (id < LOOP_NAMES_LN0 || id > LOOP_NAMES_LN8 || (id - LOOP_NAMES_LN0) % 2) {
    return;
  }
  PresetName name = {};
  strlcpy(name, text, sizeof(name));
  writeRackLoopName((id - LOOP_NAMES_LN0) / 2, name);
}

// MIDI page

static const char *sendToText() {
  switch (settings.sendTo) {
  case SEND_TO_USB:
    return "USB";
  case SEND_TO_DIN_USB:
    return "DIN+USB";
  case SEND_TO_DIN:
    break;
  }
  return "DIN";
}

static void updateMidiPage() {
  if (nextionPage != MIDI_PAGE) {
    return;
  }
  NEXTION_PRINT("thru.txt=\"%s\"", settings.midiThru ? "ON" : "OFF");
  NEXTION_PRINT("sendTo.txt=\"%s\"", sendToText());
  if (settings.remoteChannel) {
    NEXTION_PRINT("remoteT.txt=\"%d\"", settings.remoteChannel);
  } else {
    NEXTION_PRINT("remoteT.txt=\"OFF\"");
  }
  // The rack has its channel built in.
  NEXTION_PRINT("rackChT.txt=\"%d\"", CC_RACK_CHANNEL);
}

void showMidiPage() { updateMidiPage(); }

static void stepRemoteChannel(int8_t step) {
  settings.remoteChannel = constrain(settings.remoteChannel + step, 0, 16);
  saveSettings();
  repeatTouch();
  updateMidiPage();
}

void onMidiTouch(uint8_t id, bool pressed) {
  if (pressed) {
    if (id == MIDI_REMOTE_M || id == MIDI_REMOTE_P) {
      stepRemoteChannel(id == MIDI_REMOTE_P ? 1 : -1);
    }
    return;
  }
  switch (id) {
  case MIDI_THRU_H:
    settings.midiThru = !settings.midiThru;
    applyMidiThru();
    saveSettings();
    updateMidiPage();
    break;
  case MIDI_SEND_TO_H:
    settings.sendTo = (SEND_TO)((settings.sendTo + 1) % (SEND_TO_DIN_USB + 1));
    saveSettings();
    updateMidiPage();
    break;
  }
}

// Tempo page

static void updateTempoPage() {
  if (nextionPage != TEMPO_PAGE) {
    return;
  }
  sendTap();
  NEXTION_PRINT("clock.txt=\"%s\"", settings.clockOut ? "ON" : "OFF");
}

void showTempoPage() { updateTempoPage(); }

static void stepTempo(int8_t step) {
  int bpm = constrain(beatsPerMinute() + step, 60000 / BEAT_MAX_MS,
                      60000 / BEAT_MIN_MS);
  setTempo((60000 + bpm / 2) / bpm);
  repeatTouch();
}

void onTempoTouch(uint8_t id, bool pressed) {
  if (pressed) {
    switch (id) {
    case TEMPO_BPM_M:
      stepTempo(-1);
      break;
    case TEMPO_BPM_P:
      stepTempo(1);
      break;
    case TEMPO_TAP:
      updateTap();
      break;
    }
    return;
  }
  if (id == TEMPO_CLOCK_H) {
    settings.clockOut = !settings.clockOut;
    saveSettings();
    updateTempoPage();
  }
}

// Device page. Brightness is the display's own business.

static void updateDevicePage() {
  if (nextionPage != DEVICE_PAGE) {
    return;
  }
  NEXTION_PRINT("lpressT.txt=\"%d\"", settings.longPressMs);
  NEXTION_PRINT("about.txt=\"Firmware %s\"", FIRMWARE_VERSION);
}

void showDevicePage() { updateDevicePage(); }

static void stepLongPress(int8_t step) {
  settings.longPressMs =
      constrain(settings.longPressMs + step * LONG_PRESS_STEP_MS,
                LONG_PRESS_MIN_MS, LONG_PRESS_MAX_MS);
  saveSettings();
  repeatTouch();
  updateDevicePage();
}

void onDeviceTouch(uint8_t id, bool pressed) {
  if (pressed) {
    if (id == DEVICE_LPRESS_M || id == DEVICE_LPRESS_P) {
      stepLongPress(id == DEVICE_LPRESS_P ? 1 : -1);
    }
    return;
  }
  if (id == DEVICE_RESET) {
    askConfirm("Factory reset?", "All presets and settings are erased.", reset,
               nullptr, DEVICE_PAGE);
  }
}
