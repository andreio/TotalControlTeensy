#include "nextion_main.h"
#include "assign_page.h"
#include "confirm.h"
#include "flow.h"
#include "looper.h"
#include "loops_page.h"
#include "pedal_state.h"
#include "perf_pages.h"
#include "pick_page.h"
#include "preset_editor.h"
#include "rack_editor.h"
#include "settings_pages.h"
#include "tile_text.h"
#include "ui.h"
#include "view_page.h"
#ifdef AMPLIFIRE_LINK
#include "amplifire_pages.h"
#endif

// Long enough for the keyboard's report: 23, page, id, 8 characters, FF FF FF
// (12 on amp). A slider's is 9 bytes: 25, page, id, event, two of val, FF FF
// FF; its val is below FF00, so its high byte is never an NT.
uint8_t nextionBuffer[24] = {};
uint8_t nextionBufferLength = 0;
// The NTs in a row at the end of what was read: three end a message.
uint8_t NTCount = 0;
const uint8_t MAX_NT = 3;
// More bytes came than a message has: the rest is dropped, up to its end.
bool nextionBufferOverflow = false;

// The page that reported last: the one before it is where the user came from.
uint8_t shownPage = MAIN_PAGE;
// The display starts on main and reports it, whatever page the pedal asked
// for meanwhile. That report is not the user going to main: it must not
// choose the Presets mode.
bool displayStarting = true;

// The pages the firmware has asked for that have not reported yet, and when
// it asked last. Until its last one reports, a report is of a page that is
// gone again already: it must not set the footswitch mode, nor be filled.
uint8_t pagesAsked = 0;
uint32_t pageAskedAt = 0;
// A page that hasn't reported after this long won't.
const uint32_t PAGE_TIMEOUT_MS = 500;
// The display has sent something since power-on.
bool displayAlive = false;

// The touch being handled, and the ± button held down.
uint8_t touchPage = 0;
uint8_t touchId = 0;
bool repeating = false;
uint8_t repeatPage = 0;
uint8_t repeatId = 0;
uint8_t repeatCount = 0;
uint32_t lastRepeat = 0;

// The slider under the finger, between its press and its release (id 0, the
// page itself, for none).
uint8_t heldSliderPage = 0;
uint8_t heldSliderId = 0;

void processNextionTouch();
void processNextionBuffer();
void processNextionPage();
void processNextionText();
void processNextionSlider();

// The display doesn't show the page it was asked for: it says so, or the
// page never reported. A display that is there but has no such page (an
// older display project) would leave the footswitches in a mode it can't
// show, and its touches unheard: Presets mode and main it is, kept for the
// next power-on. Main itself has nothing to fall back to, and without a
// display the footswitches go on as they are.
static void onPageMissing() {
  pagesAsked = 0;
  if (!displayAlive || nextionPage == MAIN_PAGE) {
    return;
  }
  closeConfirm();
  closePresetEditor();
  closeRackEditor();
  closeViewEdit();
  closeFlowEditor();
  setFootswitchMode(PRESETS_MODE);
  showPage(MAIN_PAGE);
}

// A message ends in three NTs in a row. A stray NT (a glitch on the idle line
// reads as one) or a lost byte costs one message at most: the next three NTs
// in a row put the reading back in step.
void updateNextionBuffer() {
  if (pagesAsked && millis() - pageAskedAt >= PAGE_TIMEOUT_MS) {
    onPageMissing();
  }
  while (NEXTION.available()) {
    uint8_t nextByte = NEXTION.read();
    // No message starts with an NT: one in front of a message is noise, or
    // what is left of a broken message.
    if (nextByte == NT && !nextionBufferLength) {
      continue;
    }
    if (nextionBufferLength < sizeof(nextionBuffer)) {
      nextionBuffer[nextionBufferLength++] = nextByte;
    } else { // noise
      nextionBufferOverflow = true;
    }
    NTCount = nextByte == NT ? NTCount + 1 : 0;
    if (NTCount < MAX_NT) {
      continue;
    }
    if (!nextionBufferOverflow) {
      nextionBufferLength -= MAX_NT;
      processNextionBuffer();
    }
    nextionBufferLength = 0;
    NTCount = 0;
    nextionBufferOverflow = false;
    memset(nextionBuffer, 0, sizeof(nextionBuffer));
    return;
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

// The page is filled when it reports, as any page: a display that is up
// already may show another one until then.
void showModePage() {
  displayStarting = true;
  showPage(modePage());
}

// The display (re)started on main: what was open on it is gone.
static void onDisplayRestarted() {
  closeConfirm();
  closePresetEditor();
  closeRackEditor();
  shownPage = MAIN_PAGE;
  showModePage();
}

void processNextionBuffer() {
  NEXTION_RETURN nextionReturn = (NEXTION_RETURN)nextionBuffer[0];
  displayAlive = true;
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
  case SLIDER_EVENT:
    processNextionSlider();
    break;
  case NEXTION_DISPLAY_INIT:
    if (isStartupMessage()) {
      onDisplayRestarted();
    }
    break;
  case INVALID_PAGE:
    if (pagesAsked) {
      onPageMissing();
    }
    break;
  // The display's own answers that ask nothing of the firmware.
  case FIRMWARE_ACK:
  case NEXTION_READY:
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
  case PERF_LOOPS_PAGE:
    onPerfLoopsTouch(id, pressed);
    break;
  case PERF_RACK_PAGE:
    onPerfRackTouch(id, pressed);
    break;
  case TYPES_PAGE:
    onTypesTouch(id, pressed);
    break;
  case PICK_PAGE:
    onPickTouch(id, pressed);
    break;
  case TAE_PAGE:
    onTaeTouch(id, pressed);
    break;
  case PERF_USER_PAGE:
    onPerfUserTouch(id, pressed);
    break;
  case ASSIGN_PAGE:
    onAssignTouch(id, pressed);
    break;
  case FLOW_PAGE:
    onFlowTouch(id, pressed);
    break;
  case PERF_LOOPER_PAGE:
    onPerfLooperTouch(id, pressed);
    break;
#ifdef AMPLIFIRE_LINK
  default:
    onAmplifireTouch(page, id, pressed);
    break;
#else
  // Without the link amp only says that there is no pedal: Back goes to the
  // menu, as with the link when nothing is picked.
  case AMP_PAGE:
    if (!pressed && id == AMP_BACK) {
      showPage(MENU_PAGE);
    }
    break;
#endif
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
  // The finger is on something else, or has let go: a slider's release that
  // got lost doesn't keep its val from the firmware. (A slider should report
  // no touch of its own; should it, its press keeps the hold.)
  if (!pressed || pageNumber != heldSliderPage || id != heldSliderId) {
    heldSliderId = 0;
  }
  // A touch on another page than the firmware's is old news.
  if (pageNumber != nextionPage) {
    return;
  }
  dispatchTouch(pageNumber, id, pressed);
}

bool sliderHeld(uint8_t page, uint8_t id) {
  return heldSliderId && heldSliderPage == page && heldSliderId == id;
}

// 25, page, id, event, the val's low and high byte. The device page's slider
// is the display's own business (brightness) and reports nothing.
void processNextionSlider() {
  if (nextionBufferLength < 6) {
    return;
  }
  uint8_t pageNumber = nextionBuffer[1];
  uint8_t id = nextionBuffer[2];
  uint8_t event = nextionBuffer[3];
  uint16_t value = nextionBuffer[4] | nextionBuffer[5] << 8;
  DEBUG_PRINTF("Page %d; slider: %d: event: %d: val: %d\n", pageNumber, id,
               event, value);
  repeating = false;
  // The release ends the hold before its handler runs: that one writes the
  // val the firmware settled on.
  heldSliderId = 0;
  if (pageNumber != nextionPage || !id) {
    return;
  }
  if (event != SLIDER_RELEASE) {
    heldSliderPage = pageNumber;
    heldSliderId = id;
  }
  switch (pageNumber) {
  case MESSAGE_PAGE:
    onMessageSlider(id, event, value);
    break;
  case TEMPO_PAGE:
    onTempoSlider(id, event, value);
    break;
#ifdef AMPLIFIRE_LINK
  default:
    onAmplifireSlider(pageNumber, id, event, value);
    break;
#endif
  }
}

// Fills the page that has just loaded, unless the user is leaving unsaved
// edits: then the firmware asks first.
static void onPageShown(uint8_t page, uint8_t previous) {
  forgetTileFonts();
  if (page != CONFIRM_PAGE) {
    closeConfirm();
  }
  if (page != FLOW_PAGE) {
    closeFlowEditor();
  }
  // The view's Edit lasts over the pages that set its slots. From a pick
  // the way back is assign: the view right after a pick is Home, which ends
  // it as any other page does. The Looper view's page has Edit too.
  bool viewPage = page == PERF_USER_PAGE || page == PERF_LOOPER_PAGE;
  if ((!viewPage && page != ASSIGN_PAGE && !isPickingPage(page)) ||
      (viewPage && isPickingPage(previous))) {
    closeViewEdit();
  }
  // Whichever page the user leaves a preset or a rack preset for, main or
  // another: unsaved edits are asked about first.
  if (leavePresetEditor(page, previous) || leaveRackEditor(page, previous)) {
    return;
  }
  // The performance page shown last is the footswitch mode, but for main:
  // the firmware sets Presets mode before it shows main. Home on a setup
  // page keeps the view: the display opens the view's page itself (`page
  // sys1`). Should main show in another mode all the same, it is sent on.
  switch (page) {
  case MAIN_PAGE:
    if (modePage() != MAIN_PAGE) {
      showPage(modePage());
    } else {
      updateUI();
    }
    break;
  case PERF_LOOPS_PAGE:
    setFootswitchMode(LOOPS_MODE);
    showPerfLoopsPage();
    break;
  case PERF_RACK_PAGE:
    setFootswitchMode(RACK_MODE);
    showPerfRackPage();
    break;
  case PERF_USER_PAGE:
    setFootswitchMode(viewModeToShow());
    showPerfUserPage();
    break;
  case PERF_LOOPER_PAGE:
    setFootswitchMode(LOOPER_MODE);
    showPerfLooperPage();
    break;
  case ASSIGN_PAGE:
    showAssignPage();
    break;
  case FLOW_PAGE:
    showFlowPage();
    break;
  case TYPES_PAGE:
    showTypesPage();
    break;
  case PICK_PAGE:
    showPickPage();
    break;
  case TAE_PAGE:
    showTaePage();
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
#ifdef AMPLIFIRE_LINK
  default:
    onAmplifirePageShown(page, previous);
    break;
#endif
  }
}

void processNextionPage() {
  if (nextionBufferLength < 2) {
    return;
  }
  uint8_t page = nextionBuffer[1];
  // Of the pages asked for, only the last one counts. With none asked for,
  // the display changed the page by itself (Home, Back, the keyboard).
  if (pagesAsked) {
    // The display is at work on them, one after the other.
    pagesAsked--;
    pageAskedAt = millis();
    if (pagesAsked || page != nextionPage) {
      return;
    }
  }
  if (displayStarting) {
    displayStarting = false;
    if (page == MAIN_PAGE && modePage() != MAIN_PAGE) {
      showPage(modePage());
      return;
    }
  }
  // The same page again while the confirm page is on its way (the display
  // and the pedal both opened it): the question stays.
  if (page == shownPage && page != CONFIRM_PAGE &&
      nextionPage == CONFIRM_PAGE) {
    return;
  }
  uint8_t previous = shownPage;
  shownPage = page;
  nextionPage = shownPage;
  repeating = false;
  heldSliderId = 0;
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
#ifdef AMPLIFIRE_LINK
  default:
    onAmplifireText(pageNumber, id);
    break;
#endif
  }
}

void showPage(uint8_t page) {
  NEXTION_PRINT("page %d", page);
  nextionPage = page;
  // A slider of the page that goes is no longer the finger's.
  heldSliderId = 0;
  // It loads with its design fonts.
  forgetTileFonts();
  if (pagesAsked < 255) {
    pagesAsked++;
  }
  pageAskedAt = millis();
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

void escapeText(const char *text, size_t length, char *escaped) {
  for (size_t i = 0; i < length && text[i]; i++) {
    char c = text[i];
    if (c == '"' || c == '\\') {
      *escaped++ = '\\';
    }
    // The display's fonts are ASCII.
    *escaped++ = c >= 0x20 && c <= 0x7e ? c : '?';
  }
  *escaped = '\0';
}

void escapeName(const char *name, char *text) {
  escapeText(name, sizeof(PresetName) - 1, text);
}

// Extra transmit buffer: a 4 KB block of a display upload fits without
// blocking the pass-through.
static uint8_t nextionWriteBuffer[4096];

void setupNextion() {
  NEXTION.addMemoryForWrite(nextionWriteBuffer, sizeof(nextionWriteBuffer));
  NEXTION.begin(NEXTION_BAUD);
}
