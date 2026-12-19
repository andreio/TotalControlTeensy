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
  // A slider was pressed, moved or let go: page, component, event (below),
  // its val after the event, 16 bits, low byte first. Our own message, sent
  // by the slider's code: 0x25 is none of the display's.
  SLIDER_EVENT = 0x25,
  INVALID_PAGE = 0x03, // the display has no such page
  FIRMWARE_ACK = 0x05,
  NEXTION_READY = 0x88,
  NEXTION_DISPLAY_INIT = 0x00
};

enum NEXTION_TOUCH : byte {
  TOUCH_RELEASE = 0,
  TOUCH_PRESS = 1,
};

enum NEXTION_SLIDE : byte {
  SLIDER_RELEASE = 0,
  SLIDER_PRESS = 1,
  SLIDER_MOVE = 2,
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
// Shows the page of the footswitch mode: at power-on, and when the display
// has restarted or comes back from a pass-through.
void showModePage();
// Called by a press handler of a ± button: while it is held, the press comes
// again, faster and faster, until the release.
void repeatTouch();
void processNextionRepeat();
// The slider `id` of `page` is under the finger, from its press to its
// release: its val is the finger's, and the firmware doesn't write it. The
// handler of the release hears of it after the hold has ended.
bool sliderHeld(uint8_t page, uint8_t id);
void escapeName(const char *name, char *text);
// Any text as display text: its first `length` characters at most, escaped
// in the same way. `escaped` holds 2 * length + 1.
void escapeText(const char *text, size_t length, char *escaped);
