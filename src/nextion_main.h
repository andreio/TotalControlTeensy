#pragma once

#include "Arduino.h"
#include "debug.h"

// Page, component and picture ids of display/TotalControl.HMI. After the
// display changes, regenerate them with
//   tools/nextion-hmi/hmi ids display/TotalControl.HMI --format c >
//   src/nextion_ids.h
#include "nextion_ids.h"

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

enum NEXTION_RETURN {
  TOUCH_EVENT = 0x65,
  PAGE_EVENT = 0x66,     // sendme: a page has loaded
  KEYBOARD_EVENT = 0x23, // the keyboard's OK: page, component, text
  FIRMWARE_ACK = 0x05,
  NEXTION_READY = 0x88,
  NEXTION_DISPLAY_INIT = 0x00
};

enum NEXTION_TOUCH : byte {
  TOUCH_RELEASE = 0,
  TOUCH_PRESS = 1,
};

// Text colours (RGB565)
const uint16_t NEXTION_TEXT_COLOR = 63322;
const uint16_t NEXTION_LOOP_COLOR = 50580;
const uint16_t NEXTION_MUTED_COLOR = 42161;
const uint16_t NEXTION_ACCENT_COLOR = 64325;

// A name as display text: at most 8 characters, `"` and `\` escaped.
const size_t NAME_TEXT_SIZE = 17;

void setupNextion();
void updateNextionBuffer();
// Sends `page N`. The page reports when it has loaded and is filled then.
void showPage(uint8_t page);
// Called by a press handler of a ± button: while it is held, the press comes
// again, faster and faster, until the release.
void repeatTouch();
void processNextionRepeat();
void escapeName(const char *name, char *text);
