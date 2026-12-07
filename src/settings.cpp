#include "settings.h"
#include "midi_io.h"
#include "storage.h"

Settings settings;

bool isTaeCc(uint8_t control) {
  return control <= 31 || (control >= 64 && control <= 95);
}

// Settings written in an older format end sooner (TSE1 at clockOut, TSE2 at
// taeCc): what was read after them was never written.
static void addNewSettings() {
  Settings defaults;
  if (settings.format == SETTINGS_FORMAT_1) {
    settings.doubleTapMs = defaults.doubleTapMs;
    settings.taeChannel = defaults.taeChannel;
    memcpy(settings.taeCc, defaults.taeCc, sizeof(settings.taeCc));
  }
  settings.footPairs = defaults.footPairs;
  settings.format = SETTINGS_FORMAT;
  saveSettings();
}

void loadSettings() {
  readSettings(&settings);
  if (settings.format == SETTINGS_FORMAT_1 ||
      settings.format == SETTINGS_FORMAT_2) {
    addNewSettings();
  }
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
  settings.doubleTapMs =
      constrain(settings.doubleTapMs, DOUBLE_TAP_MIN_MS, DOUBLE_TAP_MAX_MS);
  if (settings.taeChannel < 1 || settings.taeChannel > 16) {
    settings.taeChannel = 1;
  }
  for (uint8_t i = 0; i < sizeof(settings.taeCc); i++) {
    if (!isTaeCc(settings.taeCc[i])) {
      settings.taeCc[i] = 0;
    }
  }
  settings.footPairs = settings.footPairs ? 1 : 0;
  applyMidiThru();
}

void saveSettings() { writeSettings(&settings); }

void resetSettings() {
  settings = Settings();
  settings.format = SETTINGS_FORMAT;
  saveSettings();
  applyMidiThru();
}
