#include "rack_editor.h"
#include "confirm.h"
#include "loops_page.h"
#include "nextion_main.h"
#include "pedal_state.h"
#include "rack.h"
#include "storage.h"
#include "ui.h"

const size_t RACK_CAPTION_SIZE = 11;    // topF0 holds 10 characters
const size_t RACK_LOOPS_TEXT_SIZE = 21; // rpLoops holds 20

uint8_t rackIndex = 0;
bool rackEditing = false;
bool rackEdited = false;
RackPreset editRack;
PresetName editRackBank = {};
// A step to another rack preset that waits for "Save changes?".
int8_t pendingRackStep = 0;
// The page the user left with unsaved edits, to go back to on Cancel.
uint8_t rackLeftPage = RACK_PAGE;

static void loadEditedRack() {
  readRackPreset(rackIndex, &editRack);
  readRackBankName(rackIndex / PRESETS_PER_BANK, editRackBank);
  rackEdited = false;
}

// "RACK 012"
static void rackCaption(char *caption) {
  snprintf(caption, RACK_CAPTION_SIZE, "RACK %03d", rackIndex);
}

// "1 2 4 S1": the loops that are on, by number.
static void rackLoopsText(char *text) {
  text[0] = '\0';
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    if (editRack.loops[i] != SET) {
      continue;
    }
    char loop[4];
    if (i < RACK_LOOPS) {
      snprintf(loop, sizeof(loop), "%d", i + 1);
    } else {
      snprintf(loop, sizeof(loop), "S%d", i - RACK_LOOPS + 1);
    }
    if (text[0]) {
      strlcat(text, " ", RACK_LOOPS_TEXT_SIZE);
    }
    strlcat(text, loop, RACK_LOOPS_TEXT_SIZE);
  }
  if (!text[0]) {
    strlcpy(text, "-", RACK_LOOPS_TEXT_SIZE);
  }
}

static void updateRackPage() {
  if (nextionPage != RACK_PAGE) {
    return;
  }
  char text[NAME_TEXT_SIZE];
  char loops[RACK_LOOPS_TEXT_SIZE];
  NEXTION_PRINT("rpT.txt=\"%03d\"", rackIndex);
  escapeName(editRack.presetName, text);
  NEXTION_PRINT("rpName.txt=\"%s\"", text);
  escapeName(editRackBank, text);
  NEXTION_PRINT("rpBank.txt=\"%s\"", text);
  rackLoopsText(loops);
  NEXTION_PRINT("rpLoops.txt=\"%s\"", loops);
}

void showRackPage() {
  if (!rackEditing) {
    loadEditedRack();
    rackEditing = true;
  }
  updateRackPage();
}

static void saveEditedRack() {
  writeRackPreset(rackIndex, &editRack);
  writeRackBankName(rackIndex / PRESETS_PER_BANK, editRackBank);
  rackEdited = false;
  updateRackPage();
}

static void stepRackPreset(int8_t step) {
  rackIndex = (PRESET_COUNT + rackIndex + step) % PRESET_COUNT;
  loadEditedRack();
  updateRackPage();
}

static void saveAndStep() {
  saveEditedRack();
  stepRackPreset(pendingRackStep);
}

static void askBeforeStep(int8_t step) {
  char caption[RACK_CAPTION_SIZE];
  char detail[48];
  rackCaption(caption);
  snprintf(detail, sizeof(detail), "%s has unsaved changes.", caption);
  pendingRackStep = step;
  askConfirm("Save changes?", detail, saveAndStep, nullptr, RACK_PAGE);
}

static void onRackStep(int8_t step) {
  if (rackEdited) {
    askBeforeStep(step);
    return;
  }
  stepRackPreset(step);
  repeatTouch();
}

static void revertEditedRack() {
  loadEditedRack();
  updateRackPage();
}

static void askRevertRack() {
  if (!rackEdited) {
    return;
  }
  char caption[RACK_CAPTION_SIZE];
  char title[32];
  rackCaption(caption);
  snprintf(title, sizeof(title), "Revert %s?", caption);
  askConfirm(title, "Its unsaved changes are lost.", revertEditedRack, nullptr,
             RACK_PAGE);
}

// "Send" tries the rack preset on the rack, like loops touched by hand.
void onRackTouch(uint8_t id, bool pressed) {
  if (pressed) {
    if (id == RACK_RP_M || id == RACK_RP_P) {
      onRackStep(id == RACK_RP_P ? 1 : -1);
    }
    return;
  }
  switch (id) {
  case RACK_RP_SEND:
    setRackLoops(applyLoopToggles(pedalState.loops, editRack.loops));
    break;
  case RACK_RP_REVERT:
    askRevertRack();
    break;
  case RACK_RP_SAVE:
    saveEditedRack();
    break;
  }
}

void onRackText(uint8_t id, const char *text) {
  char *name;
  switch (id) {
  case RACK_RP_NAME:
    name = editRack.presetName;
    break;
  case RACK_RP_BANK:
    name = editRackBank;
    break;
  default:
    return;
  }
  memset(name, 0, sizeof(PresetName));
  strlcpy(name, text, sizeof(PresetName));
  rackEdited = true;
}

void editRackPresetLoops() {
  char caption[RACK_CAPTION_SIZE];
  rackCaption(caption);
  editLoops(editRack.loops, true, caption, &rackEdited);
}

static bool isRackEditorPage(uint8_t page) {
  return page == RACK_PAGE || page == LOOPS_PAGE || page == CONFIRM_PAGE;
}

static void keepEditingRack() {
  rackEditing = true;
  showPage(rackLeftPage);
}

bool leaveRackEditor(uint8_t page, uint8_t previous) {
  if (!rackEditing || isRackEditorPage(page)) {
    return false;
  }
  rackEditing = false;
  if (!rackEdited) {
    return false;
  }
  rackLeftPage = previous;
  char caption[RACK_CAPTION_SIZE];
  char detail[48];
  rackCaption(caption);
  snprintf(detail, sizeof(detail), "%s has unsaved changes.", caption);
  askConfirm("Save changes?", detail, saveEditedRack, keepEditingRack, page);
  return true;
}

void closeRackEditor() {
  rackEditing = false;
  rackEdited = false;
}
