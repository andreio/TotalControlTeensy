#pragma once

#include "Arduino.h"
#include "debug.h"

#define NT 255
#define NEXTION Serial2
#define NEXTION_PRINT(...)                                                     \
  do {                                                                         \
    NEXTION.printf(__VA_ARGS__);                                               \
    NEXTION.write(NT);                                                         \
    NEXTION.write(NT);                                                         \
    NEXTION.write(NT);                                                         \
    DEBUG_PRINTF(__VA_ARGS__);                                                 \
    DEBUG_PRINTLN();                                                           \
  } while (0)

// The display has to start at this baud (baud=921600 in its Program.s, or
// bauds=921600 sent to it once): the controller never changes it.
const int NEXTION_BAUD = 921600;

enum NEXTION_PAGE {
  MAIN_PAGE = 0,
  PERF1_PAGE = 1,
  PERF2_PAGE = 2,
  TAP_PAGE = 3
};

enum NEXTION_RETURN {
  TOUCH_EVENT = 0x65,
  FIRMWARE_ACK = 0x05,
  NEXTION_READY = 0x88,
  NEXTION_DISPLAY_INIT = 0x00
};

enum NEXTION_BUTTONS {
  EDIT = 3,
  COPY = 4,
  PASTE = 5,
  BANK_UP = 6,
  BANK_DOWN = 7,
  PAGE_LEFT = 8,
  PAGE_RIGHT = 9,
  SETTINGS = 10,
  P0 = 21,
  P1 = 22,
  P2 = 23,
  P3 = 24,
  P4 = 25,
  P5 = 26,
  P6 = 27,
  P7 = 28,
  L0 = 11,
  L1 = 12,
  L2 = 13,
  L3 = 14,
  L4 = 15,
  L5 = 17,
  L6 = 18,
  L7 = 19,
  L8 = 20,
  TAP_BTN = 36
};

void setupNextion();
void updateNextionBuffer();
