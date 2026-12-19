#include "tap.h"
#include "midi_io.h"
#include "nextion_main.h"
#include "settings.h"
#include "ui.h"
#include "view_page.h"
#include <Arduino.h>

double lastTapMs = 0;
// The taps of this run have given no interval yet.
bool firstInterval = true;
int tapValue = 1000;
bool tapSent = false;
int tapTimeoutMs = 2000;

const uint8_t CLOCKS_PER_BEAT = 24;
uint32_t lastClockMicros = 0;

void setupTap() {
  tapValue = constrain(settings.beatMs, BEAT_MIN_MS, BEAT_MAX_MS);
}

// A run of taps ends when none comes for tapTimeoutMs. Its first interval is
// the new tempo, whatever the old one was; the next ones are averaged in.
void updateTap() {
  tapSent = false;
  double ms = millis();
  if (!lastTapMs) {
    firstInterval = true;
  } else if (firstInterval) {
    tapValue = ms - lastTapMs;
    firstInterval = false;
  } else {
    tapValue = (tapValue + (ms - lastTapMs)) / 2;
  }
  lastTapMs = ms;
  DEBUG_PRINTF("Tapping...%d", tapValue);
}

void processTap() {
  double ms = millis();
  double diff = ms - lastTapMs;
  if (diff > tapTimeoutMs) {
    lastTapMs = 0;
    return;
  }
  if (!tapSent) {
    setTempo(tapValue);
    tapSent = true;
  };
}

void sendTap() {
  if (nextionPage == MAIN_PAGE) {
    NEXTION_PRINT("pInf2.txt=\"%d\"", beatsPerMinute());
    NEXTION_PRINT("tap_timer.tim=%d", tapValue);
  } else if (nextionPage == TEMPO_PAGE) {
    NEXTION_PRINT("bpmT.txt=\"%d\"", beatsPerMinute());
    NEXTION_PRINT("beat.txt=\"%d ms\"", tapValue);
    // The slider follows the tempo, but not the finger that moves it.
    if (!sliderHeld(TEMPO_PAGE, TEMPO_BPM_S)) {
      NEXTION_PRINT("bpmS.val=%d", beatsPerMinute());
    }
  }
  updatePerfUserTempo();
}

void setTempo(int beatMs) {
  tapValue = constrain(beatMs, BEAT_MIN_MS, BEAT_MAX_MS);
  if (settings.beatMs != tapValue) {
    settings.beatMs = tapValue;
    saveSettings();
  }
  sendTap();
}

int beatsPerMinute() { return (60000 + tapValue / 2) / tapValue; }

void processClock() {
  if (!settings.clockOut) {
    return;
  }
  uint32_t interval = tapValue * 1000UL / CLOCKS_PER_BEAT;
  uint32_t now = micros();
  if (now - lastClockMicros < interval) {
    return;
  }
  // Steps of exactly one interval keep the tempo; after a stall, start over.
  lastClockMicros += interval;
  if (now - lastClockMicros > interval) {
    lastClockMicros = now;
  }
  sendMidiClock();
}
