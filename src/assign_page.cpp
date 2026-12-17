#include "assign_page.h"
#include "links.h"
#include "nam_actions.h"
#include "nextion_main.h"
#include "perf_pages.h"
#include "pick_page.h"
#include "ui.h"
#include "view_page.h"
#ifdef AMPLIFIRE_LINK
#include "amplifire_pages.h"
#endif

// kS0-kS8 are the types in the order of LINK_TYPE. A preset's link has the
// first three; kS3 (PRESET), kS4 (BANK), kS5 (FUNC) and the NAMplifire's
// kS6 (NAM BLOCK), kS7 (NAM PRESET) and kS8 (NAM FUNC) are for a slot of a
// view; a slot of the Looper view has NONE, NAM BLOCK and NAM PRESET.
const uint8_t TYPE_BUTTONS = 9;

static Link *assigned = nullptr;
static uint16_t assignTypes = ASSIGN_LINK_TYPES;
static char assignCaption[ASSIGN_CAPTION_SIZE] = "";
static uint8_t assignReturnPage = MAIN_PAGE;
static void (*assignChanged)() = nullptr;

void openAssign(Link *link, uint16_t types, const char *caption,
                uint8_t returnPage, void (*onChanged)()) {
  assigned = link;
  assignTypes = types;
  strlcpy(assignCaption, caption, sizeof(assignCaption));
  assignReturnPage = returnPage;
  assignChanged = onChanged;
  showPage(ASSIGN_PAGE);
}

// The pick page lists rack presets and presets; the NAMplifire's pages, with
// the link, its blocks, presets and functions.
static bool canPick() {
#ifdef AMPLIFIRE_LINK
  if (assigned->type == LINK_NAM_BLOCK || assigned->type == LINK_NAM_PRESET ||
      assigned->type == LINK_NAM_FUNCTION) {
    return true;
  }
#endif
  return assigned->type == LINK_RACK || assigned->type == LINK_PRESET;
}

// A loop, a rack preset and a NAMplifire block can be on only while the
// switch is held.
static bool canBeMomentary() {
  return assigned->type == LINK_LOOP || assigned->type == LINK_RACK ||
         assigned->type == LINK_NAM_BLOCK;
}

static bool offers(uint8_t type) {
  return type < TYPE_BUTTONS && (assignTypes >> type & 1);
}

// A NAMplifire block is one that can be switched on and off.
static bool isTarget(uint8_t type, uint8_t target) {
  return type != LINK_NAM_BLOCK || namOnParam(target) >= 0;
}

static void updateAssignTarget() {
  char text[LINK_TEXT_SIZE];
  char escaped[2 * LINK_TEXT_SIZE];
  linkTargetText(*assigned, text);
  escapeText(text, LINK_TEXT_SIZE - 1, escaped);
  NEXTION_PRINT("tgtT.txt=\"%s\"", escaped);
}

// The type, the target, and PICK and MOMENTARY, which are hidden where they
// don't apply.
static void updateAssignPage() {
  if (nextionPage != ASSIGN_PAGE || !assigned) {
    return;
  }
  for (uint8_t i = 0; i < TYPE_BUTTONS; i++) {
    if (offers(i)) {
      NEXTION_PRINT("kS%d.picc=%d", i,
                    assigned->type == i ? PIC_GEN_ASSIGN_SHEET_LIT
                                        : PIC_GEN_ASSIGN_SHEET_NORMAL);
    }
  }
  updateAssignTarget();
  NEXTION_PRINT("vis pickBtn,%d", canPick() ? 1 : 0);
  NEXTION_PRINT("vis mom,%d", canBeMomentary() ? 1 : 0);
  if (canBeMomentary()) {
    NEXTION_PRINT("mom.picc=%d", assigned->momentary
                                     ? PIC_GEN_ASSIGN_SHEET_LIT
                                     : PIC_GEN_ASSIGN_SHEET_NORMAL);
  }
}

// The types are shown or hidden here, each said outright: the page may load
// with them either way. NONE is always there.
void showAssignPage() {
  if (nextionPage != ASSIGN_PAGE || !assigned) {
    return;
  }
  NEXTION_PRINT("topF0.txt=\"%s\"", assignCaption);
  for (uint8_t i = 1; i < TYPE_BUTTONS; i++) {
    NEXTION_PRINT("vis kS%d,%d", i, offers(i) ? 1 : 0);
  }
  updateAssignPage();
}

// Another type starts from its first target, not momentary.
static void setAssignType(uint8_t type) {
  if (!offers(type) || assigned->type == type) {
    return;
  }
  uint8_t target = 0;
  while (target < linkTargetCount(type) && !isTarget(type, target)) {
    target++;
  }
  assigned->type = type;
  assigned->target = target;
  assigned->momentary = 0;
  assignChanged();
  updateAssignPage();
}

static void toggleMomentary() {
  if (!canBeMomentary()) {
    return;
  }
  assigned->momentary = !assigned->momentary;
  assignChanged();
  updateAssignPage();
}

// Round and round: after the last target comes the first.
static void stepAssignTarget(int8_t step) {
  uint8_t count = linkTargetCount(assigned->type);
  if (!count) {
    return;
  }
  uint8_t target = assigned->target;
  for (uint8_t i = 0; i < count; i++) {
    target = (count + target + step) % count;
    if (isTarget(assigned->type, target)) {
      break;
    }
  }
  assigned->target = target;
  assignChanged();
  repeatTouch();
  updateAssignTarget();
}

static void pickTarget() {
  switch (assigned->type) {
#ifdef AMPLIFIRE_LINK
  case LINK_NAM_BLOCK:
    pickAmpBlock(&assigned->target, ASSIGN_PAGE, assignChanged);
    return;
  case LINK_NAM_PRESET:
    pickAmpPreset(&assigned->target, ASSIGN_PAGE, assignChanged);
    return;
  case LINK_NAM_FUNCTION:
    pickAmpFunction(&assigned->target, ASSIGN_PAGE, assignChanged);
    return;
#endif
  default:
    openPick(assigned->type == LINK_RACK, &assigned->target, ASSIGN_PAGE,
             assignChanged);
    return;
  }
}

void onAssignTouch(uint8_t id, bool pressed) {
  if (!assigned) {
    return;
  }
  if (pressed) {
    if (id == ASSIGN_TGT_M || id == ASSIGN_TGT_P) {
      stepAssignTarget(id == ASSIGN_TGT_P ? 1 : -1);
    }
    return;
  }
  switch (id) {
  case ASSIGN_BACK:
    showPage(assignReturnPage);
    break;
  // Home is the end of setting a view's slots, if that is what this was.
  case ASSIGN_HOME:
    closeViewEdit();
    showHome();
    break;
  case ASSIGN_K_S0:
  case ASSIGN_K_S1:
  case ASSIGN_K_S2:
  case ASSIGN_K_S3:
  case ASSIGN_K_S4:
  case ASSIGN_K_S5:
    setAssignType(id - ASSIGN_K_S0);
    break;
  // The NAMplifire's kinds came later: their ids follow mom's.
  case ASSIGN_K_S6:
  case ASSIGN_K_S7:
  case ASSIGN_K_S8:
    setAssignType(LINK_NAM_BLOCK + id - ASSIGN_K_S6);
    break;
  case ASSIGN_MOM:
    toggleMomentary();
    break;
  case ASSIGN_PICK_BTN:
    if (canPick()) {
      pickTarget();
    }
    break;
  }
}
