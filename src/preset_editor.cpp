#include "preset_editor.h"
#include "confirm.h"
#include "loops_page.h"
#include "nextion_main.h"
#include "pedal_state.h"
#include "presets.h"
#include "storage.h"
#include "ui.h"

const size_t CAPTION_SIZE = 11;         // topF0 holds 10 characters
const size_t MESSAGE_SUMMARY_SIZE = 13; // msg0-msg7 hold 12
const uint8_t MESSAGE_ACTIONS = 7;      // actS0-actS6: Off .. 2nd press
const uint8_t MESSAGE_TYPES = 5;        // mtypeS0-mtypeS4
// The message page lists the types in another order than MSG_TYPE.
const MSG_TYPE MESSAGE_TYPE_OF_CHOICE[MESSAGE_TYPES] = {NONE_TYPE, CC, PC, TCCC,
                                                        TCPC};

// Presets page: its bank and the preset picked there, to edit or to copy.
uint8_t libraryBank = 0;
uint8_t libraryPreset = 0;
ControllerPreset clipboard;
uint8_t clipboardOptions = 0;
bool hasClipboard = false;

// The preset being edited, from the preset page until the user leaves the
// preset, message and loops pages.
bool presetEditing = false;
bool presetEdited = false;
uint8_t editIndex = 0;
ControllerPreset editPreset;
uint8_t editOptions = 0;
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
  hasClipboard = true;
}

static void pastePreset() {
  uint8_t index = libraryIndex();
  writeControllerPreset(index, &clipboard);
  setPresetOptions(index, clipboardOptions);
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
  presetEdited = false;
}

// Main's Edit opens its active preset, or the bank's first.
static uint8_t presetToEditFromMain() {
  if (pedalState.hasActivePreset &&
      pedalState.activePreset / PRESETS_PER_BANK == currentBank.index) {
    return pedalState.activePreset;
  }
  return currentBank.index * PRESETS_PER_BANK;
}

static void summarizeMessage(const Message *message, char *summary) {
  if (message->action == TAP) {
    strlcpy(summary, "TAP", MESSAGE_SUMMARY_SIZE);
    return;
  }
  switch (message->type) {
  case PC:
    snprintf(summary, MESSAGE_SUMMARY_SIZE, "PC %d", message->pcNumber);
    break;
  case CC:
    snprintf(summary, MESSAGE_SUMMARY_SIZE, "CC %d=%d", message->ccNumber,
             message->ccValue);
    break;
  case TCCC:
    strlcpy(summary, "LOOPS", MESSAGE_SUMMARY_SIZE);
    break;
  case TCPC:
    snprintf(summary, MESSAGE_SUMMARY_SIZE, "RACK %d", message->rackPreset);
    break;
  case NONE_TYPE:
    strlcpy(summary, "-", MESSAGE_SUMMARY_SIZE);
    break;
  }
}

static void updatePresetPage() {
  if (nextionPage != PRESET_PAGE) {
    return;
  }
  char label[PRESET_LABEL_SIZE];
  char text[NAME_TEXT_SIZE];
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
  }
  NEXTION_PRINT("pmode.picc=%d", editOptions & ON_OFF_OPTION
                                     ? PIC_GEN_PRESET_SHEET_LIT
                                     : PIC_GEN_PRESET_SHEET_NORMAL);
}

void showPresetPage(uint8_t previous) {
  if (!presetEditing) {
    editIndex =
        previous == PRESETS_PAGE ? libraryIndex() : presetToEditFromMain();
    loadEditedPreset();
    presetEditing = true;
  }
  updatePresetPage();
}

static void saveEditedPreset() {
  writeControllerPreset(editIndex, &editPreset);
  setPresetOptions(editIndex, editOptions);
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

// The fields a message of this type uses, as the web editor shows them. A
// Tap message uses CC number and channel, whatever its type.
static uint8_t *messageNumber(Message *message) {
  if (message->action == TAP) {
    return &message->ccNumber;
  }
  switch (message->type) {
  case CC:
    return &message->ccNumber;
  case PC:
    return &message->pcNumber;
  case TCPC:
    return &message->rackPreset;
  case TCCC:
  case NONE_TYPE:
    break;
  }
  return nullptr;
}

static uint8_t *messageValue(Message *message) {
  if (message->action != TAP && message->type == CC) {
    return &message->ccValue;
  }
  return nullptr;
}

static uint8_t *messageChannel(Message *message) {
  if (message->action == TAP || message->type == CC || message->type == PC) {
    return &message->midiChannel;
  }
  return nullptr;
}

// "-" in the muted colour for a field the message doesn't use.
static void fieldText(const uint8_t *field, uint8_t shownFrom, char *text) {
  if (field) {
    snprintf(text, 4, "%d", *field + shownFrom);
  } else {
    strlcpy(text, "-", 4);
  }
}

static uint16_t fieldColor(const uint8_t *field) {
  return field ? NEXTION_TEXT_COLOR : NEXTION_MUTED_COLOR;
}

static void updateMessageFields() {
  if (nextionPage != MESSAGE_PAGE) {
    return;
  }
  Message *message = editedMessage();
  uint8_t *number = messageNumber(message);
  uint8_t *value = messageValue(message);
  uint8_t *channel = messageChannel(message);
  char text[4];
  fieldText(number, 0, text);
  NEXTION_PRINT("numT.txt=\"%s\"", text);
  NEXTION_PRINT("numT.pco=%d", fieldColor(number));
  fieldText(value, 0, text);
  NEXTION_PRINT("valT.txt=\"%s\"", text);
  NEXTION_PRINT("valT.pco=%d", fieldColor(value));
  // Channels are stored 0-15 and shown 1-16.
  fieldText(channel, 1, text);
  NEXTION_PRINT("chanT.txt=\"%s\"", text);
  NEXTION_PRINT("chanT.pco=%d", fieldColor(channel));
  NEXTION_PRINT("omni.picc=%d", message->type == PC && message->omni
                                    ? PIC_GEN_MESSAGE_SHEET_LIT
                                    : PIC_GEN_MESSAGE_SHEET_NORMAL);
}

static void updateMessagePage() {
  if (nextionPage != MESSAGE_PAGE) {
    return;
  }
  Message *message = editedMessage();
  char caption[CAPTION_SIZE];
  messageCaption(caption);
  NEXTION_PRINT("topF0.txt=\"%s\"", caption);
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
  updateMessageFields();
}

void showMessagePage() { updateMessagePage(); }

static void stepMessageField(uint8_t *field, int8_t step, uint8_t max) {
  if (!field) {
    return;
  }
  *field = constrain(*field + step, 0, max);
  presetEdited = true;
  repeatTouch();
  updateMessageFields();
}

static void setMessageAction(MSG_ACTION action) {
  editedMessage()->action = action;
  presetEdited = true;
  updateMessagePage();
}

static void setMessageType(MSG_TYPE type) {
  editedMessage()->type = type;
  presetEdited = true;
  updateMessagePage();
}

// "All ch" belongs to program changes.
static void toggleMessageOmni() {
  Message *message = editedMessage();
  if (message->type != PC) {
    return;
  }
  message->omni = !message->omni;
  presetEdited = true;
  updateMessageFields();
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

static void onMessagePress(uint8_t id) {
  Message *message = editedMessage();
  switch (id) {
  case MESSAGE_NUM_M:
    stepMessageField(messageNumber(message), -1, 127);
    break;
  case MESSAGE_NUM_P:
    stepMessageField(messageNumber(message), 1, 127);
    break;
  case MESSAGE_VAL_M:
    stepMessageField(messageValue(message), -1, 127);
    break;
  case MESSAGE_VAL_P:
    stepMessageField(messageValue(message), 1, 127);
    break;
  case MESSAGE_CHAN_M:
    stepMessageField(messageChannel(message), -1, 15);
    break;
  case MESSAGE_CHAN_P:
    stepMessageField(messageChannel(message), 1, 15);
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
  case MESSAGE_MTYPE_S0:
  case MESSAGE_MTYPE_S1:
  case MESSAGE_MTYPE_S2:
  case MESSAGE_MTYPE_S3:
  case MESSAGE_MTYPE_S4:
    setMessageType(MESSAGE_TYPE_OF_CHOICE[id - MESSAGE_MTYPE_S0]);
    break;
  case MESSAGE_OMNI:
    toggleMessageOmni();
    break;
  case MESSAGE_CLEAR:
    askClearMessage();
    break;
  }
}

void editMessageLoops() {
  char caption[CAPTION_SIZE];
  messageCaption(caption);
  editLoops(editedMessage()->loops, false, caption, &presetEdited);
}

// Leaving

static bool isPresetEditorPage(uint8_t page) {
  return page == PRESET_PAGE || page == MESSAGE_PAGE || page == LOOPS_PAGE ||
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
