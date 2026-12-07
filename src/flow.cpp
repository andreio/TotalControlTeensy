#include "flow.h"
#include "nextion_main.h"
#include "pedal_state.h"
#include "perf_pages.h"
#include "settings.h"
#include "storage.h"
#include "ui.h"

// The tiles of the editor after the six views.
const uint8_t TILE_CLEAR = 6;
const uint8_t TILE_DONE = 7;

static uint8_t flowCount = 1;
static uint8_t flow[FLOW_MAX] = {PRESETS_MODE};

static bool flowEditing = false;
// The block the next pick fills: the empty one after the flow, or one that
// was touched. FLOW_MAX when the flow is full and none is touched.
static uint8_t selectedBlock = 1;

static void storeFlow() { writeFlow(flowCount, flow); }

static void resetFlow() {
  flowCount = 1;
  flow[0] = PRESETS_MODE;
  storeFlow();
}

// A flow that can't be is Presets alone.
void loadFlow() {
  bool valid = readFlow(&flowCount, flow) && flowCount >= 1 &&
               flowCount <= FLOW_MAX && flow[0] == PRESETS_MODE;
  for (uint8_t i = 0; valid && i < flowCount; i++) {
    valid = flow[i] < FOOTSWITCH_MODE_COUNT;
  }
  if (!valid) {
    resetFlow();
  }
  if (pedalState.flowPosition >= flowCount) {
    pedalState.flowPosition = 0;
  }
}

void clearFlow() {
  resetFlow();
  pedalState.flowPosition = 0;
  savePedalState();
}

uint8_t flowLength() { return flowCount; }

static uint8_t nextFlowPosition() {
  return (pedalState.flowPosition + 1) % flowCount;
}

FOOTSWITCH_MODE nextFlowMode() {
  return (FOOTSWITCH_MODE)flow[nextFlowPosition()];
}

FOOTSWITCH_MODE firstFlowUserView() {
  for (uint8_t i = 0; i < flowCount; i++) {
    if (isViewMode(flow[i])) {
      return (FOOTSWITCH_MODE)flow[i];
    }
  }
  return VIEW_1_MODE;
}

void followFlow(FOOTSWITCH_MODE mode) {
  for (uint8_t i = 0; i < flowCount; i++) {
    if (flow[i] == mode) {
      pedalState.flowPosition = i;
      return;
    }
  }
}

// The view at a position of the flow: the position is set before the mode,
// so that a view that is in the flow twice keeps the second place.
static void showFlowPosition(uint8_t position) {
  pedalState.flowPosition = position;
  pedalState.footswitchMode = flow[position];
  savePedalState();
  showModeNow();
}

void showNextView() {
  if (flowCount < 2) {
    openFlowEditor();
  } else {
    showFlowPosition(nextFlowPosition());
  }
}

void showPreviousView() {
  if (flowCount > 1) {
    showFlowPosition((pedalState.flowPosition + flowCount - 1) % flowCount);
  }
}

void showFlowStart() {
  if (pedalState.flowPosition || pedalState.footswitchMode != PRESETS_MODE ||
      nextionPage != modePage()) {
    showFlowPosition(0);
  }
}

// The editor

static uint8_t emptyBlock() { return flowCount; }

void openFlowEditor() {
  flowEditing = true;
  selectedBlock = emptyBlock();
  showPage(FLOW_PAGE);
}

bool isFlowEditorOpen() { return flowEditing; }

void closeFlowEditor() { flowEditing = false; }

// The blocks of the flow and the empty one after it, which has no text; the
// rest is hidden.
// Each is shown or hidden outright: the page loads with all of them hidden.
static void updateFlowPage() {
  if (nextionPage != FLOW_PAGE) {
    return;
  }
  for (uint8_t i = 0; i < FLOW_MAX; i++) {
    NEXTION_PRINT("vis b%d,%d", i, i <= flowCount ? 1 : 0);
    if (i > flowCount) {
      continue;
    }
    NEXTION_PRINT("b%d.txt=\"%s\"", i,
                  i < flowCount ? footswitchModeLabel(flow[i]) : "");
    NEXTION_PRINT("b%d.picc=%d", i,
                  i == selectedBlock ? PIC_GEN_FLOW_SHEET_LIT
                                     : PIC_GEN_FLOW_SHEET_NORMAL);
  }
  if (selectedBlock == FLOW_MAX) {
    NEXTION_PRINT("hint.txt=\"FULL: TOUCH A BLOCK\"");
  } else if (selectedBlock < flowCount) {
    NEXTION_PRINT("hint.txt=\"PICK ANOTHER VIEW FOR IT\"");
  } else {
    NEXTION_PRINT("hint.txt=\"PICK WHAT COMES NEXT\"");
  }
}

// The page shows, asked for or opened by the display (the menu, the hint of
// a view page).
void showFlowPage() {
  if (!flowEditing) {
    flowEditing = true;
    selectedBlock = emptyBlock();
  }
  // What the two pairs do here; nothing while the pairs are off.
  NEXTION_PRINT("undoT.txt=\"%s\"", settings.footPairs ? "5+6 UNDO" : "");
  NEXTION_PRINT("doneT.txt=\"%s\"", settings.footPairs ? "7+8 DONE" : "");
  updateFlowPage();
}

// A view goes into the selected block; then the empty block is selected
// again.
static void pickFlowView(uint8_t view) {
  if (selectedBlock == FLOW_MAX) {
    return;
  }
  flow[selectedBlock] = view;
  if (selectedBlock == flowCount) {
    flowCount++;
  }
  selectedBlock = emptyBlock();
  storeFlow();
  updateFlowPage();
}

static void clearEditedFlow() {
  clearFlow();
  selectedBlock = emptyBlock();
  updateFlowPage();
}

void undoFlowBlock() {
  if (flowCount < 2) {
    return;
  }
  flowCount--;
  if (pedalState.flowPosition >= flowCount) {
    pedalState.flowPosition = 0;
    savePedalState();
  }
  selectedBlock = emptyBlock();
  storeFlow();
  updateFlowPage();
}

// The view at the pedal's place in the flow, if the flow still has it.
void finishFlowEditor() {
  flowEditing = false;
  showFlowPosition(pedalState.flowPosition < flowCount
                       ? pedalState.flowPosition
                       : 0);
}

void pressFlowTile(uint8_t tile) {
  if (tile < FOOTSWITCH_MODE_COUNT) {
    pickFlowView(tile);
  } else if (tile == TILE_CLEAR) {
    clearEditedFlow();
  } else if (tile == TILE_DONE) {
    finishFlowEditor();
  }
}

// A tile is its footswitch. A block that is touched is the one the next
// pick fills; the first is always Presets.
void onFlowTouch(uint8_t id, bool pressed) {
  if (pressed || !flowEditing) {
    return;
  }
  if (id >= FLOW_FS0 && id <= FLOW_FS7) {
    pressFlowTile(id - FLOW_FS0);
  } else if (id > FLOW_B0 && id <= FLOW_B7 && id - FLOW_B0 <= flowCount) {
    selectedBlock = id - FLOW_B0;
    updateFlowPage();
  }
}
