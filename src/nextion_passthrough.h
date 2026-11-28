#pragma once

#include <Arduino.h>

// Lets Nextion Editor talk to the display through the Teensy (Debug with
// "Nextion device", Upload): bytes are relayed between this USB serial port
// and NEXTION (Serial2).
//
// - The first byte the host sends on the port switches the relay on; while it
//   is on, the controller leaves the display alone and prints no debug output.
// - The USB side's baud rate doesn't matter. The display's baud is followed by
//   watching the editor's commands (baud=, bauds=, whmi-wri/whmi-wris).
// - After PASSTHROUGH_IDLE_MS without traffic the relay switches off and the
//   controller takes the display back (baud=NEXTION_HIGH_BAUD, page redraw).
//
// Close any serial monitor on this port while the editor uses it.
#define PASSTHROUGH_SERIAL Serial

const uint32_t PASSTHROUGH_IDLE_MS = 15000;

// Returns true while the relay is on (the rest of loop() must not run).
bool processNextionPassthrough();
