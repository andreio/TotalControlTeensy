#include "settings.h"
#include "midi_io.h"
#include "storage.h"

Settings settings;

void loadSettings() {
  readSettings(&settings);
  if (settings.format != SETTINGS_FORMAT) {
    resetSettings();
    return;
  }
  settings.longPressMs =
      constrain(settings.longPressMs, LONG_PRESS_MIN_MS, LONG_PRESS_MAX_MS);
  if (settings.sendTo > SEND_TO_DIN_USB) {
    settings.sendTo = SEND_TO_DIN;
  }
  if (settings.remoteChannel > 16) {
    settings.remoteChannel = 0;
  }
  applyMidiThru();
}

void saveSettings() { writeSettings(&settings); }

void resetSettings() {
  settings = Settings();
  settings.format = SETTINGS_FORMAT;
  saveSettings();
  applyMidiThru();
}
