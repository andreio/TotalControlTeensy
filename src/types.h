#pragma once

#include <Arduino.h>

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
  RESET
};

enum RESPONSE_TYPES : byte {
  RECEIVE_CONTROLLER_PRESET_STATE,
  RECEIVE_RACK_PRESET_STATE,
  RECEIVE_CONTROLLER_PRESET_IDS,
  RECEIVE_RACK_PRESET_IDS,
  RECEIVE_RACK_LOOP_NAMES,
  PONG,
};

enum MSG_TYPE : byte {
  NONE_TYPE,
  PC,
  CC,
  TCCC,
  TCPC,
};

enum MSG_ACTION : byte {
  NONE_ACTION,
  PRESS,
  RELEASE,
  LONG_PRESS,
  LONG_PRESS_RELEASE,
  TAP,
  SECOND_PRESS // an On/Off preset pressed again turns off and sends these
};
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
} PedalState;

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
} Settings;
