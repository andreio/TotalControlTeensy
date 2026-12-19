#include "preset_editor.h"
#include "amplifire_params.h"
#include "assign_page.h"
#include "confirm.h"
#include "links.h"
#include "loops_page.h"
#include "message_info.h"
#include "nam_actions.h"
#include "nextion_main.h"
#include "pedal_state.h"
#include "perf_pages.h"
#include "pick_page.h"
#include "presets.h"
#include "rack.h"
#include "storage.h"
#include "ui.h"
#ifdef AMPLIFIRE_LINK
#include "amplifire_pages.h"
#endif

const size_t CAPTION_SIZE = 11;    // topF0 holds 10 characters
const uint8_t MESSAGE_ACTIONS = 9; // actS0-actS8: Off .. On Leave
const uint8_t MESSAGE_TYPES = 5;   // mtypeS0-mtypeS4
// The message page lists the types in another order than MSG_TYPE. It has
// five of them; mtypeX opens the types page, which has them all.
const MSG_TYPE MESSAGE_TYPE_OF_CHOICE[MESSAGE_TYPES] = {NONE_TYPE, CC, PC, TCCC,
                                                        TCPC};
const uint8_t TYPE_TILES = 15; // t0-t14 on the types page
const MSG_TYPE TYPE_OF_TILE[TYPE_TILES] = {
    NONE_TYPE,     CC,         PC,        NOTE_TYPE,
    TCCC,          TCPC,       TAE_TYPE,  MODE_TYPE,
    REALTIME_TYPE, DELAY_TYPE, BANK_TYPE, PRESET_TYPE,
    PC_SCROLL_TYPE, CC_SCROLL_TYPE, NAM_TYPE};

// Presets page: its bank and the preset picked there, to edit or to copy.
uint8_t libraryBank = 0;
uint8_t libraryPreset = 0;
ControllerPreset clipboard;
uint8_t clipboardOptions = 0;
Link clipboardLink;
bool hasClipboard = false;

// The preset being edited, with its options and its link, from the preset
// page until the user leaves the pages that edit it.
bool presetEditing = false;
bool presetEdited = false;
uint8_t editIndex = 0;
ControllerPreset editPreset;
uint8_t editOptions = 0;
Link editLink;
uint8_t editMessage = 0;
// The page the user left with unsaved edits, to go back to on Cancel.
uint8_t presetLeftPage = PRESET_PAGE;

static uint8_t libraryIndex() {
  return libraryBank * PRESETS_PER_BANK + libraryPreset;
}

static void reloadIfShown(uint8_t index) {
  if (index / PRESETS_PER_BANK == currentBank.index) {
    selectBank(currentBank.index);
  }
}

// Presets page

static void updatePresetsPage() {
  if (nextionPage != PRESETS_PAGE) {
    return;
  }
  PresetName name;
  char text[NAME_TEXT_SIZE];
  readControllerBankName(libraryBank, name);
  escapeName(name, text);
  NEXTION_PRINT("bankT.txt=\"%02d\"", libraryBank);
  NEXTION_PRINT("bankName.txt=\"%s\"", text);
  for (uint8_t i = 0; i < PRESETS_PER_BANK; i++) {
    readControllerPresetName(libraryBank * PRESETS_PER_BANK + i, name);
    escapeName(name, text);
    NEXTION_PRINT("pre%d.txt=\"%s\"", i, text);
    NEXTION_PRINT("pre%d.picc=%d", i,
                  i == libraryPreset ? PIC_GEN_PRESETS_SHEET_LIT
                                     : PIC_GEN_PRESETS_SHEET_NORMAL);
  }
}

// From the menu, the library opens on main's bank and its active preset.
void showPresetsPage(uint8_t previous) {
  if (previous == MENU_PAGE) {
    libraryBank = currentBank.index;
    libraryPreset = 0;
    if (pedalState.hasActivePreset &&
        pedalState.activePreset / PRESETS_PER_BANK == libraryBank) {
      libraryPreset = pedalState.activePreset % PRESETS_PER_BANK;
    }
  }
  updatePresetsPage();
}

static void stepLibraryBank(int8_t step) {
  libraryBank = (BANK_COUNT + libraryBank + step) % BANK_COUNT;
  repeatTouch();
  updatePresetsPage();
}

static void copyPreset() {
  readControllerPreset(libraryIndex(), &clipboard);
  clipboardOptions = presetOptions[libraryIndex()];
  clipboardLink = presetLink(libraryIndex());
  hasClipboard = true;
}

static void pastePreset() {
  uint8_t index = libraryIndex();
  writeControllerPreset(index, &clipboard);
  setPresetOptions(index, clipboardOptions);
  setPresetLink(index, clipboardLink);
  onPresetWritten(index);
  reloadIfShown(index);
}

static void askPaste() {
  if (!hasClipboard) {
    return;
  }
  char label[PRESET_LABEL_SIZE];
  char name[NAME_TEXT_SIZE];
  char title[32];
  char detail[48];
  presetLabel(libraryIndex(), label);
  escapeName(clipboard.presetName, name);
  snprintf(title, sizeof(title), "Paste over %s?", label);
  snprintf(detail, sizeof(detail), "It becomes a copy of %s.", name);
  askConfirm(title, detail, pastePreset, nullptr, PRESETS_PAGE);
}

void onPresetsTouch(uint8_t id, bool pressed) {
  if (pressed) {
    if (id == PRESETS_BANK_M || id == PRESETS_BANK_P) {
      stepLibraryBank(id == PRESETS_BANK_P ? 1 : -1);
    }
    return;
  }
  switch (id) {
  case PRESETS_PRE0:
  case PRESETS_PRE1:
  case PRESETS_PRE2:
  case PRESETS_PRE3:
  case PRESETS_PRE4:
  case PRESETS_PRE5:
  case PRESETS_PRE6:
  case PRESETS_PRE7:
    libraryPreset = id - PRESETS_PRE0;
    updatePresetsPage();
    break;
  case PRESETS_COPY:
    copyPreset();
    break;
  case PRESETS_PASTE:
    askPaste();
    break;
  }
}

// The bank name belongs to the bank: all 8 presets show it.
void onPresetsText(uint8_t id, const char *text) {
  if (id != PRESETS_BANK_NAME) {
    return;
  }
  PresetName name = {};
  strlcpy(name, text, sizeof(name));
  writeControllerBankName(libraryBank, name);
  if (libraryBank == currentBank.index) {
    memcpy(currentBank.name, name, sizeof(PresetName));
  }
}

// Preset page

static void loadEditedPreset() {
  readControllerPreset(editIndex, &editPreset);
  editOptions = presetOptions[editIndex];
  editLink = presetLink(editIndex);
  presetEdited = false;
}

static void markPresetEdited() { presetEdited = true; }

// Main's Edit opens its active preset, or the bank's first.
static uint8_t presetToEditFromMain() {
  if (pedalState.hasActivePreset &&
      pedalState.activePreset / PRESETS_PER_BANK == currentBank.index) {
    return pedalState.activePreset;
  }
  return currentBank.index * PRESETS_PER_BANK;
}

// The colour of a text: quiet for what is not used.
static uint16_t fieldColor(bool used) {
  return used ? NEXTION_TEXT_COLOR : NEXTION_MUTED_COLOR;
}

// "NO LINK", "LOOP 3 DRIVE", "RACK 012": 14 characters at most. A loop
// whose number and name don't fit shows its name alone.
static void linkText(char *text) {
  char target[LINK_TEXT_SIZE];
  PresetName name;
  switch (editLink.type) {
  case LINK_LOOP:
    linkTargetText(editLink, target);
    if (strlen(target) > LINK_TEXT_SIZE - sizeof("LOOP ")) {
      readLoopName(editLink.target, name);
      strlcpy(target, name, sizeof(target));
    }
    snprintf(text, LINK_TEXT_SIZE, "LOOP %s", target);
    break;
  case LINK_RACK:
    snprintf(text, LINK_TEXT_SIZE, "RACK %03d", editLink.target);
    break;
  default:
    strlcpy(text, "NO LINK", LINK_TEXT_SIZE);
    break;
  }
}

static void updatePresetPage() {
  if (nextionPage != PRESET_PAGE) {
    return;
  }
  char label[PRESET_LABEL_SIZE];
  char text[NAME_TEXT_SIZE];
  char link[LINK_TEXT_SIZE];
  char escaped[2 * LINK_TEXT_SIZE];
  presetLabel(editIndex, label);
  NEXTION_PRINT("topF0.txt=\"%s\"", label);
  NEXTION_PRINT("topF1.txt=\"%s\"", presetEdited ? "EDITED" : "");
  escapeName(editPreset.presetName, text);
  NEXTION_PRINT("pname.txt=\"%s\"", text);
  escapeName(editPreset.toggleName, text);
  NEXTION_PRINT("tname.txt=\"%s\"", text);
  for (uint8_t i = 0; i < 8; i++) {
    char summary[MESSAGE_SUMMARY_SIZE];
    summarizeMessage(&editPreset.messages[i], summary);
    NEXTION_PRINT("msg%d.txt=\"%s\"", i, summary);
    // A message that is off is never sent.
    NEXTION_PRINT("msg%d.pco=%d", i,
                  fieldColor(editPreset.messages[i].action != NONE_ACTION));
  }
  NEXTION_PRINT("pmode.picc=%d", editOptions & ON_OFF_OPTION
                                     ? PIC_GEN_PRESET_SHEET_LIT
                                     : PIC_GEN_PRESET_SHEET_NORMAL);
  linkText(link);
  escapeText(link, LINK_TEXT_SIZE - 1, escaped);
  NEXTION_PRINT("link.txt=\"%s\"", escaped);
}

// Back goes to the library, which then shows the edited preset in its bank,
// also when it was main's Edit that opened it.
void showPresetPage(uint8_t previous) {
  if (!presetEditing) {
    editIndex =
        previous == PRESETS_PAGE ? libraryIndex() : presetToEditFromMain();
    libraryBank = editIndex / PRESETS_PER_BANK;
    libraryPreset = editIndex % PRESETS_PER_BANK;
    loadEditedPreset();
    presetEditing = true;
  }
  updatePresetPage();
}

static void saveEditedPreset() {
  writeControllerPreset(editIndex, &editPreset);
  setPresetOptions(editIndex, editOptions);
  setPresetLink(editIndex, editLink);
  onPresetWritten(editIndex);
  reloadIfShown(editIndex);
  presetEdited = false;
  updatePresetPage();
}

static void revertEditedPreset() {
  loadEditedPreset();
  updatePresetPage();
}

static void askRevertPreset() {
  if (!presetEdited) {
    return;
  }
  char label[PRESET_LABEL_SIZE];
  char title[32];
  presetLabel(editIndex, label);
  snprintf(title, sizeof(title), "Revert %s?", label);
  askConfirm(title, "Its unsaved changes are lost.", revertEditedPreset,
             nullptr, PRESET_PAGE);
}

// The assign page sets the link in the working copy: Save stores it.
static void openLink() {
  char label[PRESET_LABEL_SIZE];
  presetLabel(editIndex, label);
  openAssign(&editLink, ASSIGN_LINK_TYPES, label, PRESET_PAGE, markPresetEdited);
}

void onPresetTouch(uint8_t id, bool pressed) {
  if (pressed) {
    return;
  }
  switch (id) {
  // The display opens the message page itself.
  case PRESET_MSG0:
  case PRESET_MSG1:
  case PRESET_MSG2:
  case PRESET_MSG3:
  case PRESET_MSG4:
  case PRESET_MSG5:
  case PRESET_MSG6:
  case PRESET_MSG7:
    editMessage = id - PRESET_MSG0;
    break;
  case PRESET_PMODE:
    editOptions ^= ON_OFF_OPTION;
    presetEdited = true;
    updatePresetPage();
    break;
  case PRESET_LINK:
    openLink();
    break;
  case PRESET_REVERT:
    askRevertPreset();
    break;
  case PRESET_SAVE:
    saveEditedPreset();
    break;
  }
}

void onPresetText(uint8_t id, const char *text) {
  char *name;
  switch (id) {
  case PRESET_PNAME:
    name = editPreset.presetName;
    break;
  case PRESET_TNAME:
    name = editPreset.toggleName;
    break;
  default:
    return;
  }
  memset(name, 0, sizeof(PresetName));
  strlcpy(name, text, sizeof(PresetName));
  presetEdited = true;
}

// Message page

static Message *editedMessage() { return &editPreset.messages[editMessage]; }

// "B04 A M3": the preset and message 1-8.
static void messageCaption(char *caption) {
  char label[PRESET_LABEL_SIZE];
  presetLabel(editIndex, label);
  snprintf(caption, CAPTION_SIZE, "%s M%d", label, editMessage + 1);
}

// One of the page's three steppers: the byte of the message it changes and
// its limits. Without a byte the message doesn't use the stepper.
struct MessageField {
  uint8_t *value;
  uint8_t min;
  uint8_t max;
};
const MessageField NO_FIELD = {nullptr, 0, 0};

// What the steppers change, by type. A Tap message uses CC number and
// channel, whatever its type.
static MessageField numberField(Message *message) {
  if (message->action == TAP) {
    return {&message->ccNumber, 0, 127};
  }
  switch (message->type) {
  case CC:
  case NOTE_TYPE:
  case CC_SCROLL_TYPE:
    return {&message->ccNumber, 0, 127};
  // A PC scroll's low end.
  case PC:
  case PC_SCROLL_TYPE:
    return {&message->pcNumber, 0, 127};
  // The rack preset, or the preset a Preset message presses.
  case TCPC:
  case PRESET_TYPE:
    return {&message->rackPreset, 0, 127};
  // In steps of 10 ms.
  case DELAY_TYPE:
    return {&message->ccValue, 1, 127};
  case BANK_TYPE:
    if (message->omni == BANK_OPTION_JUMP) {
      return {&message->ccValue, 0, BANK_COUNT - 1};
    }
    break;
  case TAE_TYPE:
    return {&message->ccNumber, 0, TAE_FUNCTION_COUNT - 1};
  // The preset a NAM message loads. Its block steps on its own
  // (stepNamBlock).
  case NAM_TYPE:
    if (message->omni == NAM_LOAD) {
      return {&message->pcNumber, 0, 127};
    }
    break;
  case TCCC:
  case REALTIME_TYPE:
  case MODE_TYPE:
  case NONE_TYPE:
    break;
  }
  return NO_FIELD;
}

static MessageField valueField(Message *message) {
  if (message->action == TAP) {
    return NO_FIELD;
  }
  switch (message->type) {
  case CC:
    return {&message->ccValue, 0, 127};
  // The velocity of a Note On. A Note Off is sent without one: its velocity
  // waits, unused, for the message to be a Note On again.
  case NOTE_TYPE:
    if (message->omni == NOTE_OFF_OPTION) {
      break;
    }
    return {&message->ccValue, 1, 127};
  // A PC scroll's high end.
  case PC_SCROLL_TYPE:
    return {&message->rackPreset, 0, 127};
  // A CC scroll's step.
  case CC_SCROLL_TYPE:
    return {&message->ccValue, 1, 64};
  case TAE_TYPE:
    if (message->ccNumber == TAE_FUNCTION_RIG) {
      return {&message->ccValue, 1, TAE_RIG_COUNT};
    }
    break;
  case PC:
  case TCCC:
  case TCPC:
  case REALTIME_TYPE:
  case DELAY_TYPE:
  case BANK_TYPE:
  case PRESET_TYPE:
  case MODE_TYPE:
  case NAM_TYPE:
  case NONE_TYPE:
    break;
  }
  return NO_FIELD;
}

// Channels are stored 0-15.
static MessageField channelField(Message *message) {
  if (message->action == TAP || messageUsesChannel(message->type)) {
    return {&message->midiChannel, 0, 15};
  }
  return NO_FIELD;
}

// A field that is an amount has a slider in the place of its text (numS,
// valS): a Delay's time, and a CC's value, a Note On's velocity or a CC
// scroll's step. A number that names something (a CC, a note, a PC, a
// preset) keeps its text. - and + stay beside the slider, for exact steps.
static MessageField numberSlider(Message *message) {
  if (message->action != TAP && message->type == DELAY_TYPE) {
    return numberField(message);
  }
  return NO_FIELD;
}

static MessageField valueSlider(Message *message) {
  if (message->action == TAP) {
    return NO_FIELD;
  }
  switch (message->type) {
  case CC:
  case NOTE_TYPE:
  case CC_SCROLL_TYPE:
    return valueField(message);
  default:
    break;
  }
  return NO_FIELD;
}

// A NAM message is shown and changed in its own ways.
static bool isNamMessage(const Message *message) {
  return message->type == NAM_TYPE && message->action != TAP;
}

// A NAM message on a parameter has namP, namA and namB in the place of the
// steppers.
static bool hasNamTiles(const Message *message) {
  return isNamMessage(message) && isNamParamOp(message->omni);
}

static const char *namNumberCaption(uint8_t op) {
  if (op == NAM_LOAD) {
    return "PRESET";
  }
  if (isNamBlockOp(op)) {
    return "BLOCK";
  }
  return isNamParamOp(op) ? "PARAMETER" : "";
}

// Value A, or the step a STEP message keeps in B: namA.
static const char *namValueCaption(uint8_t op) {
  switch (op) {
  case NAM_LOAD:
    return "NAME";
  case NAM_PARAM_SET:
    return "VALUE";
  case NAM_PARAM_TOGGLE:
    return "VALUE A";
  case NAM_PARAM_STEP:
    return "STEP";
  }
  return "";
}

static const char *numberCaption(const Message *message) {
  if (message->action == TAP) {
    return "NUMBER";
  }
  if (isNamMessage(message)) {
    return namNumberCaption(message->omni);
  }
  switch (message->type) {
  case NOTE_TYPE:
    return "NOTE";
  case TCPC:
  case PRESET_TYPE:
    return "PRESET";
  case DELAY_TYPE:
    return "TIME";
  case BANK_TYPE:
    return "BANK";
  case PC_SCROLL_TYPE:
    return "LOW PC";
  case TAE_TYPE:
    return "FUNCTION";
  default:
    break;
  }
  return "NUMBER";
}

static const char *valueCaption(const Message *message) {
  if (message->action == TAP) {
    return "VALUE";
  }
  if (isNamMessage(message)) {
    return namValueCaption(message->omni);
  }
  switch (message->type) {
  case NOTE_TYPE:
    return "VELOCITY";
  case TCPC:
  case PRESET_TYPE:
    return "NAME";
  case PC_SCROLL_TYPE:
    return "HIGH PC";
  case CC_SCROLL_TYPE:
    return "STEP";
  case TAE_TYPE:
    return "RIG";
  default:
    break;
  }
  return "VALUE";
}

// The texts of the number and value steppers. They return false, with "-",
// for a stepper the message doesn't use: it shows in the muted colour.
static bool numberText(Message *message, char *text) {
  // A NAM message's block, by its on switch.
  if (isNamMessage(message) && isNamBlockOp(message->omni)) {
    int16_t block = namBlockOf(namMessageParam(message));
    if (block < 0) {
      strlcpy(text, "?", NAME_TEXT_SIZE);
      return false;
    }
    formatNamBlock(block, text, sizeof(PresetName));
    return true;
  }
  MessageField field = numberField(message);
  if (!field.value) {
    strlcpy(text, "-", NAME_TEXT_SIZE);
    return false;
  }
  if (message->action == TAP) {
    snprintf(text, NAME_TEXT_SIZE, "%d", *field.value);
    return true;
  }
  switch (message->type) {
  case TCPC:
    snprintf(text, NAME_TEXT_SIZE, "%03d", *field.value);
    break;
  case DELAY_TYPE:
    snprintf(text, NAME_TEXT_SIZE, "%dms", *field.value * 10);
    break;
  case BANK_TYPE:
    snprintf(text, NAME_TEXT_SIZE, "%02d", *field.value);
    break;
  case PRESET_TYPE:
    presetLabel(*field.value, text);
    break;
  case TAE_TYPE:
    strlcpy(text, taeFunctionLabel(*field.value), NAME_TEXT_SIZE);
    break;
  // The NAMplifire's presets are 1-128, as on the pedal.
  case NAM_TYPE:
    snprintf(text, NAME_TEXT_SIZE, "%03d", *field.value + 1);
    break;
  default:
    snprintf(text, NAME_TEXT_SIZE, "%d", *field.value);
    break;
  }
  return true;
}

// For a Rack or Preset message the value is the name of what it points to:
// it can't be stepped.
static bool valueText(Message *message, char *text) {
  MessageField field = valueField(message);
  PresetName name = {};
  if (message->action != TAP && message->type == TCPC) {
    readRackPresetName(message->rackPreset, name);
    escapeName(name, text);
    return true;
  }
  if (message->action != TAP && message->type == PRESET_TYPE) {
    readControllerPresetName(message->rackPreset, name);
    escapeName(name, text);
    return true;
  }
  // The name of the preset a NAM message loads, once the pedal has said it.
  if (isNamMessage(message) && message->omni == NAM_LOAD) {
    char presetName[13];
    if (namPresetName(message->pcNumber, presetName) && presetName[0]) {
      escapeText(presetName, sizeof(PresetName) - 1, text);
      return true;
    }
  }
  if (!field.value) {
    strlcpy(text, "-", NAME_TEXT_SIZE);
    return false;
  }
  snprintf(text, NAME_TEXT_SIZE, "%d", *field.value);
  return true;
}

static void sendNamTile(const char *name, const char *text, bool used) {
  char escaped[2 * NAM_PARAM_TEXT_LENGTH + 1];
  escapeText(text, NAM_PARAM_TEXT_LENGTH, escaped);
  NEXTION_PRINT("%s.txt=\"%s\"", name, escaped);
  NEXTION_PRINT("%s.pco=%d", name, fieldColor(used));
}

// The parameter, value A (or the step) and value B of a NAM message.
static void updateNamTiles(const Message *message) {
  int16_t index = namMessageParam(message);
  char text[NAM_PARAM_TEXT_LENGTH + 1];
  if (index < 0) {
    sendNamTile("namP", "?", false);
    sendNamTile("namA", "-", false);
    sendNamTile("namB", "-", false);
    return;
  }
  formatNamParam(index, text, sizeof(text));
  sendNamTile("namP", text, true);
  if (message->omni == NAM_PARAM_STEP) {
    formatNamStep(index, namValueB(*message), true, text, sizeof(text));
  } else {
    formatNamValue(index, namValueA(*message), true, text, sizeof(text));
  }
  sendNamTile("namA", text, true);
  bool toggle = message->omni == NAM_PARAM_TOGGLE;
  if (toggle) {
    formatNamValue(index, namValueB(*message), true, text, sizeof(text));
  }
  sendNamTile("namB", toggle ? text : "-", toggle);
}

// The parts of the row of steppers that can hide, in the order of the row.
// The NAM tiles cover the whole row; numS and valS are in the place of numT
// and valT.
enum MessagePart : uint8_t {
  PART_NUM_M,
  PART_NUM_T,
  PART_NUM_S,
  PART_NUM_P,
  PART_VAL_M,
  PART_VAL_T,
  PART_VAL_S,
  PART_VAL_P,
  PART_CHAN_M,
  PART_CHAN_T,
  PART_CHAN_P,
  PART_NAM_P,
  PART_NAM_A,
  PART_NAM_B,
  MESSAGE_PART_COUNT
};
static const char *const MESSAGE_PART_NAMES[MESSAGE_PART_COUNT] = {
    "numM",  "numT",  "numS",  "numP", "valM", "valT", "valS",
    "valP", "chanM", "chanT", "chanP", "namP", "namA", "namB"};
// The parts the page shows, a bit each by MessagePart. As the page loads the
// firmware has said none of them.
static uint16_t messagePartsShown = 0;
static bool messagePartsSaid = false;

// A slider as the display has it since the page loaded: its range, none
// (0, 0) until the firmware has set one, and its val, -1 when the firmware
// doesn't know it (before the first write, and after the finger moved it).
struct MessageSlider {
  uint8_t min;
  uint8_t max;
  int16_t value;
};
const MessageSlider SLIDER_AS_LOADED = {0, 0, -1};
static MessageSlider numSliderDrawn = SLIDER_AS_LOADED;
static MessageSlider valSliderDrawn = SLIDER_AS_LOADED;

static uint16_t messagePartsToShow(Message *message) {
  if (hasNamTiles(message)) {
    return 1 << PART_NAM_P | 1 << PART_NAM_A | 1 << PART_NAM_B;
  }
  uint16_t parts = 1 << PART_NUM_M | 1 << PART_NUM_P | 1 << PART_VAL_M |
                   1 << PART_VAL_P | 1 << PART_CHAN_M | 1 << PART_CHAN_T |
                   1 << PART_CHAN_P;
  parts |= numberSlider(message).value ? 1 << PART_NUM_S : 1 << PART_NUM_T;
  parts |= valueSlider(message).value ? 1 << PART_VAL_S : 1 << PART_VAL_T;
  return parts;
}

// Each part is said outright when it changes, and every one of them after
// the page has loaded. The hidden ones go first: a text and its slider share
// their place, the steppers and the NAM tiles theirs, and a part that hides
// leaves the page's background behind it.
static void showMessageParts(Message *message) {
  uint16_t wanted = messagePartsToShow(message);
  uint16_t changed = messagePartsSaid ? wanted ^ messagePartsShown : 0xffff;
  for (uint8_t shown = 0; shown < 2; shown++) {
    for (uint8_t part = 0; part < MESSAGE_PART_COUNT; part++) {
      uint16_t bit = 1 << part;
      if ((changed & bit) && ((wanted & bit) != 0) == shown) {
        NEXTION_PRINT("vis %s,%d", MESSAGE_PART_NAMES[part], shown);
      }
    }
  }
  messagePartsShown = wanted;
  messagePartsSaid = true;
}

// While a slider shows a field's value there is no text: its caption says
// the value ("VALUE 127", "TIME 350ms").
static void sendCaption(const char *name, const char *caption,
                        const char *value) {
  if (value) {
    NEXTION_PRINT("%s.txt=\"%s %s\"", name, caption, value);
  } else {
    NEXTION_PRINT("%s.txt=\"%s\"", name, caption);
  }
}

// A slider on its field's value, unless it is under the finger; written only
// when it changes, for each write draws the slider again. A new range goes
// between two writes of the value: whether or not the display takes a val
// outside the range it has, one of the two lands, for the fields' ranges
// (0-127, 1-127, 1-64) lie one within another.
static void sendSlider(const char *name, uint8_t id, MessageField field,
                       MessageSlider &drawn) {
  if (sliderHeld(MESSAGE_PAGE, id)) {
    return;
  }
  if (drawn.min != field.min || drawn.max != field.max) {
    NEXTION_PRINT("%s.val=%d", name, *field.value);
    NEXTION_PRINT("%s.minval=%d", name, field.min);
    NEXTION_PRINT("%s.maxval=%d", name, field.max);
    drawn = {field.min, field.max, -1};
  }
  if (drawn.value != *field.value) {
    NEXTION_PRINT("%s.val=%d", name, *field.value);
    drawn.value = *field.value;
  }
}

// The captions, the texts and the sliders, then what shows of them: a
// slider has its range and value before it shows.
static void updateMessageFields() {
  if (nextionPage != MESSAGE_PAGE) {
    return;
  }
  Message *message = editedMessage();
  if (hasNamTiles(message)) {
    NEXTION_PRINT("numL.txt=\"%s\"", numberCaption(message));
    NEXTION_PRINT("valL.txt=\"%s\"", valueCaption(message));
    updateNamTiles(message);
    showMessageParts(message);
    return;
  }
  MessageField numSlider = numberSlider(message);
  MessageField valSlider = valueSlider(message);
  MessageField channel = channelField(message);
  char text[NAME_TEXT_SIZE];
  bool used = numberText(message, text);
  sendCaption("numL", numberCaption(message), numSlider.value ? text : nullptr);
  NEXTION_PRINT("numT.txt=\"%s\"", text);
  NEXTION_PRINT("numT.pco=%d", fieldColor(used));
  if (numSlider.value) {
    sendSlider("numS", MESSAGE_NUM_S, numSlider, numSliderDrawn);
  }
  used = valueText(message, text);
  sendCaption("valL", valueCaption(message), valSlider.value ? text : nullptr);
  NEXTION_PRINT("valT.txt=\"%s\"", text);
  NEXTION_PRINT("valT.pco=%d", fieldColor(used));
  if (valSlider.value) {
    sendSlider("valS", MESSAGE_VAL_S, valSlider, valSliderDrawn);
  }
  // Channels are shown 1-16.
  if (channel.value) {
    NEXTION_PRINT("chanT.txt=\"%d\"", *channel.value + 1);
  } else {
    NEXTION_PRINT("chanT.txt=\"-\"");
  }
  NEXTION_PRINT("chanT.pco=%d", fieldColor(channel.value != nullptr));
  showMessageParts(message);
}

// The option button (omni) is lit when the option is not the first one; for
// a PC message that is "all channels". omniT, the text over it, is drawn
// after it. Both are hidden for a message without options.
static void updateMessageOption() {
  if (nextionPage != MESSAGE_PAGE) {
    return;
  }
  Message *message = editedMessage();
  bool shown = messageOptionCount(message);
  NEXTION_PRINT("vis omni,%d", shown);
  if (shown) {
    NEXTION_PRINT("omni.picc=%d", messageOption(message)
                                      ? PIC_GEN_MESSAGE_SHEET_LIT
                                      : PIC_GEN_MESSAGE_SHEET_NORMAL);
  }
  NEXTION_PRINT("vis omniT,%d", shown);
  if (shown) {
    NEXTION_PRINT("omniT.txt=\"%s\"", messageOptionLabel(message));
  }
}

// What loopsBtn opens: the loops of a Loops message, or the pick page for a
// Rack or Preset message. With the link, a NAM message's preset, block or
// parameter is picked on the NAMplifire's pages. No text: the button is
// hidden.
static const char *messageButtonText(const Message *message) {
  if (message->action == TAP) {
    return nullptr;
  }
  switch (message->type) {
  case TCCC:
    return "LOOPS";
  case TCPC:
  case PRESET_TYPE:
    return "PICK";
#ifdef AMPLIFIRE_LINK
  case NAM_TYPE:
    if (message->omni == NAM_LOAD || isNamBlockOp(message->omni) ||
        isNamParamOp(message->omni)) {
      return "PICK";
    }
    break;
#endif
  default:
    break;
  }
  return nullptr;
}

// The captions, the fields, the option and the button: what depends on the
// type.
static void updateMessageControls() {
  if (nextionPage != MESSAGE_PAGE) {
    return;
  }
  Message *message = editedMessage();
  const char *button = messageButtonText(message);
  if (isNamMessage(message)) {
    NEXTION_PRINT("chanL.txt=\"%s\"",
                  message->omni == NAM_PARAM_TOGGLE ? "VALUE B" : "");
  } else {
    NEXTION_PRINT("chanL.txt=\"CHANNEL\"");
  }
  updateMessageFields();
  updateMessageOption();
  NEXTION_PRINT("vis loopsBtn,%d", button ? 1 : 0);
  NEXTION_PRINT("vis loopsT,%d", button ? 1 : 0);
  if (button) {
    NEXTION_PRINT("loopsT.txt=\"%s\"", button);
  }
}

static bool isMessagePageType(MSG_TYPE type) {
  for (uint8_t i = 0; i < MESSAGE_TYPES; i++) {
    if (type == MESSAGE_TYPE_OF_CHOICE[i]) {
      return true;
    }
  }
  return false;
}

static void updateMessagePage() {
  if (nextionPage != MESSAGE_PAGE) {
    return;
  }
  Message *message = editedMessage();
  char caption[CAPTION_SIZE];
  messageCaption(caption);
  NEXTION_PRINT("topF0.txt=\"%s\"", caption);
  // actS<n> is action n, by name: the ids of the nine are not in a row.
  for (uint8_t i = 0; i < MESSAGE_ACTIONS; i++) {
    NEXTION_PRINT("actS%d.picc=%d", i,
                  message->action == i ? PIC_GEN_MESSAGE_SHEET_LIT
                                       : PIC_GEN_MESSAGE_SHEET_NORMAL);
  }
  for (uint8_t i = 0; i < MESSAGE_TYPES; i++) {
    NEXTION_PRINT("mtypeS%d.picc=%d", i,
                  message->type == MESSAGE_TYPE_OF_CHOICE[i]
                      ? PIC_GEN_MESSAGE_SHEET_LIT
                      : PIC_GEN_MESSAGE_SHEET_NORMAL);
  }
  // mtypeX shows a type that has no segment of its own.
  bool other = !isMessagePageType(message->type);
  NEXTION_PRINT("mtypeX.txt=\"%s\"",
                other ? messageTypeLabel(message->type) : "MORE");
  NEXTION_PRINT("mtypeX.picc=%d", other ? PIC_GEN_MESSAGE_SHEET_LIT
                                        : PIC_GEN_MESSAGE_SHEET_NORMAL);
  updateMessageControls();
}

// The page has loaded with the steppers and their texts, the sliders and the
// NAM tiles hidden: every part is said again, and the sliders get their
// ranges.
void showMessagePage() {
  messagePartsSaid = false;
  numSliderDrawn = SLIDER_AS_LOADED;
  valSliderDrawn = SLIDER_AS_LOADED;
  updateMessagePage();
}

// Round and round: after the last value comes the first. From the function
// RIG on, a TAE message has a rig number and no option.
static void stepMessageField(MessageField field, int8_t step) {
  if (!field.value) {
    return;
  }
  Message *message = editedMessage();
  int16_t value = *field.value + step;
  if (value > field.max) {
    value = field.min;
  } else if (value < field.min) {
    value = field.max;
  }
  *field.value = value;
  presetEdited = true;
  repeatTouch();
  if (message->type == TAE_TYPE && message->action != TAP) {
    if (message->ccNumber == TAE_FUNCTION_RIG) {
      message->ccValue = constrain(message->ccValue, 1, TAE_RIG_COUNT);
    }
    updateMessageOption();
  }
  updateMessageFields();
}

// The block of a NAM message, round and round among those that can be
// switched on and off.
static void stepNamBlock(int8_t step) {
  Message *message = editedMessage();
  int16_t block = namBlockOf(namMessageParam(message));
  if (block < 0) {
    block = 0;
  }
  for (uint8_t i = 0; i < afp::kBlockCount; i++) {
    block = (afp::kBlockCount + block + step) % afp::kBlockCount;
    if (namOnParam(block) >= 0) {
      break;
    }
  }
  int16_t on = namOnParam(block);
  if (on < 0) {
    return;
  }
  namSetParamId(*message, namIdOf(on));
  presetEdited = true;
  repeatTouch();
  updateMessageFields();
}

static void setMessageAction(MSG_ACTION action) {
  editedMessage()->action = action;
  presetEdited = true;
  updateMessagePage();
}

// Another type starts from its defaults. A message that was off is meant to
// be sent now: on Press, until the user says otherwise.
static void chooseMessageType(MSG_TYPE type) {
  Message *message = editedMessage();
  if (message->type == type) {
    return;
  }
  setMessageType(message, type);
  if (type != NONE_TYPE && message->action == NONE_ACTION) {
    message->action = PRESS;
  }
  presetEdited = true;
}

// Each touch of the option button moves to the type's next option.
static void nextMessageOption() {
  Message *message = editedMessage();
  uint8_t count = messageOptionCount(message);
  if (!count) {
    return;
  }
  uint8_t option = messageOption(message) + 1;
  setMessageOption(message, option < count ? option : 0);
  presetEdited = true;
  updateMessageControls();
}

static void clearMessage() {
  *editedMessage() = Message();
  presetEdited = true;
}

static void askClearMessage() {
  char label[PRESET_LABEL_SIZE];
  char title[32];
  char detail[48];
  presetLabel(editIndex, label);
  snprintf(title, sizeof(title), "Clear message %d?", editMessage + 1);
  snprintf(detail, sizeof(detail), "%s: its type and values are lost.", label);
  askConfirm(title, detail, clearMessage, nullptr, MESSAGE_PAGE);
}

#ifdef AMPLIFIRE_LINK
// What the NAMplifire's pages pick for a NAM message: the block, the
// parameter, and value A, value B or the step.
static uint8_t namPickedBlock = 0;
static uint16_t namPickedParam = 0;
static int16_t namPickedValue = 0;
static bool namPickedB = false;

static void onNamBlockPicked() {
  namSetParamId(*editedMessage(), namIdOf(namOnParam(namPickedBlock)));
  presetEdited = true;
}

static void onNamParamPicked() {
  setNamMessageParam(editedMessage(), namPickedParam);
  presetEdited = true;
}

static void onNamValueChanged() {
  Message *message = editedMessage();
  if (namPickedB) {
    namSetValueB(*message, namPickedValue);
  } else {
    namSetValueA(*message, namPickedValue);
  }
  presetEdited = true;
}

// loopsBtn and namP: the preset on ampList, the block on amp, the parameter
// on amp and then ampParam.
static void pickNamTarget(Message *message) {
  int16_t index = namMessageParam(message);
  if (message->omni == NAM_LOAD) {
    pickAmpPreset(&message->pcNumber, MESSAGE_PAGE, markPresetEdited);
  } else if (isNamBlockOp(message->omni)) {
    int16_t block = namBlockOf(index);
    namPickedBlock = block < 0 ? 0 : block;
    pickAmpBlock(&namPickedBlock, MESSAGE_PAGE, onNamBlockPicked);
  } else if (isNamParamOp(message->omni)) {
    namPickedParam = index < 0 ? 0 : index;
    pickAmpParam(&namPickedParam, MESSAGE_PAGE, onNamParamPicked);
  }
}

// namA and namB: ampParam's value editor on the parameter. namA edits value
// A, or the step, which a STEP message keeps in B; namB value B of a
// TOGGLE message.
static void editNamValue(const Message *message, bool second) {
  int16_t index = namMessageParam(message);
  bool step = message->omni == NAM_PARAM_STEP;
  bool toggle = message->omni == NAM_PARAM_TOGGLE;
  if (index < 0 || !hasNamTiles(message) || (second && !toggle)) {
    return;
  }
  namPickedB = second || step;
  namPickedValue = namPickedB ? namValueB(*message) : namValueA(*message);
  editAmpValue(index, &namPickedValue, step,
               namPickedB && toggle ? "VALUE B"
               : step               ? "STEP"
               : toggle             ? "VALUE A"
                                    : "VALUE",
               MESSAGE_PAGE, onNamValueChanged);
}
#endif

// loopsBtn: the loops page learns from sys0 where its Back goes.
static void onMessageButton() {
  Message *message = editedMessage();
  if (!messageButtonText(message)) {
    return;
  }
#ifdef AMPLIFIRE_LINK
  if (message->type == NAM_TYPE) {
    pickNamTarget(message);
    return;
  }
#endif
  if (message->type == TCCC) {
    NEXTION_PRINT("sys0=%d", MESSAGE_PAGE);
    showPage(LOOPS_PAGE);
  } else {
    openPick(message->type == TCPC, &message->rackPreset, MESSAGE_PAGE,
             markPresetEdited);
  }
}

static void onMessagePress(uint8_t id) {
  Message *message = editedMessage();
  bool namBlock = isNamMessage(message) && isNamBlockOp(message->omni);
  switch (id) {
  case MESSAGE_NUM_M:
  case MESSAGE_NUM_P:
    if (namBlock) {
      stepNamBlock(id == MESSAGE_NUM_P ? 1 : -1);
    } else {
      stepMessageField(numberField(message), id == MESSAGE_NUM_P ? 1 : -1);
    }
    break;
  case MESSAGE_VAL_M:
    stepMessageField(valueField(message), -1);
    break;
  case MESSAGE_VAL_P:
    stepMessageField(valueField(message), 1);
    break;
  case MESSAGE_CHAN_M:
    stepMessageField(channelField(message), -1);
    break;
  case MESSAGE_CHAN_P:
    stepMessageField(channelField(message), 1);
    break;
  }
}

void onMessageTouch(uint8_t id, bool pressed) {
  if (pressed) {
    onMessagePress(id);
    return;
  }
  switch (id) {
  case MESSAGE_ACT_S0:
  case MESSAGE_ACT_S1:
  case MESSAGE_ACT_S2:
  case MESSAGE_ACT_S3:
  case MESSAGE_ACT_S4:
  case MESSAGE_ACT_S5:
    setMessageAction((MSG_ACTION)(id - MESSAGE_ACT_S0));
    break;
  case MESSAGE_ACT_S6:
    setMessageAction(SECOND_PRESS);
    break;
  case MESSAGE_ACT_S7:
    setMessageAction(DOUBLE_TAP);
    break;
  case MESSAGE_ACT_S8:
    setMessageAction(ON_LEAVE);
    break;
  case MESSAGE_MTYPE_S0:
  case MESSAGE_MTYPE_S1:
  case MESSAGE_MTYPE_S2:
  case MESSAGE_MTYPE_S3:
  case MESSAGE_MTYPE_S4:
    chooseMessageType(MESSAGE_TYPE_OF_CHOICE[id - MESSAGE_MTYPE_S0]);
    updateMessagePage();
    break;
  case MESSAGE_MTYPE_X:
    showPage(TYPES_PAGE);
    break;
  // The texts over the two buttons, should they take the touch.
  case MESSAGE_OMNI:
  case MESSAGE_OMNI_T:
    nextMessageOption();
    break;
  case MESSAGE_LOOPS_BTN:
  case MESSAGE_LOOPS_T:
    onMessageButton();
    break;
#ifdef AMPLIFIRE_LINK
  case MESSAGE_NAM_P:
    if (hasNamTiles(editedMessage())) {
      pickNamTarget(editedMessage());
    }
    break;
  case MESSAGE_NAM_A:
  case MESSAGE_NAM_B:
    editNamValue(editedMessage(), id == MESSAGE_NAM_B);
    break;
#endif
  case MESSAGE_CLEAR:
    askClearMessage();
    break;
  }
}

// The caption of a slider's field, with the value the finger has set.
static void updateSliderCaption(Message *message, uint8_t id) {
  char text[NAME_TEXT_SIZE];
  if (id == MESSAGE_NUM_S) {
    numberText(message, text);
    sendCaption("numL", numberCaption(message), text);
  } else {
    valueText(message, text);
    sendCaption("valL", valueCaption(message), text);
  }
}

// numS and valS. Each value the finger sets is an edit, as a step of - or +
// is. Until the release only the caption follows it; the release then draws
// the fields again, the slider on the value it settled on. A slider that no
// longer shows (the type changed under the finger) changes nothing.
void onMessageSlider(uint8_t id, uint8_t event, uint16_t value) {
  Message *message = editedMessage();
  MessageField field = NO_FIELD;
  if (id == MESSAGE_NUM_S) {
    field = numberSlider(message);
  } else if (id == MESSAGE_VAL_S) {
    field = valueSlider(message);
  }
  if (!field.value) {
    return;
  }
  // The val is the finger's now: written again after the release.
  (id == MESSAGE_NUM_S ? numSliderDrawn : valSliderDrawn).value = -1;
  uint8_t chosen = value < field.min   ? field.min
                   : value > field.max ? field.max
                                       : value;
  if (*field.value != chosen) {
    *field.value = chosen;
    presetEdited = true;
    if (event != SLIDER_RELEASE) {
      updateSliderCaption(message, id);
    }
  }
  if (event == SLIDER_RELEASE) {
    updateMessageFields();
  }
}

void editMessageLoops() {
  char caption[CAPTION_SIZE];
  messageCaption(caption);
  editLoops(editedMessage()->loops, false, caption, &presetEdited);
}

// Types page: every message type, the message's own lit.

void showTypesPage() {
  if (nextionPage != TYPES_PAGE) {
    return;
  }
  char caption[CAPTION_SIZE];
  messageCaption(caption);
  NEXTION_PRINT("topF0.txt=\"%s\"", caption);
  for (uint8_t i = 0; i < TYPE_TILES; i++) {
    NEXTION_PRINT("t%d.picc=%d", i,
                  editedMessage()->type == TYPE_OF_TILE[i]
                      ? PIC_GEN_TYPES_SHEET_LIT
                      : PIC_GEN_TYPES_SHEET_NORMAL);
  }
}

// A tile chooses its type and goes back to the message. Back changes
// nothing.
void onTypesTouch(uint8_t id, bool pressed) {
  if (pressed) {
    return;
  }
  if (id == TYPES_BACK) {
    showPage(MESSAGE_PAGE);
  } else if (id == TYPES_HOME) {
    showHome();
  } else if (id >= TYPES_T0 && id < TYPES_T0 + TYPE_TILES) {
    chooseMessageType(TYPE_OF_TILE[id - TYPES_T0]);
    showPage(MESSAGE_PAGE);
  }
}

// Leaving

static bool isPresetEditorPage(uint8_t page) {
  return page == PRESET_PAGE || page == MESSAGE_PAGE || page == LOOPS_PAGE ||
         page == TYPES_PAGE || isPickingPage(page) || page == ASSIGN_PAGE ||
         page == CONFIRM_PAGE;
}

static void keepEditingPreset() {
  presetEditing = true;
  showPage(presetLeftPage);
}

bool leavePresetEditor(uint8_t page, uint8_t previous) {
  if (!presetEditing || isPresetEditorPage(page)) {
    return false;
  }
  presetEditing = false;
  if (!presetEdited) {
    return false;
  }
  presetLeftPage = previous;
  char label[PRESET_LABEL_SIZE];
  char detail[48];
  presetLabel(editIndex, label);
  snprintf(detail, sizeof(detail), "%s has unsaved changes.", label);
  askConfirm("Save changes?", detail, saveEditedPreset, keepEditingPreset,
             page);
  return true;
}

void closePresetEditor() {
  presetEditing = false;
  presetEdited = false;
}
