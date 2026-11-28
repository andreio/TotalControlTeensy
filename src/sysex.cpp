#include "sysex.h"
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
template <typename T, typename P>
void receiveState(T *buffer, uint32_t presetsAddress, uint32_t banksAddress);
template <typename T>
void sendPresetIds(uint32_t presetAddress, uint32_t bankAddress,
                   RESPONSE_TYPES responseType);
template <typename T, typename P>
void sendState(uint8_t index, uint32_t presetsAddress, uint32_t banksAddress,
               RESPONSE_TYPES responseType);
void receiveRackLoopNames(PresetName loopNames[9]);
void sendRackLoopNames();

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
    sendResponse((uint8_t *){}, PONG, 0);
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
  receiveState<ControllerState, ControllerPreset>(
      buffer, CONTROLLER_PRESETS_ADDRESS, CONTROLLER_BANK_NAMES_ADDRESS);
  sendControllerPresetIds();
}

void receiveRackState(RackState *buffer) {
  receiveState<RackState, RackPreset>(buffer, RACK_PRESETS_ADDRESS,
                                      RACK_BANK_NAMES_ADDRESS);
  sendRackPresetIds();
}

void receiveRackLoopNames(PresetName loopNames[9]) {
  fram.writeEnable(true);
  fram.write(RACK_LOOP_NAMES_ADDRESS, (uint8_t *)loopNames,
             sizeof(PresetName[9]));
  fram.writeEnable(false);
  sendRackLoopNames();
}

void sendControllerPresetIds() {
  sendPresetIds<ControllerPreset>(CONTROLLER_PRESETS_ADDRESS,
                                  CONTROLLER_BANK_NAMES_ADDRESS,
                                  RECEIVE_CONTROLLER_PRESET_IDS);
}

void sendRackPresetIds() {
  sendPresetIds<RackPreset>(RACK_PRESETS_ADDRESS, RACK_BANK_NAMES_ADDRESS,
                            RECEIVE_RACK_PRESET_IDS);
}

void sendControllerState(uint8_t index) {
  sendState<ControllerState, ControllerPreset>(
      index, CONTROLLER_PRESETS_ADDRESS, CONTROLLER_BANK_NAMES_ADDRESS,
      RECEIVE_CONTROLLER_PRESET_STATE);
}

void sendRackState(uint8_t index) {
  sendState<RackState, RackPreset>(index, RACK_PRESETS_ADDRESS,
                                   RACK_BANK_NAMES_ADDRESS,
                                   RECEIVE_RACK_PRESET_STATE);
}

void sendRackLoopNames() {
  PresetName loopNames[9] = {};
  fram.read(RACK_LOOP_NAMES_ADDRESS, (uint8_t *)loopNames,
            sizeof(PresetName[9]));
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
    fram.writeEnable(true);
    fram.write(CONTROLLER_PRESETS_ADDRESS + sizeof(ControllerPreset) * i,
               (uint8_t *)(&controllerPreset), sizeof(ControllerPreset));
    fram.writeEnable(false);

    snprintf(rackPreset.presetName, 9, "RP%d", program);
    fram.writeEnable(true);
    fram.write(RACK_PRESETS_ADDRESS + sizeof(RackPreset) * i,
               (uint8_t *)(&rackPreset), sizeof(rackPreset));
    fram.writeEnable(false);
    if (!program) {
      const uint8_t bank = i / 8;

      snprintf(controllerBank, sizeof(PresetName), "B%d", bank);
      snprintf(rackBank, sizeof(PresetName), "RB%d", bank);
      fram.writeEnable(true);
      fram.write(CONTROLLER_BANK_NAMES_ADDRESS + sizeof(PresetName) * bank,
                 (uint8_t *)(&controllerBank), sizeof(PresetName));
      fram.writeEnable(false);
      fram.writeEnable(true);
      fram.write(RACK_BANK_NAMES_ADDRESS + sizeof(PresetName) * bank,
                 (uint8_t *)(&rackBank), sizeof(PresetName));
      fram.writeEnable(false);
    }
  }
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
void receiveState(T *buffer, uint32_t presetsAddress, uint32_t banksAddress) {
  fram.writeEnable(true);
  fram.write(banksAddress + sizeof(PresetName) * (buffer->index / 8),
             (uint8_t *)buffer->bankName, sizeof(PresetName));
  fram.writeEnable(false);
  fram.writeEnable(true);
  fram.write(presetsAddress + sizeof(P) * (buffer->index),
             (uint8_t *)&(buffer->preset), sizeof(P));
  fram.writeEnable(false);
}

template <typename T>
void sendPresetIds(uint32_t presetAddress, uint32_t bankAddress,
                   RESPONSE_TYPES responseType) {
  PresetID presetIds[128] = {};
  int presetNameOffset = offsetof(T, presetName);
  for (uint8_t i = 0; i < 128; i++) {
    presetIds[i].index = i;
    fram.read(presetAddress + i * sizeof(T) + presetNameOffset,
              (uint8_t *)(presetIds[i].presetName), sizeof(PresetName));
    fram.read(bankAddress + (i / 8) * sizeof(PresetName),
              (uint8_t *)(presetIds[i].bankName), sizeof(PresetName));
  }
  sendResponse((uint8_t *)presetIds, responseType, sizeof(presetIds));
}

template <typename S, typename P>
void sendState(uint8_t index, uint32_t presetsAddress, uint32_t banksAddress,
               RESPONSE_TYPES responseType) {
  S controllerState = {};
  fram.read(presetsAddress + sizeof(P) * index,
            (uint8_t *)&(controllerState.preset), sizeof(P));
  fram.read(banksAddress + sizeof(PresetName) * (index / 8),
            (uint8_t *)controllerState.bankName, sizeof(PresetName));
  controllerState.index = index;
  sendResponse((uint8_t *)(&controllerState), responseType,
               sizeof(controllerState));
}
