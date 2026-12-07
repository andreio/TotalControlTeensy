#include "nextion_passthrough.h"
#include "nextion_main.h"
#include "rack_passthrough.h"
#include "ui.h"

const uint8_t TERMINATOR_LENGTH = 3; // NT NT NT ends every Nextion command
const size_t COMMAND_MAX_LENGTH = 32; // enough to tell the upload command
const size_t RELAY_CHUNK = 256;       // bytes relayed each way per loop()

// What the display prints when it starts.
const uint8_t STARTUP_MESSAGE[] = {0, 0, 0, NT, NT, NT};

enum RELAY_STATE {
  RELAY_OFF,
  RELAY_COMMANDS, // the host sends commands
  RELAY_UPLOAD,   // the host sends the data of a display upload
};

static RELAY_STATE state = RELAY_OFF;
static uint32_t lastTraffic = 0;

static char command[COMMAND_MAX_LENGTH + 1];
static uint8_t commandLength = 0;
static uint8_t terminatorCount = 0;

static uint8_t lastFromDisplay[sizeof(STARTUP_MESSAGE)];

// The host finished a command. After the upload command (whmi-wri, whmi-wris)
// it sends data, not commands.
static void onCommandSent() {
  command[commandLength] = '\0';
  commandLength = 0;
  terminatorCount = 0;
  DEBUG_PRINTF("pass-through: host sent \"%s\"\n", command);
  if (!strncmp(command, "whmi-wri", 8)) {
    DEBUG_PRINTLN("pass-through: upload");
    state = RELAY_UPLOAD;
    memset(lastFromDisplay, NT, sizeof(lastFromDisplay));
  }
}

// During an upload the display only acknowledges blocks. When it has the
// whole file it restarts and prints its startup message.
static bool displayRestarted(uint8_t data) {
  memmove(lastFromDisplay, lastFromDisplay + 1, sizeof(lastFromDisplay) - 1);
  lastFromDisplay[sizeof(lastFromDisplay) - 1] = data;
  return !memcmp(lastFromDisplay, STARTUP_MESSAGE, sizeof(STARTUP_MESSAGE));
}

// The controller takes the display back and draws its page again.
static void switchOff(const char *reason) {
  DEBUG_PRINTF("pass-through: off, %s\n", reason);
  state = RELAY_OFF;
  showModePage();
}

static void relayToDisplay() {
  for (size_t i = 0; i < RELAY_CHUNK && PASSTHROUGH_SERIAL.available() &&
                     NEXTION.availableForWrite();
       i++) {
    uint8_t data = PASSTHROUGH_SERIAL.read();
    NEXTION.write(data);
    lastTraffic = millis();
    if (state == RELAY_UPLOAD) {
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
  for (size_t i = 0; i < RELAY_CHUNK && NEXTION.available(); i++) {
    uint8_t data = NEXTION.read();
    PASSTHROUGH_SERIAL.write(data);
    // Only the host keeps the relay on: touches on the display would
    // otherwise keep it on for ever.
    if (state == RELAY_UPLOAD && displayRestarted(data)) {
      switchOff("the display restarted");
      return;
    }
  }
}

bool isNextionPassthroughOn() { return state != RELAY_OFF; }

bool processNextionPassthrough() {
  if (state == RELAY_OFF) {
    // A rack upload can start between the rack relay's look at the port and
    // this one: leave it for the rack relay's next look.
    if (!PASSTHROUGH_SERIAL.available() || hostStartsRackUpload()) {
      return false;
    }
    DEBUG_PRINTLN("pass-through: on");
    state = RELAY_COMMANDS;
    commandLength = 0;
    terminatorCount = 0;
    lastTraffic = millis();
  }

  relayToHost();
  if (state == RELAY_OFF) {
    return false;
  }
  relayToDisplay();

  if (millis() - lastTraffic > PASSTHROUGH_IDLE_MS) {
    // Neither side has sent anything for a while: the host is done.
    switchOff("nothing sent for a while");
    return false;
  }
  return true;
}
