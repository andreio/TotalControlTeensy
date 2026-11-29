#include "nextion_main.h"
#include "rack.h"
#include "tap.h"
#include "ui.h"

uint8_t nextionBuffer[10] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
uint8_t nextionBufferLength = 0;
uint8_t NTCount = 0;
const uint8_t MAX_NT = 3;

void processNextionTouch();
void processNextionBuffer();

void updateNextionBuffer() {
  while (NEXTION.available()) {
    uint8_t nextByte = NEXTION.read();
    if (nextionBufferLength == sizeof(nextionBuffer)) { // noise
      nextionBufferLength = 0;
      NTCount = 0;
    }
    nextionBuffer[nextionBufferLength] = nextByte;
    nextionBufferLength++;
    if (nextByte == NT) {
      NTCount++;
    }
    if (NTCount == MAX_NT) {
      nextionBufferLength -= MAX_NT;
      processNextionBuffer();
      nextionBufferLength = 0;
      NTCount = 0;
      for (uint8_t i = 0; i < 10; i++) {
        nextionBuffer[i] = 0;
      }
      return;
    }
  }
}

// The display's startup message is 00 00 00. (A single 00 is its "invalid
// instruction" answer; noise while it resets can add a 00 in front.)
static bool isStartupMessage() {
  for (uint8_t i = 0; i < nextionBufferLength; i++) {
    if (nextionBuffer[i]) {
      return false;
    }
  }
  return nextionBufferLength >= 3;
}

void processNextionBuffer() {
  NEXTION_RETURN nextionReturn = (NEXTION_RETURN)nextionBuffer[0];
  DEBUG_PRINTF("Nextion return: %d", nextionReturn);
  switch (nextionReturn) {
  case TOUCH_EVENT:
    processNextionTouch();
    break;
  case NEXTION_DISPLAY_INIT: // the display (re)started: draw the page again
    if (isStartupMessage()) {
      setNextionPageAbsolute(nextionPage);
    }
    break;
  }
}

void processNextionTouch() {
  uint8_t pageNumber = nextionBuffer[1];
  NEXTION_BUTTONS button = (NEXTION_BUTTONS)nextionBuffer[2];
  bool toggle = nextionBuffer[3];

  DEBUG_PRINTF("Page %d; button: %d: state: %d", pageNumber, button, toggle);
  DEBUG_PRINTLN();
  switch (button) {
  case BANK_UP:
    if (!toggle && pageNumber == MAIN_PAGE) {
      selectBank(currentBank.index + 1);
    }

    break;
  case BANK_DOWN:
    if (!toggle && pageNumber == MAIN_PAGE) {
      selectBank(currentBank.index - 1);
    }
    break;
  case PAGE_LEFT:
    if (!toggle) {
    }
    setNextionPageRolled(nextionPage - 1);
    break;
  case PAGE_RIGHT:
    if (!toggle) {
      setNextionPageRolled(nextionPage + 1);
    }
    break;
  case TAP_BTN:
    updateTap();
    break;
  case L0:
    if (toggle) {
      return;
    }
    toggleRackState(0);
    break;
  case L1:
    if (toggle) {
      return;
    }
    toggleRackState(1);
    break;
  case L2:
    if (toggle) {
      return;
    }
    toggleRackState(2);
    break;
  case L3:
    if (toggle) {
      return;
    }
    toggleRackState(3);
    break;
  case L4:
    if (toggle) {
      return;
    }
    toggleRackState(4);
    break;
  case L5:
    if (toggle) {
      return;
    }
    toggleRackState(5);
    break;
  case L6:
    if (toggle) {
      return;
    }
    toggleRackState(6);
    break;
  case L7:
    if (toggle) {
      return;
    }
    toggleRackState(7);
    break;
  case L8:
    if (toggle) {
      return;
    }
    toggleRackState(8);
    break;
  }
}

// Extra transmit buffer: a 4 KB block of a display upload fits without
// blocking the pass-through.
static uint8_t nextionWriteBuffer[4096];

void setupNextion() {
  NEXTION.addMemoryForWrite(nextionWriteBuffer, sizeof(nextionWriteBuffer));
  NEXTION.begin(NEXTION_BAUD);
  selectBank(0);
}