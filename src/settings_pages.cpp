#include "settings_pages.h"
#include "confirm.h"
#include "midi_io.h"
#include "nextion_main.h"
#include "perf_pages.h"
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
  case MIDI_TAE_BTN:
    showPage(TAE_PAGE);
    break;
  }
}

// TAE page: the channel of the BOSS WAZA Tube Amp Expander and the CC of
// each of its functions after RIG, which have to be the ones set in the TAE.
// f0M, f0P, f0T .. f6M, f6P, f6T have the ids 7 .. 27.

static void updateTaePage() {
  if (nextionPage != TAE_PAGE) {
    return;
  }
  NEXTION_PRINT("chT.txt=\"%d\"", settings.taeChannel);
  for (uint8_t i = 0; i < sizeof(settings.taeCc); i++) {
    if (settings.taeCc[i]) {
      NEXTION_PRINT("f%dT.txt=\"%d\"", i, settings.taeCc[i]);
    } else {
      NEXTION_PRINT("f%dT.txt=\"OFF\"", i);
    }
  }
}

void showTaePage() { updateTaePage(); }

static void stepTaeChannel(int8_t step) {
  settings.taeChannel = constrain(settings.taeChannel + step, 1, 16);
  saveSettings();
  repeatTouch();
  updateTaePage();
}

// OFF, 1-31, 64-95: the TAE takes no CC from 32 to 63.
static void stepTaeCc(uint8_t function, int8_t step) {
  uint8_t control = constrain(settings.taeCc[function] + step, 0, 95);
  if (!isTaeCc(control)) {
    control = step > 0 ? 64 : 31;
  }
  settings.taeCc[function] = control;
  saveSettings();
  repeatTouch();
  updateTaePage();
}

void onTaeTouch(uint8_t id, bool pressed) {
  if (pressed) {
    if (id == TAE_CH_M || id == TAE_CH_P) {
      stepTaeChannel(id == TAE_CH_P ? 1 : -1);
    } else if (id >= TAE_F0_M && id <= TAE_F6_P) {
      // Three ids per function: minus, plus and the text.
      uint8_t function = (id - TAE_F0_M) / 3;
      uint8_t part = (id - TAE_F0_M) % 3;
      if (part < 2) {
        stepTaeCc(function, part ? 1 : -1);
      }
    }
    return;
  }
  if (id == TAE_BACK) {
    showPage(MIDI_PAGE);
  } else if (id == TAE_HOME) {
    showHome();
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

// The beat, in whole milliseconds, nearest to a tempo of 30-300 BPM.
static int beatMsOf(int bpm) {
  bpm = constrain(bpm, 60000 / BEAT_MAX_MS, 60000 / BEAT_MIN_MS);
  return (60000 + bpm / 2) / bpm;
}

// Above about 245 BPM a millisecond of the beat is more than a BPM: 298 BPM
// is 201 ms, which is 299 BPM again. A step that would come back to the
// tempo it left moves the beat by a millisecond instead, or - would stop at
// 299 and + at 265.
static void stepTempo(int8_t step) {
  int beatMs = beatMsOf(beatsPerMinute() + step);
  if ((60000 + beatMs / 2) / beatMs == beatsPerMinute()) {
    beatMs -= step;
  }
  setTempo(beatMs);
  repeatTouch();
}

// bpmS's val as its last press or move left it.
static uint16_t bpmSliderPlace = 0;

// bpmS sets the tempo as - and + do, at once, on its press and each move.
// Where a BPM has no beat of its own (298) the tempo is the nearest one
// (299), and the release puts the slider there: sendTap shows the tempo, the
// slider with it once the finger has let go. The release sets the tempo
// only when its val is not the last move's (that move got lost): a tap while
// the finger rested on the slider stays.
void onTempoSlider(uint8_t id, uint8_t event, uint16_t value) {
  if (id != TEMPO_BPM_S) {
    return;
  }
  if (event == SLIDER_RELEASE && value == bpmSliderPlace) {
    sendTap();
    return;
  }
  bpmSliderPlace = value;
  int beatMs = beatMsOf(value);
  if (beatMs != settings.beatMs || event == SLIDER_RELEASE) {
    setTempo(beatMs);
  }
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
  NEXTION_PRINT("dtapT.txt=\"%d\"", settings.doubleTapMs);
  // The tile has the caption FIRMWARE.
  NEXTION_PRINT("about.txt=\"%s\"", FIRMWARE_VERSION);
  NEXTION_PRINT("pairs.picc=%d", settings.footPairs
                                     ? PIC_GEN_DEVICE_SHEET_LIT
                                     : PIC_GEN_DEVICE_SHEET_NORMAL);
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

// How long a press waits for a second one, on presets with Double Tap
// messages.
static void stepDoubleTap(int8_t step) {
  settings.doubleTapMs =
      constrain(settings.doubleTapMs + step * DOUBLE_TAP_STEP_MS,
                DOUBLE_TAP_MIN_MS, DOUBLE_TAP_MAX_MS);
  saveSettings();
  repeatTouch();
  updateDevicePage();
}

void onDeviceTouch(uint8_t id, bool pressed) {
  if (pressed) {
    if (id == DEVICE_LPRESS_M || id == DEVICE_LPRESS_P) {
      stepLongPress(id == DEVICE_LPRESS_P ? 1 : -1);
    } else if (id == DEVICE_DTAP_M || id == DEVICE_DTAP_P) {
      stepDoubleTap(id == DEVICE_DTAP_P ? 1 : -1);
    }
    return;
  }
  if (id == DEVICE_RESET) {
    askConfirm("Factory reset?", "All presets and settings are erased.", reset,
               nullptr, DEVICE_PAGE);
  } else if (id == DEVICE_PAIRS) {
    settings.footPairs = !settings.footPairs;
    saveSettings();
    updateDevicePage();
  }
}
