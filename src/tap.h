#pragma once

#include <Arduino.h>

// Tempo limits: 30 to 300 BPM.
const int BEAT_MIN_MS = 200;
const int BEAT_MAX_MS = 2000;

void setupTap();
void processTap();
void updateTap();
void sendTap();
// Sets the tempo, keeps it in the settings and shows it.
void setTempo(int beatMs);
int beatsPerMinute();
// Sends MIDI clock (24 per beat) while settings.clockOut is on.
void processClock();
