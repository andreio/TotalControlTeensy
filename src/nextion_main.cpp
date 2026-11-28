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

void processNextionBuffer() {
  NEXTION_RETURN nextionReturn = (NEXTION_RETURN)nextionBuffer[0];
  switch (nextionReturn) {
  case TOUCH_EVENT:
    processNextionTouch();
    break;
  }
}

void processNextionTouch() {
  uint8_t pageNumber = nextionBuffer[1];
  NEXTION_BUTTONS button = (NEXTION_BUTTONS)nextionBuffer[2];
  bool toggle = nextionBuffer[3];

  Serial.printf("Page %d; button: %d: state: %d", pageNumber, button, toggle);
  Serial.println();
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

void setupNextion() {
  NEXTION.begin(NEXTION_LOW_BAUD);
  NEXTION_PRINT("baud=%d", NEXTION_HIGH_BAUD);
  NEXTION.end();
  NEXTION.begin(NEXTION_HIGH_BAUD);
  selectBank(0);
}