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
  TAP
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
