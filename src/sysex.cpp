#include "sysex.h"
#include "flow.h"
#include "links.h"
#include "pedal_state.h"
#include "presets.h"
#include "rack.h"
#include "settings.h"
#include "storage.h"
#include "tap.h"
#include "types.h"
#include "ui.h"
#include "view_page.h"

const uint8_t SYSEX_START = 0xf0;
const uint8_t SYSEX_STOP = 0xf7;
const uint8_t SYSEX_DEV = 23;
const uint16_t SYSEX_FRAME_SIZE = 4; // F0, the device and the request; F7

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
void sendViewState(uint8_t view);
void receiveViewState(const uint8_t *buffer, uint16_t length);

// How long the payload of a request has to be, or -1 for a request this
// firmware doesn't know. A longer one is fine: an editor may send more.
static int16_t requestPayloadSize(uint8_t request) {
  switch (request) {
  case SEND_CONTROLLER_PRESET_STATE:
    return sizeof(ControllerState);
  case SEND_RACK_PRESET_STATE:
    return sizeof(RackState);
  case SEND_RACK_LOOP_NAMES:
    return sizeof(PresetName) * RACK_LOOP_COUNT;
  case SEND_VIEW_STATE:
    return 1 + sizeof(View);
  case REQUEST_CONTROLLER_PRESET_STATE:
  case REQUEST_RACK_PRESET_STATE:
  case REQUEST_VIEW_STATE:
    return 1;
  case REQUEST_RACK_LOOP_NAMES:
  case REQUEST_CONTROLLER_PRESET_IDS:
  case REQUEST_RACK_PRESET_IDS:
  case PING:
  case RESET:
    return 0;
  }
  return -1;
}

// The requests whose payload starts with the number of a preset.
static bool hasPresetNumber(uint8_t request) {
  return request == SEND_CONTROLLER_PRESET_STATE ||
         request == REQUEST_CONTROLLER_PRESET_STATE ||
         request == SEND_RACK_PRESET_STATE ||
         request == REQUEST_RACK_PRESET_STATE;
}

// A message is F0, the device, the request, the payload, F7. One that is
// in pieces, not ours, or shorter than its request needs is dropped before
// anything sizes a buffer by it or reads its payload. So is one for a preset
// that doesn't exist.
void onSysexUSB(const uint8_t *data, uint16_t length, bool complete) {
  if (!complete || length < SYSEX_FRAME_SIZE || data[0] != SYSEX_START ||
      data[1] != SYSEX_DEV) {
    return;
  }
  uint16_t size = length - SYSEX_FRAME_SIZE;
  int16_t needed = requestPayloadSize(data[2]);
  if (needed < 0 || size < (uint16_t)needed) {
    return;
  }
  if (hasPresetNumber(data[2]) && data[3] >= PRESET_COUNT) {
    return;
  }
  REQUEST_TYPES request = getRequestType(data);
  // One byte more than the payload: a request without one has no empty
  // buffer.
  uint8_t buffer[size + 1] = {};
  stripSysexConstants(data, buffer, length);

  switch (request) {
  case SEND_CONTROLLER_PRESET_STATE: {
    receiveControllerState((ControllerState *)buffer);
    receivePresetOptions(buffer, size);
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
  // Its name shows on the tiles that point to it.
  case SEND_RACK_PRESET_STATE: {
    receiveRackState((RackState *)buffer);
    updateNextionPresets();
    updatePerfUser();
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
    updatePerfUser();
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
  case REQUEST_VIEW_STATE: {
    sendViewState(buffer[0]);
    break;
  }
  case SEND_VIEW_STATE: {
    receiveViewState(buffer, size);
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

// The options byte follows the preset, and the two bytes of its link (type,
// target) follow that. An older editor doesn't send them: what is stored
// stays.
void receivePresetOptions(const uint8_t *buffer, uint16_t length) {
  uint8_t index = ((ControllerState *)buffer)->index;
  if (length > sizeof(ControllerState)) {
    setPresetOptions(index, buffer[sizeof(ControllerState)]);
  }
  if (length > sizeof(ControllerState) + sizeof(Link)) {
    setPresetLink(index, linkOfBytes(buffer[sizeof(ControllerState) + 1],
                                     buffer[sizeof(ControllerState) + 2]));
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

// The state, then the preset's options byte and its link (an older editor
// ignores them).
void sendControllerState(uint8_t index) {
  ControllerState controllerState = {};
  uint8_t response[sizeof(ControllerState) + 1 + sizeof(Link)] = {};
  Link link = presetLink(index);
  readControllerPreset(index, &controllerState.preset);
  readControllerBankName(index / 8, controllerState.bankName);
  controllerState.index = index;
  memcpy(response, &controllerState, sizeof(controllerState));
  response[sizeof(controllerState)] = isOnOffPreset(index) ? ON_OFF_OPTION : 0;
  response[sizeof(controllerState) + 1] = linkTypeByte(link);
  response[sizeof(controllerState) + 2] = link.target;
  sendResponse(response, RECEIVE_CONTROLLER_PRESET_STATE, sizeof(response));
}

// The view's number (0-2 the user views, 3 the NAMplifire view), then type
// and target of its 8 slots.
void sendViewState(uint8_t view) {
  if (view >= VIEW_COUNT) {
    return;
  }
  uint8_t response[1 + sizeof(View)] = {};
  response[0] = view;
  for (uint8_t slot = 0; slot < VIEW_SLOTS; slot++) {
    Link link = viewSlot(view, slot);
    response[1 + slot * sizeof(Link)] = linkTypeByte(link);
    response[2 + slot * sizeof(Link)] = link.target;
  }
  sendResponse(response, RECEIVE_VIEW_STATE, sizeof(response));
}

// The answer is the view as it is stored: a slot that can't be is empty.
void receiveViewState(const uint8_t *buffer, uint16_t length) {
  if (length < 1 + sizeof(View) || buffer[0] >= VIEW_COUNT) {
    return;
  }
  uint8_t view = buffer[0];
  View slots;
  for (uint8_t slot = 0; slot < VIEW_SLOTS; slot++) {
    slots[slot] = linkOfBytes(buffer[1 + slot * sizeof(Link)],
                              buffer[2 + slot * sizeof(Link)]);
  }
  setView(view, slots);
  sendViewState(view);
  onViewWritten(view);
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
    // No toggle name: an On/Off preset that is on shows its name.
    snprintf(controllerPreset.presetName, sizeof(PresetName), "P%d", program);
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
  clearLinks();
  clearFlow();
  resetSettings();
  // The tempo is one of the settings: the taps and the clock go by it.
  setupTap();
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
