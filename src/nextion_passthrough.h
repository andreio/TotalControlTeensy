#pragma once

#include <Arduino.h>

// Lets the host talk to the display through the Teensy, for display uploads
// (scripts/nextion_upload.py): bytes are relayed between the Teensy's second
// USB serial port and NEXTION (Serial2). The first USB serial port, Serial,
// stays free for debug output, and the relay reports there what it does.
//
// - The first byte the host sends on the port switches the relay on; while it
//   is on, the controller leaves the display alone. The one exception is the
//   start of a rack update, which the rack's relay takes (rack_passthrough.h).
// - Nothing is done about baud rates. The display runs at NEXTION_BAUD, so an
//   upload has to ask for that baud. The USB side's baud doesn't matter.
// - After an upload the display restarts and prints its startup message. That
//   switches the relay off, and the controller draws the page again.
// - Otherwise the relay can't tell when the host is done: it switches off
//   after PASSTHROUGH_IDLE_MS without a byte from the host.
#define PASSTHROUGH_SERIAL SerialUSB1

const uint32_t PASSTHROUGH_IDLE_MS = 15000;

// Returns true while the relay is on (the rest of loop() must not run).
bool processNextionPassthrough();
bool isNextionPassthroughOn();
