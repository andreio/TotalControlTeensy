#pragma once

#include <Arduino.h>
#include <stddef.h>

// Types
enum REQUEST_TYPES : byte {
  REQUEST_CONTROLLER_PRESET_STATE,
  SEND_CONTROLLER_PRESET_STATE,
  REQUEST_RACK_PRESET_STATE,
  SEND_RACK_PRESET_STATE,
  REQUEST_RACK_LOOP_NAMES,
  SEND_RACK_LOOP_NAMES,
  REQUEST_CONTROLLER_PRESET_IDS,
  REQUEST_RACK_PRESET_IDS,
  PING,
  RESET,
  // 10 is the web editor's SEND_DISPLAY_FIRMWARE.
  REQUEST_VIEW_STATE = 11,
  SEND_VIEW_STATE = 12,
};

enum RESPONSE_TYPES : byte {
  RECEIVE_CONTROLLER_PRESET_STATE,
  RECEIVE_RACK_PRESET_STATE,
  RECEIVE_CONTROLLER_PRESET_IDS,
  RECEIVE_RACK_PRESET_IDS,
  RECEIVE_RACK_LOOP_NAMES,
  PONG,
  // 6 is the web editor's RECEIVE_CONTROLLER_FIRMWARE_UPDATE_ACK.
  RECEIVE_VIEW_STATE = 7,
};

enum MSG_TYPE : byte {
  NONE_TYPE,
  PC,
  CC,
  TCCC, // Loops
  TCPC, // Rack: a rack preset
  NOTE_TYPE,
  REALTIME_TYPE,
  DELAY_TYPE,
  BANK_TYPE,
  PRESET_TYPE,
  PC_SCROLL_TYPE,
  CC_SCROLL_TYPE,
  TAE_TYPE, // BOSS WAZA Tube Amp Expander
  MODE_TYPE,
  NAM_TYPE, // the NAMplifire on the USB host port (nam_actions.h)
};

enum MSG_ACTION : byte {
  NONE_ACTION,
  PRESS,
  RELEASE,
  LONG_PRESS,
  LONG_PRESS_RELEASE,
  TAP,
  SECOND_PRESS, // an On/Off preset pressed again turns off and sends these
  DOUBLE_TAP,   // a second press within settings.doubleTapMs
  ON_LEAVE,     // another preset becomes the active preset
};

// The option of a message, by type. It is kept in the message's omni byte,
// which for a PC message is still "all channels".

// Older editors left a PC message's omni (0 or 1) in place when its type
// changed: for a Rack message both mean Apply.
enum RACK_OPTION : byte {
  RACK_OPTION_APPLY = 0,
  RACK_OPTION_TOGGLE = 2,
};

enum NOTE_OPTION : byte {
  NOTE_ON_OPTION,
  NOTE_OFF_OPTION,
};

enum REALTIME_OPTION : byte {
  REALTIME_START,
  REALTIME_STOP,
  REALTIME_CONTINUE,
};

enum BANK_OPTION : byte {
  BANK_OPTION_UP,
  BANK_OPTION_DOWN,
  BANK_OPTION_JUMP,
};

enum PRESET_MSG_OPTION : byte {
  ENGAGE_PRESET,
  TOGGLE_PRESET,
};

enum SCROLL_OPTION : byte {
  SCROLL_UP,
  SCROLL_DOWN,
};

enum TAE_STATE : byte {
  TAE_STATE_OFF,
  TAE_STATE_ON,
  TAE_STATE_TOGGLE,
};

// What a TAE message switches (its ccNumber). RIG takes a number, the others
// are on or off.
enum TAE_FUNCTION : byte {
  TAE_FUNCTION_RIG,
  TAE_FUNCTION_FX_LOOP,
  TAE_FUNCTION_AMP_CTL,
  TAE_FUNCTION_COMP,
  TAE_FUNCTION_DELAY,
  TAE_FUNCTION_REVERB,
  TAE_FUNCTION_SP_EQ,
  TAE_FUNCTION_LINE_EQ,
};
const uint8_t TAE_FUNCTION_COUNT = 8;
const uint8_t TAE_RIG_COUNT = 10;

// What the 8 footswitches do. Also the option of a Mode message.
enum FOOTSWITCH_MODE : byte {
  PRESETS_MODE, // fire the bank's presets (page main)
  LOOPS_MODE,   // toggle the loops (page perfLoops)
  RACK_MODE,    // toggle 8 rack presets (page perfRack)
  VIEW_1_MODE,  // do what the slots of a user view say (page perfUser)
  VIEW_2_MODE,
  VIEW_3_MODE,
  NAM_MODE, // the NAMplifire view (page perfUser): its slots may be NAM links
  // The Looper view (page perfLooper, looper.h): the NAMplifire's looper.
  // Not a user view: its switches are fixed.
  LOOPER_MODE,
};
const uint8_t FOOTSWITCH_MODE_COUNT = 8;
// Views 1-3 and the NAMplifire view.
const uint8_t VIEW_COUNT = 4;
const uint8_t VIEW_SLOTS = 8; // one per footswitch
// Kept after them as a fifth view: the Looper view's slots, switches 2-4
// (looper.h). The web editor reads and writes the four above only.
const uint8_t LOOPER_VIEW = VIEW_COUNT;
const uint8_t STORED_VIEWS = VIEW_COUNT + 1;

enum LOOP_TOGGLE : byte {
  UNCHANGED,
  SET,
  UNSET,
  TOGGLE,
};

typedef LOOP_TOGGLE Loops[9];

typedef struct {
  MSG_TYPE type = NONE_TYPE;
  MSG_ACTION action = NONE_ACTION;
  uint8_t ccNumber = 0;
  uint8_t pcNumber = 0;
  uint8_t ccValue = 0;
  uint8_t midiChannel = 0;
  uint8_t omni = 0;
  uint8_t rackPreset = 0;
  Loops loops = {UNCHANGED, UNCHANGED, UNCHANGED, UNCHANGED, UNCHANGED,
                 UNCHANGED, UNCHANGED, UNCHANGED, UNCHANGED};
} Message;

typedef char PresetName[9];
typedef Message Messages[8];

typedef struct {
  uint8_t index = 0;
  PresetName presetName = {};
  PresetName bankName = {};
} PresetID;

typedef struct {
  PresetName presetName = {};
  PresetName toggleName = {};
  Messages messages;
} ControllerPreset;

// FRAM addresses and the SysEx layout depend on these sizes.
static_assert(sizeof(Message) == 17, "Message layout changed");
static_assert(sizeof(ControllerPreset) == 154,
              "ControllerPreset layout changed");

typedef struct {
  PresetName presetName = {};
  Loops loops = {UNSET, UNSET, UNSET, UNSET, UNSET, UNSET, UNSET, UNSET, UNSET};
} RackPreset;

typedef struct {
  uint8_t index = 0;
  PresetName bankName = {};
  ControllerPreset preset;
} ControllerState;

typedef struct {
  uint8_t index = 0;
  PresetName bankName = {};
  RackPreset preset;
} RackState;

typedef ControllerPreset BankPresets[8];

typedef struct {
  BankPresets presets;
  PresetName name;
  uint8_t index;
} PseudoBank;

// The options byte of a preset (FRAM side table, and the byte after the
// preset in its SysEx state).
enum PRESET_OPTION : byte {
  ON_OFF_OPTION = 1, // pressed again it turns off; without it, a scene
};

// What a preset's link or a slot of a user view points to.
enum LINK_TYPE : byte {
  LINK_NONE,
  LINK_LOOP,   // target: a loop, 0-8 (L1-L7, S1, S2)
  LINK_RACK,   // target: a rack preset, 0-127
  LINK_PRESET, // target: a controller preset, 0-127. Only in a view
  // Target: preset 0-7 of the bank that is shown, whichever it is. Only in a
  // view.
  LINK_BANK_PRESET,
  LINK_FUNCTION, // target: a VIEW_FUNCTION. Only in a view
  // The NAMplifire (nam_actions.h). Only in a view.
  LINK_NAM_BLOCK,    // target: a block (afp::kBlocks) with an "on" parameter
  LINK_NAM_PRESET,   // target: a NAMplifire preset, 0-127
  LINK_NAM_FUNCTION, // target: a NAM_FUNCTION
};

// What a function slot of a view does, for players who would rather have a
// switch for it than press two together.
enum VIEW_FUNCTION : byte {
  FUNCTION_BANK_DOWN, // as switches 5 + 6: it repeats while held
  FUNCTION_BANK_UP,   // as switches 6 + 7
  FUNCTION_NEXT_VIEW, // as a tap of switches 7 + 8
  FUNCTION_TAP,       // one tap of the tempo
  FUNCTION_SAVE,      // held: Quick Save
};
const uint8_t VIEW_FUNCTION_COUNT = 5;

// In a link's type byte, over SysEx: the link is momentary.
const uint8_t LINK_MOMENTARY = 0x40;

// A link is a reference: what it does and shows follows its target. Every
// preset has one, beside the preset as its options byte is; a view has one
// per footswitch. It is two bytes, in FRAM and over SysEx: the type, with
// LINK_MOMENTARY in bit 6, and the target. (The compiler puts the first bit
// field in the low bits, so FRAM holds the same byte as SysEx; SysEx doesn't
// rely on it, see links.h.)
struct Link {
  uint8_t type : 6; // LINK_TYPE
  // A loop or a rack preset: the press toggles it and the release toggles it
  // back. A NAMplifire block too: the release puts it back as it was.
  uint8_t momentary : 1;
  uint8_t unused : 1;
  uint8_t target;
  constexpr Link() : type(LINK_NONE), momentary(0), unused(0), target(0) {}
};

typedef Link View[VIEW_SLOTS];

// FRAM addresses and the SysEx layout depend on this size too.
static_assert(sizeof(Link) == 2, "Link layout changed");

// What the pedal keeps across power cycles. All zero is a valid state: loops
// off, bank 0, no active preset, no On/Off preset on.
typedef struct {
  uint16_t loops = 0; // bit i: loop i is on
  // The loops right after the active preset's last fire or save: a loop that
  // differs from it is dirty.
  uint16_t activeAfter = 0;
  uint16_t loopsBefore = 0; // bit i: loop i before its owner turned on
  uint8_t bank = 0;
  uint8_t hasActivePreset = 0;
  uint8_t activePreset = 0;
  uint8_t presetsOn[16] = {}; // bit per preset: On/Off presets that are on
  // Per loop: 1 + the On/Off preset that is on and changed it, 0 for none.
  uint8_t loopOwners[9] = {};
  // Since firmware 1.2. New fields go at the end: an older state reads them
  // as zero from its formatted area.
  uint8_t footswitchMode = 0; // FOOTSWITCH_MODE
  uint8_t rackPage = 0;       // Rack mode: which 8 rack presets, 0-15
  uint8_t rackToggle = 0;     // 1 + the rack preset toggled on, 0 for none
  uint16_t rackToggleBefore = 0; // the loops to go back to when it turns off
  // Where the pedal is in the view flow (flow.h): switches 7 + 8 go to the
  // view after it. (Firmware before the flow kept the view before this one
  // here.)
  uint8_t flowPosition = 0;
} PedalState;

static_assert(offsetof(PedalState, footswitchMode) == 34,
              "the pedal state of firmware 1.1 moved");

enum SEND_TO : byte {
  SEND_TO_DIN,
  SEND_TO_USB,
  SEND_TO_DIN_USB,
};

typedef struct {
  uint32_t format = 0; // SETTINGS_FORMAT once the settings are written
  uint16_t beatMs = 500;
  uint16_t longPressMs = 500;
  uint8_t midiThru = 0;
  SEND_TO sendTo = SEND_TO_DIN; // where preset messages and the clock go
  uint8_t remoteChannel = 16;   // CC 0-5 remote control: 0 off, else 1-16
  uint8_t clockOut = 0;
  // Since SETTINGS_FORMAT "TSE2". New settings go at the end.
  uint16_t doubleTapMs = 300; // how long a press waits for a second one
  uint8_t taeChannel = 1;     // 1-16
  // The CC of each TAE function after RIG (FX LOOP .. LINE EQ): 0 off, else
  // 1-31 or 64-95, as set in the TAE.
  uint8_t taeCc[TAE_FUNCTION_COUNT - 1] = {80, 81, 82, 83, 84, 85, 86};
  // Since SETTINGS_FORMAT "TSE3".
  // Two neighbours of switches 5-8 pressed together are a pair, at the cost
  // of a short wait on each of the four: 1 on, 0 off.
  uint8_t footPairs = 1;
} Settings;

static_assert(offsetof(Settings, doubleTapMs) == 12,
              "the settings of format TSE1 moved");
static_assert(offsetof(Settings, footPairs) == 22,
              "the settings of format TSE2 moved");
