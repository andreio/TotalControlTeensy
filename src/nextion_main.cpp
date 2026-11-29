#include "nextion_main.h"
#include "confirm.h"
#include "loops_page.h"
#include "preset_editor.h"
#include "rack_editor.h"
#include "settings_pages.h"
#include "ui.h"

// Long enough for the keyboard's report: 23, page, id, 8 characters, FF FF FF.
uint8_t nextionBuffer[24] = {};
uint8_t nextionBufferLength = 0;
uint8_t NTCount = 0;
const uint8_t MAX_NT = 3;

// The page that reported last: the one before it is where the user came from.
uint8_t shownPage = MAIN_PAGE;

// The touch being handled, and the ± button held down.
uint8_t touchPage = 0;
uint8_t touchId = 0;
bool repeating = false;
uint8_t repeatPage = 0;
uint8_t repeatId = 0;
uint8_t repeatCount = 0;
uint32_t lastRepeat = 0;

void processNextionTouch();
void processNextionBuffer();
void processNextionPage();
void processNextionText();

void updateNextionBuffer() {
  while (NEXTION.available()) {
    uint8_t nextByte = NEXTION.read();
    if (nextionBufferLength == sizeof(nextionBuffer)) { // noise
      nextionBufferLength = 0;
      NTCount = 0;
    }
    nextionBuffer[nextionBufferLength] = nextByte;
    nextionBufferLength++;
    if (nextByte == NT) {
      NTCount++;
    }
    if (NTCount == MAX_NT) {
      nextionBufferLength -= MAX_NT;
      processNextionBuffer();
      nextionBufferLength = 0;
      NTCount = 0;
      for (uint8_t i = 0; i < sizeof(nextionBuffer); i++) {
        nextionBuffer[i] = 0;
      }
      return;
    }
  }
}

// The display's startup message is 00 00 00. (A single 00 is its "invalid
// instruction" answer; noise while it resets can add a 00 in front.)
static bool isStartupMessage() {
  for (uint8_t i = 0; i < nextionBufferLength; i++) {
    if (nextionBuffer[i]) {
      return false;
    }
  }
  return nextionBufferLength >= 3;
}

// The display (re)started on main: what was open on it is gone.
static void onDisplayRestarted() {
  closeConfirm();
  closePresetEditor();
  closeRackEditor();
  shownPage = MAIN_PAGE;
  showMain();
}

void processNextionBuffer() {
  NEXTION_RETURN nextionReturn = (NEXTION_RETURN)nextionBuffer[0];
  DEBUG_PRINTF("Nextion return: %d", nextionReturn);
  switch (nextionReturn) {
  case TOUCH_EVENT:
    processNextionTouch();
    break;
  case PAGE_EVENT:
    processNextionPage();
    break;
  case KEYBOARD_EVENT:
    processNextionText();
    break;
  case NEXTION_DISPLAY_INIT:
    if (isStartupMessage()) {
      onDisplayRestarted();
    }
    break;
  }
}

static void dispatchTouch(uint8_t page, uint8_t id, bool pressed) {
  touchPage = page;
  touchId = id;
  switch (page) {
  case MAIN_PAGE:
    onMainTouch(id, pressed);
    break;
  case PRESETS_PAGE:
    onPresetsTouch(id, pressed);
    break;
  case PRESET_PAGE:
    onPresetTouch(id, pressed);
    break;
  case MESSAGE_PAGE:
    onMessageTouch(id, pressed);
    break;
  case LOOPS_PAGE:
    onLoopsTouch(id, pressed);
    break;
  case RACK_PAGE:
    onRackTouch(id, pressed);
    break;
  case MIDI_PAGE:
    onMidiTouch(id, pressed);
    break;
  case TEMPO_PAGE:
    onTempoTouch(id, pressed);
    break;
  case DEVICE_PAGE:
    onDeviceTouch(id, pressed);
    break;
  case CONFIRM_PAGE:
    onConfirmTouch(id, pressed);
    break;
  }
}

void processNextionTouch() {
  if (nextionBufferLength < 4) {
    return;
  }
  uint8_t pageNumber = nextionBuffer[1];
  uint8_t id = nextionBuffer[2];
  bool pressed = nextionBuffer[3] == TOUCH_PRESS;

  DEBUG_PRINTF("Page %d; button: %d: state: %d", pageNumber, id, pressed);
  DEBUG_PRINTLN();
  if (!pressed || id != repeatId) {
    repeating = false;
  }
  // A touch on another page than the firmware's is old news.
  if (pageNumber != nextionPage) {
    return;
  }
  dispatchTouch(pageNumber, id, pressed);
}

// Fills the page that has just loaded, unless the user is leaving unsaved
// edits: then the firmware asks first.
static void onPageShown(uint8_t page, uint8_t previous) {
  if (page != CONFIRM_PAGE) {
    closeConfirm();
  }
  if (leavePresetEditor(page, previous) || leaveRackEditor(page, previous)) {
    return;
  }
  switch (page) {
  case MAIN_PAGE:
    updateUI();
    break;
  case PRESETS_PAGE:
    showPresetsPage(previous);
    break;
  case PRESET_PAGE:
    showPresetPage(previous);
    break;
  case MESSAGE_PAGE:
    showMessagePage();
    break;
  case LOOPS_PAGE:
    if (previous == MESSAGE_PAGE) {
      editMessageLoops();
    } else if (previous == RACK_PAGE) {
      editRackPresetLoops();
    }
    showLoopsPage();
    break;
  case RACK_PAGE:
    showRackPage();
    break;
  case LOOP_NAMES_PAGE:
    showLoopNamesPage();
    break;
  case MIDI_PAGE:
    showMidiPage();
    break;
  case TEMPO_PAGE:
    showTempoPage();
    break;
  case DEVICE_PAGE:
    showDevicePage();
    break;
  case CONFIRM_PAGE:
    showConfirmPage();
    break;
  }
}

void processNextionPage() {
  if (nextionBufferLength < 2) {
    return;
  }
  uint8_t previous = shownPage;
  shownPage = nextionBuffer[1];
  nextionPage = shownPage;
  repeating = false;
  DEBUG_PRINTF("Page %d shown, from %d\n", shownPage, previous);
  onPageShown(shownPage, previous);
}

void processNextionText() {
  if (nextionBufferLength < 3) {
    return;
  }
  uint8_t pageNumber = nextionBuffer[1];
  uint8_t id = nextionBuffer[2];
  PresetName text = {};
  memcpy(text, nextionBuffer + 3,
         min(nextionBufferLength - 3, (int)sizeof(PresetName) - 1));
  DEBUG_PRINTF("Page %d; field: %d: text: %s\n", pageNumber, id, text);
  if (pageNumber != nextionPage) {
    return;
  }
  switch (pageNumber) {
  case PRESETS_PAGE:
    onPresetsText(id, text);
    break;
  case PRESET_PAGE:
    onPresetText(id, text);
    break;
  case RACK_PAGE:
    onRackText(id, text);
    break;
  case LOOP_NAMES_PAGE:
    onLoopNameText(id, text);
    break;
  }
}

void showPage(uint8_t page) {
  NEXTION_PRINT("page %d", page);
  nextionPage = page;
}

void repeatTouch() {
  if (repeating && repeatPage == touchPage && repeatId == touchId) {
    return;
  }
  repeating = true;
  repeatPage = touchPage;
  repeatId = touchId;
  repeatCount = 0;
  lastRepeat = millis();
}

// The first repeat waits, then they speed up.
static uint32_t repeatDelay() {
  if (!repeatCount) {
    return 400;
  }
  return repeatCount < 10 ? 150 : 50;
}

void processNextionRepeat() {
  if (!repeating || millis() - lastRepeat < repeatDelay()) {
    return;
  }
  lastRepeat = millis();
  if (repeatCount < 255) {
    repeatCount++;
  }
  dispatchTouch(repeatPage, repeatId, true);
}

void escapeName(const char *name, char *text) {
  for (uint8_t i = 0; i < sizeof(PresetName) - 1 && name[i]; i++) {
    char c = name[i];
    if (c == '"' || c == '\\') {
      *text++ = '\\';
    }
    // The display's fonts are ASCII.
    *text++ = c >= 0x20 && c <= 0x7e ? c : '?';
  }
  *text = '\0';
}

// Extra transmit buffer: a 4 KB block of a display upload fits without
// blocking the pass-through.
static uint8_t nextionWriteBuffer[4096];

void setupNextion() {
  NEXTION.addMemoryForWrite(nextionWriteBuffer, sizeof(nextionWriteBuffer));
  NEXTION.begin(NEXTION_BAUD);
}
