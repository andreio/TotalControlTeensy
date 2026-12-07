#include "rack_passthrough.h"
#include "midi_io.h"
#include "nextion_main.h"
#include "nextion_passthrough.h"
#include "nextion_fonts.h"
#include "rack.h"
#include "tile_text.h"
#include "ui.h"

// The rack is on the DIN MIDI port (midi_io.cpp).
#define RACK_SERIAL Serial1

const uint32_t MIDI_BAUD = 31250;
const uint8_t STK_GET_SYNC = 0x30; // what avrdude sends first
// The rack switches its loops off, restarts and its bootloader starts: that
// takes about 90 ms. The bootloader then waits a second for the host.
const uint32_t RACK_RESTART_MS = 200;
const size_t RELAY_CHUNK = 256; // bytes relayed each way per loop()

static bool relayOn = false;
static uint32_t lastTraffic = 0;

bool hostStartsRackUpload() {
  return PASSTHROUGH_SERIAL.baud() == RACK_BOOTLOADER_BAUD &&
         PASSTHROUGH_SERIAL.peek() == STK_GET_SYNC;
}

// The footswitches and the display don't answer while the relay is on: the
// bank tile says why.
static void switchOn() {
  DEBUG_PRINTLN("rack pass-through: on");
  showPage(MAIN_PAGE);
  sendTileText("pInf1", FITTED_EXTRA, "UPDATING", FIT_MAIN_BANK_W,
               FIT_MAIN_BANK_H);
  MIDI.sendControlChange(CC_RACK_UPDATE, RACK_UPDATE_KEY, CC_RACK_CHANNEL);
  RACK_SERIAL.flush();
  RACK_SERIAL.begin(RACK_BOOTLOADER_BAUD);
  delay(RACK_RESTART_MS);
  RACK_SERIAL.clear();
  relayOn = true;
  lastTraffic = millis();
}

// The rack's ping, sent when its firmware started, came at the wrong baud:
// send it the loops unasked.
static void switchOff() {
  DEBUG_PRINTLN("rack pass-through: off");
  relayOn = false;
  RACK_SERIAL.flush();
  RACK_SERIAL.begin(MIDI_BAUD);
  RACK_SERIAL.clear();
  sendRackUpdate();
  showModePage();
}

static void relayToRack() {
  for (size_t i = 0; i < RELAY_CHUNK && PASSTHROUGH_SERIAL.available() &&
                     RACK_SERIAL.availableForWrite();
       i++) {
    RACK_SERIAL.write(PASSTHROUGH_SERIAL.read());
    lastTraffic = millis();
  }
}

static void relayToHost() {
  for (size_t i = 0; i < RELAY_CHUNK && RACK_SERIAL.available(); i++) {
    PASSTHROUGH_SERIAL.write(RACK_SERIAL.read());
  }
}

bool processRackPassthrough() {
  if (!relayOn) {
    if (isNextionPassthroughOn() || !hostStartsRackUpload()) {
      return false;
    }
    switchOn();
  }

  relayToHost();
  relayToRack();

  if (millis() - lastTraffic > RACK_PASSTHROUGH_IDLE_MS) {
    // The host has sent nothing for a while: it is done.
    switchOff();
    return false;
  }
  return true;
}
