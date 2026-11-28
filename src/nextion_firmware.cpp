#include "nextion_firmware.h"
#include "Arduino.h"
#include "nextion_main.h"

void sendFirmwareUpdateStep();
void initiateNextionFirmwareUpdate(uint32_t fileSize);
void processNextionFirmwareChunk();
void processNextionFirmwareAck();
void processNextionReady();
void flushUploadBuffer();
void toggleFirmwareBufferOffset();
void readFirmwareSerial();
bool processNextionFirmwareResponse();
bool isNextionFirmwareUpdating();

enum NEXTION_FIRMWARE_STEP {
  STEP_UPDATE_FIRMWARE_REQUEST_RECEIVED = 0,
  STEP_WAITING_FOR_DISPLAY = 1,
  STEP_UPDATING_FIRMWARE = 2,
  STEP_UPDATED_SUCCESFULLY = 3,
  STEP_FIRMWARE_READY = 4
};

const size_t NEXTION_FIRMWARE_PACKET_SIZE = 4096;
uint8_t *nextionSerialBuffer = (uint8_t *)malloc(NEXTION_FIRMWARE_PACKET_SIZE);

uint8_t *firmwareUploadPacketBuffer =
    (uint8_t *)malloc(NEXTION_FIRMWARE_PACKET_SIZE * 2);
int firmwareUploadPacketLength = 0;
int firmwareUploadPacketOffset = 0;
NEXTION_FIRMWARE_STEP nextionFirmwareStep = STEP_FIRMWARE_READY;

int NEXTION_FILESIZE_LENGTH = 4;
const int CHUNK_SIZE_UNSET = 0;
int nextChunkSize = CHUNK_SIZE_UNSET;
bool isFirmwareUpdateRunning = false;

void sendFirmwareUpdateStep() { FIRMWARE_SERIAL.write(nextionFirmwareStep); }

void readFirmwareSerial() {
  if (!FIRMWARE_SERIAL.available()) {
    return;
  }
  switch (nextionFirmwareStep) {
  case STEP_FIRMWARE_READY: {
    if (FIRMWARE_SERIAL.available() != NEXTION_FILESIZE_LENGTH) {
      break;
    }
    uint32_t filesize = (0 | (uint32_t(FIRMWARE_SERIAL.read()) << 24) |
                         (uint32_t(FIRMWARE_SERIAL.read()) << 16) |
                         (uint32_t(FIRMWARE_SERIAL.read()) << 8) |
                         uint32_t(FIRMWARE_SERIAL.read()));
    initiateNextionFirmwareUpdate(filesize);
    break;
  }
  case STEP_UPDATING_FIRMWARE:
    processNextionFirmwareChunk();
  }
}

bool processNextionFirmwareResponse() {
  if ((nextionFirmwareStep == STEP_FIRMWARE_READY)) {
    return false;
  }
  if (!NEXTION.available()) {
    return true;
  }

  uint8_t response = NEXTION.read();
  switch (response) {
  case FIRMWARE_ACK:
    processNextionFirmwareAck();
    break;

  case NEXTION_READY:
    processNextionReady();
    break;
  }
  return true;
}

void processNextionFirmwareAck() { flushUploadBuffer(); }
void processNextionReady() {
  nextionFirmwareStep = STEP_FIRMWARE_READY;
  sendFirmwareUpdateStep();
}

void initiateNextionFirmwareUpdate(uint32_t filesize) {
  nextionFirmwareStep = STEP_UPDATING_FIRMWARE;
  sendFirmwareUpdateStep();
  NEXTION_PRINT("whmi-wri %d,%d,y", filesize, NEXTION_HIGH_BAUD);
}

void toggleFirmwareBufferOffset() {
  if (!firmwareUploadPacketOffset) {
    firmwareUploadPacketOffset = NEXTION_FIRMWARE_PACKET_SIZE;
  } else {
    firmwareUploadPacketOffset = 0;
  }
}

void processNextionFirmwareChunk() {
  if (!FIRMWARE_SERIAL.available()) {
    return;
  }

  if (nextChunkSize == CHUNK_SIZE_UNSET) {
    if (FIRMWARE_SERIAL.available() < 2) {
      return;
    }
    nextChunkSize = (0 | (uint32_t(FIRMWARE_SERIAL.read()) << 8) |
                     uint32_t(FIRMWARE_SERIAL.read()));
  }
  const int remaining = FIRMWARE_SERIAL.available();
  if (!remaining) {
    return;
  }

  size_t nextBytesSize =
      min(nextChunkSize - firmwareUploadPacketLength, remaining);

  FIRMWARE_SERIAL.readBytes((char *)firmwareUploadPacketBuffer +
                                firmwareUploadPacketLength +
                                firmwareUploadPacketOffset,
                            nextBytesSize);
  firmwareUploadPacketLength += nextBytesSize;
}

void flushUploadBuffer() {
  NEXTION.write(firmwareUploadPacketBuffer + firmwareUploadPacketOffset,
                nextChunkSize);
  if (NEXTION.available() >= 2) {
    int first = NEXTION.read();
    int second = NEXTION.read();
    DEBUG_PRINTF("%02X:%02X\n", first, second);
  }
  nextChunkSize = 0;
  firmwareUploadPacketLength = 0;
  toggleFirmwareBufferOffset();
  sendFirmwareUpdateStep();
}

bool isNextionFirmwareUpdating() {
  return nextionFirmwareStep == STEP_UPDATING_FIRMWARE;
}

bool processNextionFirmware() {
  readFirmwareSerial();
  processNextionFirmwareResponse();
  return isNextionFirmwareUpdating();
}

void nextionFirmwareSetup() {
  FIRMWARE_SERIAL.begin(1);
  NEXTION.addMemoryForWrite(nextionSerialBuffer, NEXTION_FIRMWARE_PACKET_SIZE);
}