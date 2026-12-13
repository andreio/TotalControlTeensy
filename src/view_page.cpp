#include "view_page.h"
#include "assign_page.h"
#include "flow.h"
#include "links.h"
#include "nam_actions.h"
#include "nextion_fonts.h"
#include "nextion_main.h"
#include "pedal_state.h"
#include "perf_pages.h"
#include "presets.h"
#include "quick_save.h"
#include "rack.h"
#include "tap.h"
#include "tile_text.h"
#include "ui.h"

// How long a Save tile says SAVED.
const uint32_t SAVED_MS = 1500;
// viewT's own font (din28). The NAMplifire view's name needs the smallest
// fitted one.
const uint8_t VIEW_NAME_FONT = 5;

// Edit: a touch on a tile assigns its slot.
static bool viewEditing = false;
// Bit per slot: the footswitch of a function is down. Its tile is lit
// meanwhile.
static uint8_t heldFunctions = 0;
// A save by foot went through: the tile of this slot says so for a moment.
static bool savedShown = false;
static uint8_t savedSlot = 0;
static uint32_t savedAt = 0;
// The slot the assign page is setting.
static uint8_t assignedView = 0;
static uint8_t assignedSlot = 0;
static Link assignedLink;
// The NAMplifire view shows (nam_actions.h has been told), and LEARN is lit.
static bool namViewFollowed = false;
static bool learnLit = false;

static uint8_t shownView() { return pedalState.footswitchMode - VIEW_1_MODE; }

// A loop and a rack preset have a look of their own; a preset and an empty
// slot are the page's own tiles.
static uint8_t tilePicture(const Tile *tile) {
  switch (tile->kind) {
  case LINK_LOOP:
    return tile->lit ? PIC_VIEW_LOOP_LIT : PIC_VIEW_LOOP;
  case LINK_RACK:
    return tile->lit ? PIC_VIEW_RACK_LIT : PIC_VIEW_RACK;
  default:
    break;
  }
  return tile->lit ? PIC_GEN_PERF_USER_SHEET_LIT
                   : PIC_GEN_PERF_USER_SHEET_NORMAL;
}

static bool showsView() {
  return nextionPage == PERF_USER_PAGE && isViewMode(pedalState.footswitchMode);
}

static bool showsNamView() { return showsView() && shownView() == NAM_VIEW; }

// Learning belongs to the view: it ends when the view goes.
static void followNamView(bool shown) {
  if (shown == namViewFollowed) {
    return;
  }
  namViewFollowed = shown;
  if (shown) {
    namViewShown();
    return;
  }
  if (namLearning()) {
    namLearnStop();
  }
  namViewHidden();
}

void leaveViewPage() { followNamView(false); }

// LEARN is lit while learning.
static void updateLearnButton() {
  learnLit = namLearning();
  NEXTION_PRINT("learnB.picc=%d",
                learnLit ? PIC_PERFUSER_NAM_LIT : PIC_PERFUSER_NAM);
}

// The strip between the rows: the NAMplifire view has LEARN and its line
// where the other views have the bank and the loops. What the line says is
// nam_actions' to send.
// Each is said outright, the hidden ones first: a component that hides
// leaves the page's background behind it.
static void updateStrip() {
  bool nam = shownView() == NAM_VIEW;
  const char *const hidden[2][2] = {{"learnB", "learnT"}, {"bankT", "loopsT"}};
  const char *const shown[2][2] = {{"bankT", "loopsT"}, {"learnT", "learnB"}};
  for (uint8_t i = 0; i < 2; i++) {
    NEXTION_PRINT("vis %s,0", hidden[nam][i]);
  }
  for (uint8_t i = 0; i < 2; i++) {
    NEXTION_PRINT("vis %s,1", shown[nam][i]);
  }
  NEXTION_PRINT("viewT.font=%d", nam ? FIT_FONTS[0].id : VIEW_NAME_FONT);
  if (nam) {
    updateLearnButton();
  }
}

// A function has no state to show: its tile is lit while its switch is down.
static void updateTile(uint8_t slot) {
  Link link = viewSlot(shownView(), slot);
  Tile tile;
  linkTile(link, &tile);
  if (link.type == LINK_FUNCTION) {
    tile.lit = heldFunctions & (1 << slot);
    if (savedShown && slot == savedSlot && link.target == FUNCTION_SAVE) {
      strlcpy(tile.text, "SAVED", sizeof(tile.text));
    }
  }
  char name[8];
  snprintf(name, sizeof(name), "fs%d", slot);
  sendTileText(name, slot, tile.text, FIT_VIEW_TILE_W, FIT_VIEW_TILE_H,
               FIT_VIEW_LINE_H);
  NEXTION_PRINT("fs%d.picc=%d", slot, tilePicture(&tile));
}

void updatePerfUser() {
  if (!showsView()) {
    return;
  }
  char text[NAME_TEXT_SIZE];
  char loops[LIVE_LOOPS_TEXT_SIZE];
  for (uint8_t slot = 0; slot < VIEW_SLOTS; slot++) {
    updateTile(slot);
  }
  if (shownView() == NAM_VIEW) {
    return;
  }
  // The bank: a slot may be a preset of whichever bank is shown. As on main,
  // it is drawn quiet while the active preset is in another one.
  escapeName(currentBank.name, text);
  NEXTION_PRINT("bankT.txt=\"%02d %s\"", currentBank.index, text);
  NEXTION_PRINT("bankT.pco=%d", isActivePresetElsewhere()
                                    ? NEXTION_MUTED_COLOR
                                    : NEXTION_ACCENT_COLOR);
  liveLoopsText(loops);
  NEXTION_PRINT("loopsT.txt=\"%s\"", loops);
}

void updatePerfUserTempo() {
  if (!showsView()) {
    return;
  }
  for (uint8_t slot = 0; slot < VIEW_SLOTS; slot++) {
    Link link = viewSlot(shownView(), slot);
    if (link.type == LINK_FUNCTION && link.target == FUNCTION_TAP) {
      updateTile(slot);
    }
  }
}

void holdViewFunction(uint8_t slot, bool held) {
  if (held) {
    heldFunctions |= 1 << slot;
  } else {
    heldFunctions &= ~(1 << slot);
  }
  if (showsView()) {
    updateTile(slot);
  }
}

void showViewSaved(uint8_t slot) {
  savedShown = true;
  savedSlot = slot;
  savedAt = millis();
  if (showsView()) {
    updateTile(slot);
  }
}

// Learn ends by itself, too.
void processPerfUser() {
  if (showsNamView() && namLearning() != learnLit) {
    updateLearnButton();
  }
  if (!savedShown || millis() - savedAt < SAVED_MS) {
    return;
  }
  savedShown = false;
  if (showsView()) {
    updateTile(savedSlot);
  }
}

void showPerfUserPage() {
  if (!showsView()) {
    followNamView(false);
    return;
  }
  NEXTION_PRINT("edit.picc=%d", viewEditing ? PIC_GEN_PERF_USER_SHEET_LIT
                                            : PIC_GEN_PERF_USER_SHEET_NORMAL);
  updateStrip();
  followNamView(shownView() == NAM_VIEW);
  updateViewName();
  updatePerfUser();
}

void closeViewEdit() { viewEditing = false; }

void onViewWritten(uint8_t view) {
  if (isViewMode(pedalState.footswitchMode) && view == shownView()) {
    updatePerfUser();
  }
}

// A touch reports when it ends: a bank function steps once, and Save does
// what the Save button of main does, questions included.
static void tapFunction(uint8_t function) {
  switch (function) {
  case FUNCTION_BANK_DOWN:
    stepBankOrRackPage(-1);
    break;
  case FUNCTION_BANK_UP:
    stepBankOrRackPage(1);
    break;
  case FUNCTION_NEXT_VIEW:
    showNextView();
    break;
  case FUNCTION_TAP:
    updateTap();
    break;
  case FUNCTION_SAVE:
    quickSave();
    break;
  }
}

// A tile does what its footswitch does on a short press. A momentary target
// is toggled: a touch has no hold. While learning, a tile of the NAMplifire
// view takes what was learned, as its footswitch would.
static void tapSlot(uint8_t index) {
  if (shownView() == NAM_VIEW && namLearning() && namLearnPress(index)) {
    return;
  }
  Link slot = resolveLink(viewSlot(shownView(), index));
  switch (slot.type) {
  case LINK_FUNCTION:
    tapFunction(slot.target);
    break;
  case LINK_LOOP:
    toggleRackState(slot.target);
    break;
  case LINK_RACK:
    toggleRackPreset(slot.target);
    break;
  case LINK_PRESET:
    if (pressPreset(slot.target)) {
      firePresetAction(slot.target, RELEASE);
    }
    break;
  case LINK_NAM_BLOCK:
  case LINK_NAM_PRESET:
  case LINK_NAM_FUNCTION:
    slot.momentary = 0;
    namLinkPressed(slot);
    namLinkReleased(slot);
    break;
  }
}

// A slot is stored on every change.
static void storeAssignedSlot() {
  setViewSlot(assignedView, assignedSlot, assignedLink);
}

// "VIEW 2 SW 5", "NAM SW 5". (Room for more than the page takes: the
// compiler can't know how small the two numbers are.)
static void assignSlot(uint8_t slot) {
  char caption[ASSIGN_CAPTION_SIZE + 4];
  assignedView = shownView();
  assignedSlot = slot;
  assignedLink = viewSlot(assignedView, slot);
  if (assignedView == NAM_VIEW) {
    snprintf(caption, sizeof(caption), "NAM SW %d", slot + 1);
  } else {
    snprintf(caption, sizeof(caption), "VIEW %d SW %d", assignedView + 1,
             slot + 1);
  }
  openAssign(&assignedLink, true, caption, PERF_USER_PAGE, storeAssignedSlot);
}

static void toggleViewEdit() {
  viewEditing = !viewEditing;
  NEXTION_PRINT("edit.picc=%d", viewEditing ? PIC_GEN_PERF_USER_SHEET_LIT
                                            : PIC_GEN_PERF_USER_SHEET_NORMAL);
}

void onPerfUserTouch(uint8_t id, bool pressed) {
  if (pressed || !isViewMode(pedalState.footswitchMode)) {
    return;
  }
  switch (id) {
  case PERF_USER_VIEW_T:
    showNextView();
    break;
  case PERF_USER_FS0:
  case PERF_USER_FS1:
  case PERF_USER_FS2:
  case PERF_USER_FS3:
  case PERF_USER_FS4:
  case PERF_USER_FS5:
  case PERF_USER_FS6:
  case PERF_USER_FS7:
    if (viewEditing) {
      assignSlot(id - PERF_USER_FS0);
    } else {
      tapSlot(id - PERF_USER_FS0);
    }
    break;
  case PERF_USER_EDIT:
    toggleViewEdit();
    break;
  // LEARN starts learning, or stops it.
  case PERF_USER_LEARN_B:
    if (shownView() == NAM_VIEW) {
      if (namLearning()) {
        namLearnStop();
      } else {
        namLearnStart();
      }
      updateLearnButton();
    }
    break;
  case PERF_USER_MENU:
    showPage(MENU_PAGE);
    break;
  }
}
