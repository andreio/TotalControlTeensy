#pragma once

#include <Arduino.h>

// The setup pages for loop names, MIDI, the TAE, tempo and the device. Their
// changes are stored right away.

void showLoopNamesPage();
void onLoopNameText(uint8_t id, const char *text);
void showMidiPage();
void onMidiTouch(uint8_t id, bool pressed);
void showTaePage();
void onTaeTouch(uint8_t id, bool pressed);
void showTempoPage();
void onTempoTouch(uint8_t id, bool pressed);
// bpmS: `event` is a NEXTION_SLIDE, `value` the slider's val.
void onTempoSlider(uint8_t id, uint8_t event, uint16_t value);
void showDevicePage();
void onDeviceTouch(uint8_t id, bool pressed);
