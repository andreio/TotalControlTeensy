#include "ui.h"
#include "nextion_main.h"
#include "pedal_state.h"
#include "presets.h"
#include "quick_save.h"
#include "rack.h"
#include "storage.h"
#include "tap.h"

PseudoBank currentBank = {{}, "", 0};

uint8_t nextionPage = 0;

// UI

void selectBank(uint8_t index) {
  index = (BANK_COUNT + index) % BANK_COUNT;
  readControllerBank(index, currentBank.presets);
  readControllerBankName(index, currentBank.name);
  currentBank.index = index;
  if (pedalState.bank != index) {
    pedalState.bank = index;
    savePedalState();
  }
  updateUI();
}

static void updateNextionBank() {
  char text[NAME_TEXT_SIZE];
  escapeName(currentBank.name, text);
  NEXTION_PRINT("pInf0.txt=\"%02d\"", currentBank.index);
  NEXTION_PRINT("pInf1.txt=\"%s\"", text);
}

static void updateNextionSave() {
  bool lit = canQuickSave() && dirtyLoops();
  NEXTION_PRINT("save.picc=%d",
                lit ? PIC_GEN_MAIN_SHEET_LIT : PIC_GEN_MAIN_SHEET_NORMAL);
}

// An On/Off preset that is on shows its toggle name, when it has one.
void updateNextionPresets() {
  if (nextionPage != MAIN_PAGE) {
    return;
  }
  for (uint8_t i = 0; i < PRESETS_PER_BANK; i++) {
    uint8_t index = currentBank.index * PRESETS_PER_BANK + i;
    const ControllerPreset *preset = &currentBank.presets[i];
    bool toggled = isPresetOn(index) && preset->toggleName[0];
    char text[NAME_TEXT_SIZE];
    escapeName(toggled ? preset->toggleName : preset->presetName, text);
    NEXTION_PRINT("loop%d.txt=\"%s\"", i, text);
    NEXTION_PRINT("loop%d.picc=%d", i,
                  isPresetLit(index) ? PIC_GEN_MAIN_SHEET_LIT
                                     : PIC_GEN_MAIN_SHEET_NORMAL);
  }
  updateNextionSave();
}

// Lit when on; an orange name when it differs from the active preset.
void updateNextionLoops() {
  if (nextionPage != MAIN_PAGE) {
    return;
  }
  uint16_t dirty = dirtyLoops();
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    bool on = pedalState.loops & (1 << i);
    NEXTION_PRINT("r%d.picc=%d", i,
                  on ? PIC_GEN_MAIN_SHEET_LIT : PIC_GEN_MAIN_SHEET_NORMAL);
    NEXTION_PRINT("r%d.pco=%d", i,
                  dirty & (1 << i) ? NEXTION_ACCENT_COLOR : NEXTION_LOOP_COLOR);
  }
  updateNextionSave();
}

static void updateNextionLoopNames() {
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    PresetName name;
    char text[NAME_TEXT_SIZE];
    readLoopName(i, name);
    escapeName(name, text);
    NEXTION_PRINT("r%d.txt=\"%s\"", i, text);
  }
}

void updateUI() {
  if (nextionPage != MAIN_PAGE) {
    return;
  }
  updateNextionBank();
  updateNextionLoopNames();
  updateNextionPresets();
  updateNextionLoops();
  sendTap();
}

void showMain() {
  showPage(MAIN_PAGE);
  updateUI();
}

// r0-r4 and r5-r8 have ids on either side of the free id 16.
static uint8_t loopOfComponent(uint8_t id) {
  return id < MAIN_R5 ? id - MAIN_R0 : id - MAIN_R5 + 5;
}

void onMainTouch(uint8_t id, bool pressed) {
  if (pressed) {
    if (id == MAIN_P_INF2) {
      updateTap();
    }
    return;
  }
  switch (id) {
  case MAIN_BANK_UP:
    selectBank(currentBank.index + 1);
    break;
  case MAIN_BANK_DOWN:
    selectBank(currentBank.index - 1);
    break;
  case MAIN_SAVE:
    quickSave();
    break;
  case MAIN_R0:
  case MAIN_R1:
  case MAIN_R2:
  case MAIN_R3:
  case MAIN_R4:
  case MAIN_R5:
  case MAIN_R6:
  case MAIN_R7:
  case MAIN_R8:
    toggleRackState(loopOfComponent(id));
    break;
  // A preset tile fires like a footswitch tapped: press, then release.
  case MAIN_LOOP0:
  case MAIN_LOOP1:
  case MAIN_LOOP2:
  case MAIN_LOOP3:
  case MAIN_LOOP4:
  case MAIN_LOOP5:
  case MAIN_LOOP6:
  case MAIN_LOOP7: {
    uint8_t index = currentBank.index * PRESETS_PER_BANK + id - MAIN_LOOP0;
    if (pressPreset(index)) {
      firePresetAction(index, RELEASE);
    }
    break;
  }
  }
}

void presetLabel(uint8_t index, char *label) {
  snprintf(label, PRESET_LABEL_SIZE, "B%02d %c", index / PRESETS_PER_BANK,
           'A' + index % PRESETS_PER_BANK);
}
