#include "sysex.h"
#include "pedal_state.h"
#include "presets.h"
#include "settings.h"
#include "storage.h"
#include "types.h"
#include "ui.h"

const uint8_t SYSEX_START = 0xf0;
const uint8_t SYSEX_STOP = 0xf7;
const uint8_t SYSEX_DEV = 23;

void stripSysexConstants(const uint8_t *buffer, uint8_t *newBuffer,
                         size_t bufferLength);
void insertSysexConstants(uint8_t *buffer, RESPONSE_TYPES response);
REQUEST_TYPES getRequestType(const uint8_t *buffer);
void sendControllerState(uint8_t index);
void sendResponse(uint8_t *data, RESPONSE_TYPES response, size_t dataSize);
void sendControllerPresetIds();
void sendRackPresetIds();
void sendRackState(uint8_t index);
void receiveControllerState(ControllerState *buffer);
void receiveRackState(RackState *buffer);
void reset();
typedef void (*ReadName)(uint8_t index, PresetName name);
typedef void (*WriteName)(uint8_t index, const PresetName name);
template <typename T, typename P>
void receiveState(T *buffer, void (*writePreset)(uint8_t, const P *),
                  WriteName writeBankName);
void sendPresetIds(ReadName readPresetName, ReadName readBankName,
                   RESPONSE_TYPES responseType);
template <typename T, typename P>
void sendState(uint8_t index, void (*readPreset)(uint8_t, P *),
               ReadName readBankName, RESPONSE_TYPES responseType);
void receiveRackLoopNames(PresetName loopNames[9]);
void sendRackLoopNames();
void receivePresetOptions(const uint8_t *buffer, uint16_t length);

void onSysexUSB(const uint8_t *data, uint16_t length, bool complete) {
  if (data[1] != 23) {
    return;
  }
  REQUEST_TYPES request = getRequestType(data);
  uint8_t buffer[length - 4] = {};
  stripSysexConstants(data, buffer, length);

  switch (request) {
  case SEND_CONTROLLER_PRESET_STATE: {
    receiveControllerState((ControllerState *)buffer);
    receivePresetOptions(buffer, length - 4);
    uint8_t index = ((ControllerState *)buffer)->index;
    selectBank(index / 8);
    break;
  }
  case REQUEST_CONTROLLER_PRESET_STATE: {
    uint8_t index = buffer[0];
    sendControllerState(index);
    selectBank(index / 8);
    break;
  }
  case REQUEST_CONTROLLER_PRESET_IDS: {
    sendControllerPresetIds();
    break;
  }
  case SEND_RACK_PRESET_STATE: {
    receiveRackState((RackState *)buffer);
    break;
  }
  case REQUEST_RACK_PRESET_STATE: {
    uint8_t index = buffer[0];
    sendRackState(index);
    break;
  }
  case REQUEST_RACK_PRESET_IDS: {
    sendRackPresetIds();
    break;
  }
  case SEND_RACK_LOOP_NAMES: {
    receiveRackLoopNames((PresetName *)buffer);
    updateUI();
    break;
  }
  case REQUEST_RACK_LOOP_NAMES: {
    sendRackLoopNames();
    break;
  }
  case PING: {
    sendResponse(nullptr, PONG, 0);
    break;
  }
  case RESET: {
    reset();
    break;
  }
  }
  usbMIDI.send_now();
}

void receiveControllerState(ControllerState *buffer) {
  receiveState<ControllerState, ControllerPreset>(buffer, writeControllerPreset,
                                                  writeControllerBankName);
  sendControllerPresetIds();
}

// The options byte follows the preset. An older editor doesn't send it: the
// stored options stay.
void receivePresetOptions(const uint8_t *buffer, uint16_t length) {
  uint8_t index = ((ControllerState *)buffer)->index;
  if (length > sizeof(ControllerState)) {
    setPresetOptions(index, buffer[sizeof(ControllerState)]);
  }
  onPresetWritten(index);
}

void receiveRackState(RackState *buffer) {
  receiveState<RackState, RackPreset>(buffer, writeRackPreset,
                                      writeRackBankName);
  sendRackPresetIds();
}

void receiveRackLoopNames(PresetName loopNames[9]) {
  writeRackLoopNames(loopNames);
  sendRackLoopNames();
}

void sendControllerPresetIds() {
  sendPresetIds(readControllerPresetName, readControllerBankName,
                RECEIVE_CONTROLLER_PRESET_IDS);
}

void sendRackPresetIds() {
  sendPresetIds(readRackPresetName, readRackBankName, RECEIVE_RACK_PRESET_IDS);
}

// The state, then the preset's options byte (an older editor ignores it).
void sendControllerState(uint8_t index) {
  ControllerState controllerState = {};
  uint8_t response[sizeof(ControllerState) + 1] = {};
  readControllerPreset(index, &controllerState.preset);
  readControllerBankName(index / 8, controllerState.bankName);
  controllerState.index = index;
  memcpy(response, &controllerState, sizeof(controllerState));
  response[sizeof(controllerState)] = isOnOffPreset(index) ? ON_OFF_OPTION : 0;
  sendResponse(response, RECEIVE_CONTROLLER_PRESET_STATE, sizeof(response));
}

void sendRackState(uint8_t index) {
  sendState<RackState, RackPreset>(index, readRackPreset, readRackBankName,
                                   RECEIVE_RACK_PRESET_STATE);
}

void sendRackLoopNames() {
  PresetName loopNames[9] = {};
  readRackLoopNames(loopNames);
  sendResponse((uint8_t *)loopNames, RECEIVE_RACK_LOOP_NAMES,
               sizeof(PresetName[9]));
}

void reset() {
  ControllerPreset controllerPreset = {};
  RackPreset rackPreset = {};
  PresetName controllerBank = {};
  PresetName rackBank = {};
  for (int i = 0; i < 128; i++) {
    const uint8_t program = i % 8;
    snprintf(controllerPreset.presetName, sizeof(PresetName), "P%d", program);
    snprintf(controllerPreset.toggleName, sizeof(PresetName), "T%d", program);
    writeControllerPreset(i, &controllerPreset);

    snprintf(rackPreset.presetName, 9, "RP%d", program);
    writeRackPreset(i, &rackPreset);
    if (!program) {
      const uint8_t bank = i / 8;

      snprintf(controllerBank, sizeof(PresetName), "B%d", bank);
      snprintf(rackBank, sizeof(PresetName), "RB%d", bank);
      writeControllerBankName(bank, controllerBank);
      writeRackBankName(bank, rackBank);
    }
  }
  clearPedalState();
  resetSettings();
  selectBank(currentBank.index);
}

void sendResponse(uint8_t *data, RESPONSE_TYPES responseType, size_t dataSize) {
  uint8_t response[dataSize + 2] = {};
  insertSysexConstants(response, responseType);
  memcpy(response + 2, data, dataSize);
  usbMIDI.sendSysEx(dataSize + 2, response);
}

void insertSysexConstants(uint8_t *buffer, RESPONSE_TYPES responseType) {
  buffer[0] = SYSEX_DEV;
  buffer[1] = responseType;
}

void stripSysexConstants(const uint8_t *buffer, uint8_t *newBuffer,
                         size_t bufferLength) {
  memcpy(newBuffer, buffer + 3, bufferLength - 4);
}

REQUEST_TYPES getRequestType(const uint8_t *buffer) {
  return (REQUEST_TYPES)buffer[2];
}

template <typename T, typename P>
void receiveState(T *buffer, void (*writePreset)(uint8_t, const P *),
                  WriteName writeBankName) {
  writeBankName(buffer->index / 8, buffer->bankName);
  writePreset(buffer->index, &(buffer->preset));
}

void sendPresetIds(ReadName readPresetName, ReadName readBankName,
                   RESPONSE_TYPES responseType) {
  PresetID presetIds[128] = {};
  for (uint8_t i = 0; i < 128; i++) {
    presetIds[i].index = i;
    readPresetName(i, presetIds[i].presetName);
    readBankName(i / 8, presetIds[i].bankName);
  }
  sendResponse((uint8_t *)presetIds, responseType, sizeof(presetIds));
}

template <typename S, typename P>
void sendState(uint8_t index, void (*readPreset)(uint8_t, P *),
               ReadName readBankName, RESPONSE_TYPES responseType) {
  S controllerState = {};
  readPreset(index, &(controllerState.preset));
  readBankName(index / 8, controllerState.bankName);
  controllerState.index = index;
  sendResponse((uint8_t *)(&controllerState), responseType,
               sizeof(controllerState));
}
