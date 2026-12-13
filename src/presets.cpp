#include "presets.h"
#include "links.h"
#include "midi_io.h"
#include "nam_actions.h"
#include "pedal_state.h"
#include "perf_pages.h"
#include "rack.h"
#include "settings.h"
#include "storage.h"
#include "tap.h"
#include "ui.h"
#include "view_page.h"

const uint8_t TAP_CC_VALUE = 127;
const uint8_t TAE_ON_VALUE = 127;
const uint8_t TAE_OFF_VALUE = 0;
const uint16_t DELAY_UNIT_MS = 10;
// Start, Stop, Continue, in the order of REALTIME_OPTION.
const uint8_t REALTIME_STATUS[] = {0xfa, 0xfc, 0xfb};

// A fire: the messages of one action of one preset, sent in slot order. A
// Delay message makes the rest of it wait. A Preset message fires its target
// inside the fire that holds it, so there are two at most.
struct Fire {
  uint8_t index; // the preset
  MSG_ACTION action;
  Messages messages;
  uint8_t next;     // the slot to go on with
  uint16_t before;  // the loops before it changed any
  uint16_t changed; // the loops it has changed since
  bool nested;      // fired by a Preset message: its own are ignored
};

static Fire fires[2];
static uint8_t fireCount = 0; // the fires that are not over
// The Delay the fires wait for.
static uint32_t waitStart = 0;
static uint32_t waitMs = 0;
// What Bank and Mode messages asked for, done when the fires are over: the
// bank to show and the footswitch mode, -1 for as they are.
static int8_t fireBank = -1;
static int8_t fireMode = -1;
// A press among the fires made its preset the active one.
static bool activePresetFired = false;

// The pedal's own record of the TAE's functions: all off at power-on.
static bool taeOn[TAE_FUNCTION_COUNT] = {};

void readPreset(uint8_t index, ControllerPreset *preset) {
  if (index / PRESETS_PER_BANK == currentBank.index) {
    *preset = currentBank.presets[index % PRESETS_PER_BANK];
  } else {
    readControllerPreset(index, preset);
  }
}

static void sendNote(const Message *message) {
  uint8_t channel = message->midiChannel + 1;
  if (message->omni == NOTE_OFF_OPTION) {
    sendMidiNoteOff(message->ccNumber, channel);
  } else {
    // A Note On with velocity 0 would be a Note Off.
    sendMidiNoteOn(message->ccNumber, message->ccValue ? message->ccValue : 1,
                   channel);
  }
}

// One program up or down from the last one sent on the channel. From outside
// low..high, or when none was sent yet, Up starts at low and Down at high.
static void sendProgramScroll(const Message *message) {
  uint8_t channel = message->midiChannel + 1;
  uint8_t low = message->pcNumber;
  uint8_t high = message->rackPreset;
  bool up = message->omni != SCROLL_DOWN;
  int16_t program = lastProgramSent(channel);
  if (program >= 0) {
    program += up ? 1 : -1;
  }
  if (program < low || program > high) {
    program = up ? low : high;
  }
  sendMidiProgramChange(program, channel);
}

// One step up or down from the last value sent of the CC, in the same way.
static void sendControlScroll(const Message *message) {
  uint8_t channel = message->midiChannel + 1;
  uint8_t low = message->pcNumber;
  uint8_t high = message->rackPreset;
  uint8_t step = message->ccValue ? message->ccValue : 1;
  bool up = message->omni != SCROLL_DOWN;
  int16_t value = lastControlSent(message->ccNumber, channel);
  if (value >= 0) {
    value += up ? step : -step;
  }
  if (value < low || value > high) {
    value = up ? low : high;
  }
  sendMidiControlChange(message->ccNumber, value, channel);
}

// RIG n is program n - 1 on the TAE's channel (its MIDI PROGRAM MAP sets
// which rig a program calls). The other functions are a CC each, on or off;
// one whose CC is off sends nothing.
static void sendTae(const Message *message) {
  uint8_t function = message->ccNumber;
  if (function == TAE_FUNCTION_RIG) {
    uint8_t rig = constrain(message->ccValue, 1, TAE_RIG_COUNT);
    sendMidiProgramChange(rig - 1, settings.taeChannel);
    return;
  }
  if (function >= TAE_FUNCTION_COUNT) {
    return;
  }
  uint8_t control = settings.taeCc[function - 1];
  if (!control) {
    return;
  }
  bool on = message->omni == TAE_STATE_TOGGLE ? !taeOn[function]
                                              : message->omni == TAE_STATE_ON;
  taeOn[function] = on;
  sendMidiControlChange(control, on ? TAE_ON_VALUE : TAE_OFF_VALUE,
                        settings.taeChannel);
}

// Bank messages move the bank that is shown once the fires are over.
static void moveFireBank(const Message *message) {
  uint8_t bank = fireBank < 0 ? currentBank.index : fireBank;
  switch (message->omni) {
  case BANK_OPTION_UP:
    fireBank = (bank + 1) % BANK_COUNT;
    break;
  case BANK_OPTION_DOWN:
    fireBank = (bank + BANK_COUNT - 1) % BANK_COUNT;
    break;
  case BANK_OPTION_JUMP:
    fireBank = message->ccValue % BANK_COUNT;
    break;
  }
}

// Delay and Preset messages are the fire's business (runFires): here they
// send nothing.
static void sendMessage(const Message *message) {
  switch (message->type) {
  case PC:
    if (message->omni) {
      for (uint8_t channel = 1; channel <= 16; channel++) {
        sendMidiProgramChange(message->pcNumber, channel);
      }
    } else {
      sendMidiProgramChange(message->pcNumber, message->midiChannel + 1);
    }
    break;
  case CC:
    sendMidiControlChange(message->ccNumber, message->ccValue,
                          message->midiChannel + 1);
    break;
  case TCCC:
    pedalState.loops = applyLoopToggles(pedalState.loops, message->loops);
    break;
  case TCPC: {
    if (message->omni == RACK_OPTION_TOGGLE) {
      toggleRackLoops(message->rackPreset);
      break;
    }
    RackPreset rackPreset;
    readRackPreset(message->rackPreset, &rackPreset);
    pedalState.loops = applyLoopToggles(pedalState.loops, rackPreset.loops);
    break;
  }
  case NOTE_TYPE:
    sendNote(message);
    break;
  case REALTIME_TYPE:
    if (message->omni < sizeof(REALTIME_STATUS)) {
      sendMidiRealTime(REALTIME_STATUS[message->omni]);
    }
    break;
  case PC_SCROLL_TYPE:
    sendProgramScroll(message);
    break;
  case CC_SCROLL_TYPE:
    sendControlScroll(message);
    break;
  case TAE_TYPE:
    sendTae(message);
    break;
  // Over the USB host port, when the NAMplifire is there.
  case NAM_TYPE:
    namFire(*message);
    break;
  case BANK_TYPE:
    moveFireBank(message);
    break;
  case MODE_TYPE:
    if (message->omni < FOOTSWITCH_MODE_COUNT) {
      fireMode = message->omni;
    }
    break;
  case DELAY_TYPE:
  case PRESET_TYPE:
  case NONE_TYPE:
    break;
  }
}

// Tap messages tap the tempo on every press, whatever their type.
static void fireTaps(const ControllerPreset *preset) {
  for (uint8_t i = 0; i < 8; i++) {
    const Message *message = &preset->messages[i];
    if (message->action == TAP) {
      updateTap();
      sendMidiControlChange(message->ccNumber, TAP_CC_VALUE,
                            message->midiChannel + 1);
    }
  }
}

// A scene sets the loops itself when a Loops or Rack message goes out on
// its press.
static bool hasLoopMessage(const ControllerPreset *preset) {
  for (uint8_t i = 0; i < 8; i++) {
    const Message *message = &preset->messages[i];
    if (message->action == PRESS &&
        (message->type == TCCC || message->type == TCPC)) {
      return true;
    }
  }
  return false;
}

static bool hasMessages(const ControllerPreset *preset, MSG_ACTION action) {
  for (uint8_t i = 0; i < 8; i++) {
    if (preset->messages[i].action == action) {
      return true;
    }
  }
  return false;
}

// The preset turns dark without sending anything: its loops stay as they are.
static void turnOffSilently(uint8_t index) {
  setPresetOn(index, false);
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    if (pedalState.loopOwners[i] == index + 1) {
      pedalState.loopOwners[i] = 0;
    }
  }
}

// An On/Off preset that is on turns dark when another preset changes one of
// the loops it changed.
static void turnOffOwners(uint16_t loops, uint8_t index) {
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    uint8_t owner = pedalState.loopOwners[i];
    if ((loops & (1 << i)) && owner && owner != index + 1) {
      turnOffSilently(owner - 1);
    }
  }
}

// The loops an On/Off preset changed go back to `before` when it turns off.
static void claimLoops(uint8_t index, uint16_t loops, uint16_t before) {
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    uint16_t bit = 1 << i;
    if (!(loops & bit) || pedalState.loopOwners[i] == index + 1) {
      continue;
    }
    pedalState.loopOwners[i] = index + 1;
    pedalState.loopsBefore = (pedalState.loopsBefore & ~bit) | (before & bit);
  }
}

static void restoreLoops(uint8_t index) {
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    uint16_t bit = 1 << i;
    if (pedalState.loopOwners[i] == index + 1) {
      pedalState.loops =
          (pedalState.loops & ~bit) | (pedalState.loopsBefore & bit);
    }
  }
  turnOffSilently(index);
}

// The loops a fire has changed so far become its preset's doing: On/Off
// presets that had changed them go dark, and if its preset is an On/Off
// preset that is on, they go back when it turns off.
static void settleFire(Fire *fire) {
  turnOffOwners(fire->changed, fire->index);
  if (isPresetOn(fire->index)) {
    claimLoops(fire->index, fire->changed, fire->before);
  }
  fire->changed = 0;
  fire->before = pedalState.loops;
}

static Fire *addFire(uint8_t index, const ControllerPreset *preset,
                     MSG_ACTION action, bool nested) {
  Fire *fire = &fires[fireCount++];
  fire->index = index;
  fire->action = action;
  memcpy(fire->messages, preset->messages, sizeof(Messages));
  fire->next = 0;
  fire->before = pedalState.loops;
  fire->changed = 0;
  fire->nested = nested;
  return fire;
}

// Another scene becomes the active preset: the On Leave messages of the one
// that was go out first, at once (a Delay among them doesn't wait, and a
// Preset message is ignored).
static void leaveActivePreset(uint8_t index) {
  if (!pedalState.hasActivePreset || pedalState.activePreset == index) {
    return;
  }
  uint8_t left = pedalState.activePreset;
  ControllerPreset preset;
  readPreset(left, &preset);
  uint16_t loops = pedalState.loops;
  for (uint8_t i = 0; i < 8; i++) {
    if (preset.messages[i].action == ON_LEAVE) {
      sendMessage(&preset.messages[i]);
    }
  }
  turnOffOwners(loops ^ pedalState.loops, left);
}

// A press of this preset turns it off: an On/Off preset that is on, a linked
// preset whose target is on.
static bool isPressedOn(uint8_t index) {
  Link link = presetLink(index);
  if (link.type != LINK_NONE) {
    return isLinkOn(link);
  }
  return isOnOffPreset(index) && isPresetOn(index);
}

// The press of a linked preset toggles its target, as a hand does in Loops
// or Rack mode: the change is not the preset's own, so it doesn't count
// against On/Off presets. The preset is an On/Off preset whose state is the
// target's: its Press messages go out when the target turned on, its 2nd
// Press messages when it turned off. It doesn't become the active preset.
static bool beginLinkedPress(uint8_t index, Link link, bool nested) {
  ControllerPreset preset;
  readPreset(index, &preset);
  fireTaps(&preset);
  if (link.type == LINK_LOOP) {
    pedalState.loops ^= 1 << link.target;
  } else {
    toggleRackLoops(link.target);
  }
  bool on = isLinkOn(link);
  addFire(index, &preset, on ? PRESS : SECOND_PRESS, nested);
  return on;
}

// A preset that only moves the pedal about: it has messages, and they are
// all Bank, View (Mode), Preset and Delay messages. A Tap message is one of
// them, whatever type it has: it only taps the tempo. So is a NAMplifire
// message: Total Control extends the NAMplifire's own switches, and they
// leave the loops alone. A preset without any message is not: it is a
// scene, with all loops off.
static bool isUtilityPreset(const ControllerPreset *preset) {
  bool any = false;
  for (uint8_t i = 0; i < 8; i++) {
    const Message *message = &preset->messages[i];
    if (message->action == TAP) {
      any = true;
      continue;
    }
    switch (message->type) {
    case NONE_TYPE:
      break;
    case BANK_TYPE:
    case MODE_TYPE:
    case PRESET_TYPE:
    case DELAY_TYPE:
    case NAM_TYPE:
      any = true;
      break;
    default:
      return false;
    }
  }
  return any;
}

// The press of an On/Off preset: an overlay on the scene. It turns on and
// sends its Press messages, or turns off, puts its loops back and sends its
// 2nd Press messages (then this returns false). The active preset stays the
// active one.
static bool beginOnOffPress(uint8_t index, const ControllerPreset *preset,
                            bool nested) {
  bool turnsOff = isPresetOn(index);
  addFire(index, preset, turnsOff ? SECOND_PRESS : PRESS, nested);
  if (turnsOff) {
    // Putting its loops back is not a change that counts against others.
    restoreLoops(index);
  } else {
    setPresetOn(index, true);
  }
  return !turnsOff;
}

// The press of a preset, by a footswitch, a tile or a Preset message: a fire
// starts.
// - A scene sends its Press messages and becomes the active preset; the
//   On Leave messages of the scene before it go out first.
// - A utility preset is a scene that leaves the sound alone: it keeps the
//   loops and the active preset as they are. (A preset without messages is
//   a plain scene.)
// - An On/Off preset and a linked preset turn on or off (off: this returns
//   false).
static bool beginPress(uint8_t index, bool nested) {
  Link link = presetLink(index);
  if (link.type != LINK_NONE) {
    return beginLinkedPress(index, link, nested);
  }
  ControllerPreset preset;
  readPreset(index, &preset);
  if (isOnOffPreset(index)) {
    fireTaps(&preset);
    return beginOnOffPress(index, &preset, nested);
  }
  if (isUtilityPreset(&preset)) {
    fireTaps(&preset);
    addFire(index, &preset, PRESS, nested);
    return true;
  }
  leaveActivePreset(index);
  fireTaps(&preset);
  Fire *fire = addFire(index, &preset, PRESS, nested);
  // A scene without loops of its own starts from all loops off: it must not
  // keep the loops of the scene before it.
  if (!hasLoopMessage(&preset)) {
    pedalState.loops = 0;
  }
  fire->changed = fire->before ^ pedalState.loops;
  pedalState.hasActivePreset = 1;
  pedalState.activePreset = index;
  activePresetFired = true;
  return true;
}

// A Preset message presses its target. Engage leaves an On/Off preset that
// is on as it is (and a linked preset whose target is on). A preset doesn't
// press itself.
static void firePresetMessage(const Message *message, Fire *fire) {
  uint8_t target = message->rackPreset;
  if (target >= PRESET_COUNT || target == fire->index) {
    return;
  }
  if (message->omni != TOGGLE_PRESET && isPressedOn(target)) {
    return;
  }
  // What the fire did until here comes before what the target does.
  settleFire(fire);
  beginPress(target, true);
}

// After the active preset fired, none of its loops is dirty.
static void settleActivePreset() {
  if (pedalState.hasActivePreset &&
      (activePresetFired || pedalState.activePreset == fires[0].index)) {
    pedalState.activeAfter = pedalState.loops;
  }
}

// The fires are over: the rack gets its loops if they changed, in one CC
// pair, and then Bank and Mode messages do their work.
static void finishFires() {
  int8_t bank = fireBank;
  int8_t mode = fireMode;
  settleActivePreset();
  checkRackToggle();
  sendRackChanges();
  savePedalState();
  fireBank = -1;
  fireMode = -1;
  activePresetFired = false;
  if (bank >= 0) {
    selectBank(bank);
  } else {
    updateNextionPresets();
  }
  updateNextionLoops();
  if (mode >= 0) {
    showMode((FOOTSWITCH_MODE)mode);
  }
}

// A Delay message: the rest waits. The presets show what the press did
// already, on main and in a user view; the rack and the loops on the display
// follow with the last message.
static void waitFires(uint32_t ms) {
  waitStart = millis();
  waitMs = ms;
  settleActivePreset();
  savePedalState();
  updateNextionPresets();
  updatePerfUser();
}

static void endFire(Fire *fire) {
  settleFire(fire);
  fireCount--;
  // The fire that held the Preset message goes on from the target's loops.
  if (fireCount) {
    fires[fireCount - 1].before = pedalState.loops;
  }
}

// Sends what is left of the fires. A Delay message stops it until its time
// has passed, unless `flush`: then everything goes out at once.
static void runFires(bool flush) {
  while (fireCount) {
    Fire *fire = &fires[fireCount - 1];
    if (fire->next == 8) {
      endFire(fire);
      continue;
    }
    const Message *message = &fire->messages[fire->next++];
    if (message->action != fire->action) {
      continue;
    }
    if (message->type == DELAY_TYPE) {
      if (!flush && message->ccValue) {
        waitFires(message->ccValue * DELAY_UNIT_MS);
        return;
      }
      continue;
    }
    if (message->type == PRESET_TYPE) {
      if (!fire->nested) {
        firePresetMessage(message, fire);
      }
      continue;
    }
    uint16_t loops = pedalState.loops;
    sendMessage(message);
    fire->changed ^= loops ^ pedalState.loops;
  }
  finishFires();
}

void flushFires() {
  if (fireCount) {
    runFires(true);
  }
}

void processFires() {
  if (fireCount && millis() - waitStart >= waitMs) {
    runFires(false);
  }
}

bool pressPreset(uint8_t index) {
  flushFires();
  bool on = beginPress(index, false);
  runFires(false);
  return on;
}

void firePresetAction(uint8_t index, MSG_ACTION action) {
  ControllerPreset preset;
  readPreset(index, &preset);
  if (!hasMessages(&preset, action)) {
    return;
  }
  flushFires();
  addFire(index, &preset, action, false);
  runFires(false);
}

bool hasLongPress(uint8_t index) {
  ControllerPreset preset;
  readPreset(index, &preset);
  return hasMessages(&preset, LONG_PRESS) ||
         hasMessages(&preset, LONG_PRESS_RELEASE);
}

bool hasDoubleTap(uint8_t index) {
  ControllerPreset preset;
  readPreset(index, &preset);
  return hasMessages(&preset, DOUBLE_TAP);
}

// Only a scene that sends something of its own is ever the active preset,
// and only an On/Off preset without a link is ever on.
void onPresetWritten(uint8_t index) {
  bool linked = isPresetLinked(index);
  bool changed = false;
  if (isPresetOn(index) && (linked || !isOnOffPreset(index))) {
    turnOffSilently(index);
    changed = true;
  }
  if (pedalState.hasActivePreset && pedalState.activePreset == index) {
    // The bank in RAM may still hold the preset as it was.
    ControllerPreset preset;
    readControllerPreset(index, &preset);
    if (linked || isOnOffPreset(index) || isUtilityPreset(&preset)) {
      pedalState.hasActivePreset = 0;
      changed = true;
    }
  }
  if (changed) {
    savePedalState();
  }
}

uint16_t ownedLoops() {
  uint16_t owned = 0;
  for (uint8_t i = 0; i < RACK_LOOP_COUNT; i++) {
    if (pedalState.loopOwners[i]) {
      owned |= 1 << i;
    }
  }
  return owned;
}

uint16_t dirtyLoops() {
  if (!pedalState.hasActivePreset) {
    return 0;
  }
  return (pedalState.loops ^ pedalState.activeAfter) & ~ownedLoops();
}

bool isPresetLit(uint8_t index) {
  Link link = presetLink(index);
  if (link.type != LINK_NONE) {
    return isLinkOn(link);
  }
  bool active = pedalState.hasActivePreset && pedalState.activePreset == index;
  return active || isPresetOn(index);
}

bool canQuickSave() {
  return pedalState.hasActivePreset &&
         pedalState.activePreset / PRESETS_PER_BANK == currentBank.index;
}

// What an On/Off preset that is on holds is not the scene's: it was not
// saved, and it stays as clean or dirty as it was.
void onQuickSaved() {
  uint16_t owned = ownedLoops();
  pedalState.activeAfter =
      (pedalState.activeAfter & owned) | (pedalState.loops & ~owned);
  savePedalState();
  updateNextionPresets();
  updateNextionLoops();
}
