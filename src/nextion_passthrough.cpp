#include "nextion_passthrough.h"
#include "nextion_main.h"
#include "ui.h"

const uint8_t TERMINATOR_LENGTH = 3; // NT NT NT ends every Nextion command
const size_t COMMAND_MAX_LENGTH = 32; // enough for the commands we look for
const size_t RELAY_CHUNK = 256;       // host bytes relayed per loop()

static bool relayOn = false;
static bool uploadData = false; // after whmi-wri: TFT data, nothing to parse
static uint32_t lastTraffic = 0;
static uint32_t nextHostByteAt = 0; // micros()
static uint32_t displayBaud = NEXTION_HIGH_BAUD; // what the display listens on

static char command[COMMAND_MAX_LENGTH + 1];
static uint8_t commandLength = 0;
static uint8_t terminatorCount = 0;

static void sendTerminator() {
  NEXTION.write(NT);
  NEXTION.write(NT);
  NEXTION.write(NT);
}

static void setDisplayBaud(uint32_t baud) {
  NEXTION.flush(); // finish sending at the old baud first
  NEXTION.end();
  NEXTION.begin(baud);
  displayBaud = baud;
}

static bool isUploadCommand(const char *text) {
  return !strncmp(text, "whmi-wri", 8); // whmi-wri and whmi-wris
}

// The baud the display switches to after this command, or 0 if it doesn't.
static uint32_t baudAfterCommand(const char *text) {
  if (isUploadCommand(text)) { // whmi-wri[s] <size>,<baud>,<res>
    const char *comma = strchr(text, ',');
    return comma ? strtoul(comma + 1, nullptr, 10) : 0;
  }
  if (!strncmp(text, "bauds=", 6)) {
    return strtoul(text + 6, nullptr, 10);
  }
  if (!strncmp(text, "baud=", 5)) {
    return strtoul(text + 5, nullptr, 10);
  }
  return 0;
}

static void onCommandSent() {
  command[commandLength] = '\0';
  uint32_t baud = baudAfterCommand(command);
  if (baud) {
    setDisplayBaud(baud);
  }
  if (isUploadCommand(command)) {
    uploadData = true;
  }
  commandLength = 0;
  terminatorCount = 0;
}

// Host bytes go out no faster than the host's baud would carry them, so the
// display sees direct-wire timing. (Its replies to the editor's back-to-back
// handshake commands come out merged when they all arrive at once.)
static bool hostByteDue() {
  uint32_t baud = PASSTHROUGH_SERIAL.baud();
  if (!baud) {
    return true;
  }
  uint32_t byteTime = 10000000UL / baud; // start + 8 data + stop bits, in us
  uint32_t now = micros();
  int32_t late = (int32_t)(now - nextHostByteAt);
  if (late < 0) {
    return false;
  }
  if (late > (int32_t)byteTime) { // idle: don't make up for lost time
    nextHostByteAt = now;
  }
  nextHostByteAt += byteTime;
  return true;
}

static void relayToDisplay() {
  for (size_t i = 0; i < RELAY_CHUNK && PASSTHROUGH_SERIAL.available(); i++) {
    if (!hostByteDue()) {
      break;
    }
    uint8_t data = PASSTHROUGH_SERIAL.read();
    NEXTION.write(data);
    lastTraffic = millis();
    if (uploadData) {
      continue;
    }
    if (data != NT) {
      terminatorCount = 0;
      if (commandLength < COMMAND_MAX_LENGTH) {
        command[commandLength++] = data;
      }
    } else if (++terminatorCount == TERMINATOR_LENGTH) {
      onCommandSent();
    }
  }
}

static void relayToHost() {
  uint8_t buffer[64];
  int count = min(NEXTION.available(), (int)sizeof(buffer));
  if (count <= 0) {
    return;
  }
  NEXTION.readBytes((char *)buffer, count);
  PASSTHROUGH_SERIAL.write(buffer, count);
  lastTraffic = millis();
}

// Hand the display back to the controller. It is either still at the last
// baud we followed or, after an upload, rebooted at its default baud.
static void restoreDisplay() {
  const uint32_t candidates[] = {NEXTION_LOW_BAUD, displayBaud};
  for (uint32_t baud : candidates) {
    setDisplayBaud(baud);
    sendTerminator(); // ends any garbage received at a wrong baud
    NEXTION_PRINT("baud=%d", NEXTION_HIGH_BAUD);
  }
  setDisplayBaud(NEXTION_HIGH_BAUD);
  delay(20);
  sendTerminator();
  NEXTION.flush();
  delay(20);
  while (NEXTION.available()) { // error replies to the garbage
    NEXTION.read();
  }
  setNextionPageAbsolute(nextionPage);
}

bool processNextionPassthrough() {
  if (!relayOn) {
    if (!PASSTHROUGH_SERIAL.available()) {
      return false;
    }
    relayOn = true;
    uploadData = false;
    commandLength = 0;
    terminatorCount = 0;
    lastTraffic = millis();
  }

  relayToHost();
  relayToDisplay();

  if (millis() - lastTraffic < PASSTHROUGH_IDLE_MS) {
    return true;
  }
  relayOn = false;
  restoreDisplay();
  return false;
}
