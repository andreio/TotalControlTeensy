#include "perf_pages.h"
#include "amplifire_params.h"
#include "flow.h"
#include "links.h"
#include "nam_actions.h"
#include "nextion_fonts.h"
#include "nextion_main.h"
#include "pedal_state.h"
#include "presets.h"
#include "quick_save.h"
#include "rack.h"
#include "settings.h"
#include "storage.h"
#include "tile_text.h"
#include "ui.h"
#include "view_page.h"

const uint8_t RACK_PAGES = RACK_PRESET_COUNT / PRESETS_PER_BANK;

// Modes

bool isViewMode(uint8_t mode) {
  return mode >= VIEW_1_MODE && mode <= NAM_MODE;
}

const char *footswitchModeLabel(uint8_t mode) {
  static const char *const LABELS[FOOTSWITCH_MODE_COUNT] = {
      "PRESETS", "LOOPS", "RACK", "VIEW 1", "VIEW 2", "VIEW 3", "NAMPLIFIRE"};
  return mode < FOOTSWITCH_MODE_COUNT ? LABELS[mode] : "?";
}

uint8_t modePage() {
  switch (pedalState.footswitchMode) {
  case LOOPS_MODE:
    return PERF_LOOPS_PAGE;
  case RACK_MODE:
    return PERF_RACK_PAGE;
  case VIEW_1_MODE:
  case VIEW_2_MODE:
  case VIEW_3_MODE:
  case NAM_MODE:
    return PERF_USER_PAGE;
  }
  return MAIN_PAGE;
}

// The place in the view flow follows.
void setFootswitchMode(FOOTSWITCH_MODE mode) {
  if (pedalState.footswitchMode == mode) {
    return;
  }
  pedalState.footswitchMode = mode;
  followFlow(mode);
  savePedalState();
}

// From one user view to another the page stays: it is only filled again.
void showModeNow() {
  if (nextionPage == PERF_USER_PAGE && modePage() == PERF_USER_PAGE) {
    showPerfUserPage();
  } else {
    showPage(modePage());
  }
}

void showHome() { showPage(modePage()); }

void showMode(FOOTSWITCH_MODE mode) {
  if (pedalState.footswitchMode == mode && nextionPage == modePage()) {
    return;
  }
  setFootswitchMode(mode);
  showModeNow();
}

FOOTSWITCH_MODE viewModeToShow() {
  uint8_t mode = pedalState.footswitchMode;
  return isViewMode(mode) ? (FOOTSWITCH_MODE)mode : firstFlowUserView();
}

// viewT on a view page: the name of the view. A touch on it goes on in the
// flow, as a tap of 7 + 8 does. The NAMplifire view's also has the pedal's
// preset, and its status line.
void updateViewName() {
  if (pedalState.footswitchMode == NAM_MODE) {
    updateNamHeader();
    return;
  }
  NEXTION_PRINT("viewT.txt=\"%s\"",
                footswitchModeLabel(pedalState.footswitchMode));
}

// "NAMPLIFIRE 012 CLEAN": the pedal's preset numbered as the NAMplifire
// does, 1-128, and its name once it is known.
void updateNamHeader() {
  if (nextionPage != PERF_USER_PAGE || pedalState.footswitchMode != NAM_MODE) {
    return;
  }
  char text[LINE_TEXT_SIZE];
  char escaped[2 * LINE_TEXT_SIZE];
  int16_t preset = namPreset();
  char name[afp::kNameLen + 1] = "";
  if (preset < 0) {
    strlcpy(text, footswitchModeLabel(NAM_MODE), sizeof(text));
  } else if (namPresetName(preset, name) && name[0]) {
    snprintf(text, sizeof(text), "%s %03d %s", footswitchModeLabel(NAM_MODE),
             preset + 1, name);
  } else {
    snprintf(text, sizeof(text), "%s %03d", footswitchModeLabel(NAM_MODE),
             preset + 1);
  }
  escapeText(text, sizeof(text) - 1, escaped);
  NEXTION_PRINT("viewT.txt=\"%s\"", escaped);
  escapeText(namLearnLine(), LINE_TEXT_SIZE - 1, escaped);
  NEXTION_PRINT("learnT.txt=\"%s\"", escaped);
}

// Loops page: fs0-fs6 are L1-L7, fs7 is S1 and fs7s2 is S2, as the
// footswitches are in Loops mode.

// Lit when on; an orange name when it differs from the active scene, as on
// main.
static void updatePerfLoops() {
  if (nextionPage != PERF_LOOPS_PAGE) {
    return;
  }
  uint16_t dirty = dirtyLoops();
  for (uint8_t i = 0; i <= LOOP_S1; i++) {
    NEXTION_PRINT("fs%d.picc=%d", i,
                  pedalState.loops & (1 << i)
                      ? PIC_GEN_PERF_LOOPS_SHEET_LIT
                      : PIC_GEN_PERF_LOOPS_SHEET_NORMAL);
    NEXTION_PRINT("fs%d.pco=%d", i,
                  dirty & (1 << i) ? NEXTION_ACCENT_COLOR : NEXTION_LOOP_COLOR);
  }
  NEXTION_PRINT("fs7s2.picc=%d", pedalState.loops & (1 << LOOP_S2)
                                     ? PIC_GEN_PERF_LOOPS_SHEET_LIT
                                     : PIC_GEN_PERF_LOOPS_SHEET_NORMAL);
  NEXTION_PRINT("fs7s2.pco=%d", dirty & (1 << LOOP_S2) ? NEXTION_ACCENT_COLOR
                                                       : NEXTION_LOOP_COLOR);
  // Quick Save, as on main.
  bool lit = canQuickSave() && dirtyLoops();
  NEXTION_PRINT("save.picc=%d", lit ? PIC_GEN_PERF_LOOPS_SHEET_LIT
                                    : PIC_GEN_PERF_LOOPS_SHEET_NORMAL);
}

void showPerfLoopsPage() {
  if (nextionPage != PERF_LOOPS_PAGE) {
    return;
  }
  PresetName name;
  char text[NAME_TEXT_SIZE];
  for (uint8_t i = 0; i <= LOOP_S1; i++) {
    readLoopName(i, name);
    escapeName(name, text);
    // Switch 8 shares its place with S2: half a tile each.
    bool half = i == LOOP_S1;
    char tile[8];
    snprintf(tile, sizeof(tile), "fs%d", i);
    sendTileText(tile, i, text, half ? FIT_LOOPS_HALF_W : FIT_LOOPS_TILE_W,
                 half ? FIT_LOOPS_HALF_H : FIT_LOOPS_TILE_H);
  }
  readLoopName(LOOP_S2, name);
  escapeName(name, text);
  sendTileText("fs7s2", FITTED_EXTRA, text, FIT_LOOPS_HALF_W, FIT_LOOPS_HALF_H);
  updateViewName();
  updatePerfLoops();
}

// A tile does what its footswitch does on a short press.
void onPerfLoopsTouch(uint8_t id, bool pressed) {
  if (pressed) {
    return;
  }
  switch (id) {
  case PERF_LOOPS_VIEW_T:
    showNextView();
    break;
  case PERF_LOOPS_FS0:
  case PERF_LOOPS_FS1:
  case PERF_LOOPS_FS2:
  case PERF_LOOPS_FS3:
  case PERF_LOOPS_FS4:
  case PERF_LOOPS_FS5:
  case PERF_LOOPS_FS6:
  case PERF_LOOPS_FS7:
    toggleRackState(id - PERF_LOOPS_FS0);
    break;
  case PERF_LOOPS_FS7S2:
    toggleRackState(LOOP_S2);
    break;
  case PERF_LOOPS_SAVE:
    quickSave();
    break;
  case PERF_LOOPS_MENU:
    showPage(MENU_PAGE);
    break;
  }
}

// Rack page

void liveLoopsText(char *text) {
  text[0] = '\0';
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    if (!(pedalState.loops & (1 << i))) {
      continue;
    }
    char loop[4];
    if (i < RACK_LOOPS) {
      snprintf(loop, sizeof(loop), "%d", i + 1);
    } else {
      snprintf(loop, sizeof(loop), "S%d", i - RACK_LOOPS + 1);
    }
    if (text[0]) {
      strlcat(text, " ", LIVE_LOOPS_TEXT_SIZE);
    }
    strlcat(text, loop, LIVE_LOOPS_TEXT_SIZE);
  }
  if (!text[0]) {
    strlcpy(text, "-", LIVE_LOOPS_TEXT_SIZE);
  }
}

// The rack preset that is toggled on is lit.
static void updatePerfRack() {
  if (nextionPage != PERF_RACK_PAGE) {
    return;
  }
  char loops[LIVE_LOOPS_TEXT_SIZE];
  for (uint8_t i = 0; i < PRESETS_PER_BANK; i++) {
    uint8_t index = pedalState.rackPage * PRESETS_PER_BANK + i;
    NEXTION_PRINT("fs%d.picc=%d", i,
                  pedalState.rackToggle == index + 1
                      ? PIC_GEN_PERF_RACK_SHEET_LIT
                      : PIC_GEN_PERF_RACK_SHEET_NORMAL);
  }
  liveLoopsText(loops);
  NEXTION_PRINT("loopsT.txt=\"%s\"", loops);
}

// A rack preset without a name shows its number.
static void updatePerfRackNames() {
  if (nextionPage != PERF_RACK_PAGE) {
    return;
  }
  uint8_t first = pedalState.rackPage * PRESETS_PER_BANK;
  NEXTION_PRINT("pageT.txt=\"%03d-%03d\"", first, first + PRESETS_PER_BANK - 1);
  for (uint8_t i = 0; i < PRESETS_PER_BANK; i++) {
    PresetName name;
    char text[NAME_TEXT_SIZE];
    readRackPresetName(first + i, name);
    escapeName(name, text);
    if (!text[0]) {
      snprintf(text, sizeof(text), "%03d", first + i);
    }
    char tile[8];
    snprintf(tile, sizeof(tile), "fs%d", i);
    sendTileText(tile, i, text, FIT_RACK_TILE_W, FIT_RACK_TILE_H);
  }
}

void showPerfRackPage() {
  // The toggled rack preset may have been edited since.
  checkRackToggle();
  if (nextionPage == PERF_RACK_PAGE) {
    updateViewName();
  }
  updatePerfRackNames();
  updatePerfRack();
}

static void stepRackPage(int8_t step) {
  pedalState.rackPage = (RACK_PAGES + pedalState.rackPage + step) % RACK_PAGES;
  savePedalState();
  updatePerfRackNames();
  updatePerfRack();
}

void stepBankOrRackPage(int8_t step) {
  switch (pedalState.footswitchMode) {
  case LOOPS_MODE:
    break;
  case RACK_MODE:
    stepRackPage(step);
    break;
  default:
    selectBank(currentBank.index + step);
    break;
  }
}

void onPerfRackTouch(uint8_t id, bool pressed) {
  if (pressed) {
    if (id == PERF_RACK_PAGE_M || id == PERF_RACK_PAGE_P) {
      repeatTouch();
      stepRackPage(id == PERF_RACK_PAGE_P ? 1 : -1);
    }
    return;
  }
  switch (id) {
  case PERF_RACK_VIEW_T:
    showNextView();
    break;
  case PERF_RACK_FS0:
  case PERF_RACK_FS1:
  case PERF_RACK_FS2:
  case PERF_RACK_FS3:
  case PERF_RACK_FS4:
  case PERF_RACK_FS5:
  case PERF_RACK_FS6:
  case PERF_RACK_FS7:
    toggleRackPreset(pedalState.rackPage * PRESETS_PER_BANK + id -
                     PERF_RACK_FS0);
    break;
  case PERF_RACK_MENU:
    showPage(MENU_PAGE);
    break;
  }
}

void updatePerfPages() {
  updatePerfLoops();
  updatePerfRack();
  updatePerfUser();
}
