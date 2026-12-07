#include "loops_page.h"
#include "nextion_main.h"
#include "rack.h"
#include "ui.h"

const size_t LOOPS_CAPTION_SIZE = 11; // topF0 holds 10 characters

LOOP_TOGGLE *editedLoops = nullptr;
bool loopsOfRackPreset = false;
char loopsCaption[LOOPS_CAPTION_SIZE] = "";
bool *loopsEdited = nullptr;

void editLoops(LOOP_TOGGLE *loops, bool rackPreset, const char *caption,
               bool *edited) {
  editedLoops = loops;
  loopsOfRackPreset = rackPreset;
  strlcpy(loopsCaption, caption, sizeof(loopsCaption));
  loopsEdited = edited;
}

// A message's loop that it keeps has a picture of its own (a toggle, which
// the page can't show, looks the same).
static void updateLoop(uint8_t i) {
  LOOP_TOGGLE toggle = editedLoops[i];
  bool keep = !loopsOfRackPreset && toggle != SET && toggle != UNSET;
  if (keep) {
    NEXTION_PRINT("ls%d.picc=%d", i, PIC_LOOPS_KEEP);
  } else {
    NEXTION_PRINT("ls%d.picc=%d", i,
                  toggle == SET ? PIC_GEN_LOOPS_SHEET_LIT
                                : PIC_GEN_LOOPS_SHEET_NORMAL);
  }
  NEXTION_PRINT("ls%d.pco=%d", i, NEXTION_LOOP_COLOR);
}

void showLoopsPage() {
  if (nextionPage != LOOPS_PAGE || !editedLoops) {
    return;
  }
  NEXTION_PRINT("topF0.txt=\"%s\"", loopsCaption);
  if (loopsOfRackPreset) {
    NEXTION_PRINT("hint.txt=\"Tap a loop: on > off\"");
  } else {
    NEXTION_PRINT("hint.txt=\"Tap a loop: keep > on > off\"");
  }
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    PresetName name;
    char text[NAME_TEXT_SIZE];
    readLoopName(i, name);
    escapeName(name, text);
    NEXTION_PRINT("ls%d.txt=\"%s\"", i, text);
    updateLoop(i);
  }
}

// Messages: keep > on > off > keep (a toggle, which the page can't show,
// goes on next). Rack presets: on > off.
static LOOP_TOGGLE nextToggle(LOOP_TOGGLE toggle) {
  if (loopsOfRackPreset) {
    return toggle == SET ? UNSET : SET;
  }
  switch (toggle) {
  case SET:
    return UNSET;
  case UNSET:
    return UNCHANGED;
  case UNCHANGED:
  case TOGGLE:
    break;
  }
  return SET;
}

void onLoopsTouch(uint8_t id, bool pressed) {
  if (pressed || !editedLoops || id < LOOPS_LS0 || id > LOOPS_LS8) {
    return;
  }
  uint8_t i = id - LOOPS_LS0;
  editedLoops[i] = nextToggle(editedLoops[i]);
  *loopsEdited = true;
  updateLoop(i);
}
