#include "preset_editor.h"
#include "assign_page.h"
#include "confirm.h"
#include "links.h"
#include "loops_page.h"
#include "message_info.h"
#include "nextion_main.h"
#include "pedal_state.h"
#include "perf_pages.h"
#include "pick_page.h"
#include "presets.h"
#include "rack.h"
#include "storage.h"
#include "ui.h"

const size_t CAPTION_SIZE = 11;    // topF0 holds 10 characters
const uint8_t MESSAGE_ACTIONS = 9; // actS0-actS8: Off .. On Leave
const uint8_t MESSAGE_TYPES = 5;   // mtypeS0-mtypeS4
// The message page lists the types in another order than MSG_TYPE. It has
// five of them; mtypeX opens the types page, which has them all.
const MSG_TYPE MESSAGE_TYPE_OF_CHOICE[MESSAGE_TYPES] = {NONE_TYPE, CC, PC, TCCC,
                                                        TCPC};
const uint8_t TYPE_TILES = 14; // t0-t13 on the types page
const MSG_TYPE TYPE_OF_TILE[TYPE_TILES] = {
    NONE_TYPE,     CC,         PC,        NOTE_TYPE,
    TCCC,          TCPC,       TAE_TYPE,  MODE_TYPE,
    REALTIME_TYPE, DELAY_TYPE, BANK_TYPE, PRESET_TYPE,
    PC_SCROLL_TYPE, CC_SCROLL_TYPE};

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
  openAssign(&editLink, false, label, PRESET_PAGE, markPresetEdited);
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
  // The velocity of a Note On.
  case NOTE_TYPE:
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

static const char *numberCaption(const Message *message) {
  if (message->action == TAP) {
    return "NUMBER";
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
  if (!field.value) {
    strlcpy(text, "-", NAME_TEXT_SIZE);
    return false;
  }
  snprintf(text, NAME_TEXT_SIZE, "%d", *field.value);
  return true;
}

static void updateMessageFields() {
  if (nextionPage != MESSAGE_PAGE) {
    return;
  }
  Message *message = editedMessage();
  MessageField channel = channelField(message);
  char text[NAME_TEXT_SIZE];
  bool used = numberText(message, text);
  NEXTION_PRINT("numT.txt=\"%s\"", text);
  NEXTION_PRINT("numT.pco=%d", fieldColor(used));
  used = valueText(message, text);
  NEXTION_PRINT("valT.txt=\"%s\"", text);
  NEXTION_PRINT("valT.pco=%d", fieldColor(used));
  // Channels are shown 1-16.
  if (channel.value) {
    NEXTION_PRINT("chanT.txt=\"%d\"", *channel.value + 1);
  } else {
    NEXTION_PRINT("chanT.txt=\"-\"");
  }
  NEXTION_PRINT("chanT.pco=%d", fieldColor(channel.value != nullptr));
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
// Rack or Preset message. No text: the button is hidden.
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
  NEXTION_PRINT("numL.txt=\"%s\"", numberCaption(message));
  NEXTION_PRINT("valL.txt=\"%s\"", valueCaption(message));
  NEXTION_PRINT("chanL.txt=\"CHANNEL\"");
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

void showMessagePage() { updateMessagePage(); }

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

// loopsBtn: the loops page learns from sys0 where its Back goes.
static void onMessageButton() {
  Message *message = editedMessage();
  if (!messageButtonText(message)) {
    return;
  }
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
  switch (id) {
  case MESSAGE_NUM_M:
    stepMessageField(numberField(message), -1);
    break;
  case MESSAGE_NUM_P:
    stepMessageField(numberField(message), 1);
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
         page == TYPES_PAGE || page == PICK_PAGE || page == ASSIGN_PAGE ||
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
