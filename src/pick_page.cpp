#include "pick_page.h"
#include "nextion_main.h"
#include "pedal_state.h"
#include "perf_pages.h"
#include "storage.h"
#include "ui.h"
#ifdef AMPLIFIRE_LINK
#include "amplifire_pages.h"
#endif

static bool pickRack = false;
// Which 8 the page shows.
static uint8_t pickBank = 0;
static uint8_t *pickChoice = nullptr;
static uint8_t pickReturnPage = MESSAGE_PAGE;
static void (*pickChanged)() = nullptr;

// The page's own Back runs `page sys2`.
void openPick(bool rack, uint8_t *choice, uint8_t returnPage,
              void (*onPicked)()) {
  pickRack = rack;
  pickChoice = choice;
  pickReturnPage = returnPage;
  pickChanged = onPicked;
  pickBank = *choice / PRESETS_PER_BANK % BANK_COUNT;
  NEXTION_PRINT("sys2=%d", returnPage);
  showPage(PICK_PAGE);
}

// A rack preset without a name shows its number, a preset its label.
static void pickName(uint8_t index, char *text) {
  PresetName name = {};
  if (pickRack) {
    readRackPresetName(index, name);
  } else {
    readControllerPresetName(index, name);
  }
  escapeName(name, text);
  if (text[0]) {
    return;
  }
  if (pickRack) {
    snprintf(text, NAME_TEXT_SIZE, "%03d", index);
  } else {
    presetLabel(index, text);
  }
}

// The choice is lit.
static void updatePickPage() {
  if (nextionPage != PICK_PAGE || !pickChoice) {
    return;
  }
  PresetName name = {};
  char text[NAME_TEXT_SIZE];
  uint8_t first = pickBank * PRESETS_PER_BANK;
  if (pickRack) {
    NEXTION_PRINT("topF0.txt=\"RACK PRESET\"");
    NEXTION_PRINT("bankT.txt=\"%03d-%03d\"", first,
                  first + PRESETS_PER_BANK - 1);
    NEXTION_PRINT("bankName.txt=\"\"");
  } else {
    readControllerBankName(pickBank, name);
    escapeName(name, text);
    NEXTION_PRINT("topF0.txt=\"PRESET\"");
    NEXTION_PRINT("bankT.txt=\"BANK %02d\"", pickBank);
    NEXTION_PRINT("bankName.txt=\"%s\"", text);
  }
  for (uint8_t i = 0; i < PRESETS_PER_BANK; i++) {
    pickName(first + i, text);
    NEXTION_PRINT("p%d.txt=\"%s\"", i, text);
    NEXTION_PRINT("p%d.picc=%d", i,
                  first + i == *pickChoice ? PIC_GEN_PICK_SHEET_LIT
                                           : PIC_GEN_PICK_SHEET_NORMAL);
  }
}

void showPickPage() { updatePickPage(); }

static void stepPickBank(int8_t step) {
  pickBank = (BANK_COUNT + pickBank + step) % BANK_COUNT;
  repeatTouch();
  updatePickPage();
}

void onPickTouch(uint8_t id, bool pressed) {
  if (!pickChoice) {
    return;
  }
  if (pressed) {
    if (id == PICK_BANK_M || id == PICK_BANK_P) {
      stepPickBank(id == PICK_BANK_P ? 1 : -1);
    }
    return;
  }
  if (id == PICK_BACK) {
    showPage(pickReturnPage);
  } else if (id == PICK_HOME) {
    showHome();
  } else if (id >= PICK_P0 && id < PICK_P0 + PRESETS_PER_BANK) {
    *pickChoice = pickBank * PRESETS_PER_BANK + id - PICK_P0;
    pickChanged();
    showPage(pickReturnPage);
  }
}

bool isPickingPage(uint8_t page) {
#ifdef AMPLIFIRE_LINK
  if (isAmplifirePickPage(page)) {
    return true;
  }
#endif
  return page == PICK_PAGE;
}
