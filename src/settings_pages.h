#pragma once

#include <Arduino.h>

// The setup pages for loop names, MIDI, tempo and the device. Their changes
// are stored right away.

void showLoopNamesPage();
void onLoopNameText(uint8_t id, const char *text);
void showMidiPage();
void onMidiTouch(uint8_t id, bool pressed);
void showTempoPage();
void onTempoTouch(uint8_t id, bool pressed);
void showDevicePage();
void onDeviceTouch(uint8_t id, bool pressed);
