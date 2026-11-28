#include "ui.h"
#include "nextion_main.h"
#include "storage.h"
#include "tap.h"

PseudoBank currentBank = {{}, "", 0};

uint8_t nextionPage = 0;
uint8_t nextionBlinks[3] = {0, 0, 0};

// UI

void selectBank(uint8_t index) {
  index = (16 + index) % 16;
  fram.read(CONTROLLER_PRESETS_ADDRESS + sizeof(ControllerPreset) * index * 8,
            (uint8_t *)&(currentBank.presets), sizeof(ControllerPreset) * 8);
  fram.read(CONTROLLER_BANK_NAMES_ADDRESS + sizeof(PresetName) * index,
            (uint8_t *)&(currentBank.name), sizeof(PresetName));
  currentBank.index = index;
  updateUI();
}

void updateUI() {
  switch (nextionPage) {
  case MAIN_PAGE:
    for (int i = 0; i < 8; i++) {
      NEXTION_PRINT("loop%d.txt=\"%s\"", i, currentBank.presets[i].presetName);
    }
    NEXTION_PRINT("pInf0.txt=\"Bank %d\"", currentBank.index);
    NEXTION_PRINT("pInf1.txt=\"%s\"", currentBank.name);
    break;

  case PERF1_PAGE:
    PresetName loopNames[8] = {};
    fram.read(RACK_LOOP_NAMES_ADDRESS, (uint8_t *)loopNames,
              sizeof(PresetName) * 8);
    for (int i = 0; i < 8; i++) {
      NEXTION_PRINT("loop%d.txt=\"%s\"", i, loopNames[i]);
    }
    break;
  }
}

void setNextionPageAbsolute(uint8_t page) {
  NEXTION_PRINT("page %d", page);
  nextionPage = page;
  updateUI();
  updateNextionBlinks();
  sendTap();
}

void setNextionPageRolled(uint8_t page) {
  setNextionPageAbsolute((3 + page) % 3);
}

void updateNextionBlink(uint8_t index) {
  nextionBlinks[nextionPage] = nextionBlinks[nextionPage] ^ (1 << index);
  updateNextionBlinks();
}

void updateNextionBlinks() {
  NEXTION_PRINT("blink.val=%d", nextionBlinks[nextionPage]);
}
