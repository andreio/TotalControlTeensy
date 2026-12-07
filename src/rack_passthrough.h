#pragma once

#include <Arduino.h>

// Lets the host update the rack's firmware through the Teensy, over the MIDI
// link: the rack project's own upload (avrdude) runs against the pass-through
// port (PASSTHROUGH_SERIAL) instead of the Nano's USB port.
//
// - The port is the display's too. An upload is for the rack when the host
//   set the port to RACK_BOOTLOADER_BAUD and the first byte it sends asks a
//   bootloader to sync, as avrdude does. Anything else goes to the display.
// - The relay then sends the rack CC_RACK_UPDATE. The rack restarts into its
//   bootloader (its pin 7 has to be wired to RST for that), Serial1 leaves
//   MIDI for the bootloader's baud, and bytes are relayed both ways.
// - The relay can't tell when the host is done: it switches off after
//   RACK_PASSTHROUGH_IDLE_MS without a byte from the host. Serial1 is MIDI
//   again, and the rack, which starts with all loops off, gets its loops.
// - If the rack doesn't restart, avrdude's next try comes after the relay
//   switched off, and starts it again.
const uint32_t RACK_BOOTLOADER_BAUD = 57600; // the Nano's old bootloader
const uint32_t RACK_PASSTHROUGH_IDLE_MS = 3000;

// True when what waits on the pass-through port starts a rack upload. The
// display's relay asks too, so that it never takes those bytes.
bool hostStartsRackUpload();
// Returns true while the relay is on (the rest of loop() must not run).
bool processRackPassthrough();
