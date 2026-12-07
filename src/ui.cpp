#include "ui.h"
#include "flow.h"
#include "links.h"
#include "nextion_fonts.h"
#include "nextion_main.h"
#include "pedal_state.h"
#include "perf_pages.h"
#include "presets.h"
#include "quick_save.h"
#include "rack.h"
#include "settings.h"
#include "storage.h"
#include "tap.h"
#include "tile_text.h"
#include "view_page.h"

PseudoBank currentBank = {{}, "", 0};

uint8_t nextionPage = NO_PAGE;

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
  // A user view shows the bank, and its presets where a slot asks for them.
  updatePerfUser();
}

bool isActivePresetElsewhere() {
  return pedalState.hasActivePreset &&
         pedalState.activePreset / PRESETS_PER_BANK != currentBank.index;
}

// The bank is drawn quiet while the active preset is in another one: what
// sounds is not among these tiles.
static void updateNextionBankColor() {
  bool quiet = isActivePresetElsewhere();
  NEXTION_PRINT("pInf0.pco=%d",
                quiet ? NEXTION_MUTED_COLOR : NEXTION_TEXT_COLOR);
  NEXTION_PRINT("pInf1.pco=%d",
                quiet ? NEXTION_MUTED_COLOR : NEXTION_ACCENT_COLOR);
}

static void updateNextionBank() {
  char text[NAME_TEXT_SIZE];
  escapeName(currentBank.name, text);
  NEXTION_PRINT("pInf0.txt=\"%02d\"", currentBank.index);
  sendTileText("pInf1", FITTED_EXTRA, text, FIT_MAIN_BANK_W, FIT_MAIN_BANK_H);
}

// While a loop differs from the active scene and Save can write to it, Save
// is lit and the scene's tile pulses: bit i of blink is loop<i>.
static void updateNextionSave() {
  bool dirty = canQuickSave() && dirtyLoops();
  uint8_t tile = pedalState.activePreset % PRESETS_PER_BANK;
  NEXTION_PRINT("save.picc=%d",
                dirty ? PIC_GEN_MAIN_SHEET_LIT : PIC_GEN_MAIN_SHEET_NORMAL);
  NEXTION_PRINT("blink.val=%d", dirty ? 1 << tile : 0);
}

// A preset linked to a loop or a rack preset has that kind's look.
static uint8_t tilePicture(const Tile *tile) {
  switch (tile->kind) {
  case LINK_LOOP:
    return tile->lit ? PIC_MAIN_LOOP_LIT : PIC_MAIN_LOOP;
  case LINK_RACK:
    return tile->lit ? PIC_MAIN_RACK_LIT : PIC_MAIN_RACK;
  default:
    break;
  }
  return tile->lit ? PIC_GEN_MAIN_SHEET_LIT : PIC_GEN_MAIN_SHEET_NORMAL;
}

// An On/Off preset that is on shows its toggle name, when it has one; a
// linked preset the name of its target.
void updateNextionPresets() {
  if (nextionPage != MAIN_PAGE) {
    return;
  }
  for (uint8_t i = 0; i < PRESETS_PER_BANK; i++) {
    Tile tile;
    presetTile(currentBank.index * PRESETS_PER_BANK + i, &tile);
    char name[8];
    snprintf(name, sizeof(name), "loop%d", i);
    sendTileText(name, i, tile.text, FIT_MAIN_PRESET_W, FIT_MAIN_PRESET_H);
    NEXTION_PRINT("loop%d.picc=%d", i, tilePicture(&tile));
  }
  updateNextionBankColor();
  updateNextionSave();
}

// A linked preset is lit while its target is on: it follows the loops and
// the rack toggle.
static void updateNextionLinks() {
  for (uint8_t i = 0; i < PRESETS_PER_BANK; i++) {
    uint8_t index = currentBank.index * PRESETS_PER_BANK + i;
    if (!isPresetLinked(index)) {
      continue;
    }
    Tile tile;
    presetTile(index, &tile);
    NEXTION_PRINT("loop%d.picc=%d", i, tilePicture(&tile));
  }
}


// Lit when on; an orange name when it differs from the active preset. The
// other performance pages show the loops too.
void updateNextionLoops() {
  updatePerfPages();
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
  updateNextionLinks();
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

void showMain() { showMode(PRESETS_MODE); }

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
  // The one button for the views: what a tap of 7 + 8 does.
  case MAIN_PERF_U:
    showNextView();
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
