#include "sim_hw.h"
#include <Adafruit_FRAM_SPI.h>
#include <Arduino.h>
#include <algorithm>

namespace sim {

static uint64_t clockMicros = 0;

uint64_t now() { return clockMicros; }
void advance(uint64_t micros) { clockMicros += micros; }

Port din;
Port display;
Port debug;
Port host;
uint8_t pins[64];
Fram fram;
UsbMidi usb;

// The Teensy 4 core's transmit buffers: 64 bytes on Serial1, 40 on Serial2.
// The firmware adds 4096 to Serial2 (addMemoryForWrite).
static const size_t DIN_TX_BUFFER = 64;
static const size_t DISPLAY_TX_BUFFER = 40;

struct Setup {
  Setup() {
    std::fill(pins, pins + sizeof(pins), HIGH);
    powerCycle();
  }
};
static Setup setupOnce;

void powerCycle() {
  for (Port *port : {&din, &display, &debug, &host}) {
    port->tx.clear();
    port->rx.clear();
    port->baud = 0;
    port->backlog = 0;
    port->backlogAt = clockMicros;
  }
  din.txCapacity = DIN_TX_BUFFER;
  display.txCapacity = DISPLAY_TX_BUFFER;
  usb.out.clear();
  usb.in.clear();
  usb.sysexHandler = nullptr;
  fram.writeEnabled = false;
}

void Port::write(uint8_t value) {
  if (txCapacity && baud) {
    double bytesPerMicro = baud / 10.0 / 1e6;
    backlog = std::max(0.0, backlog - (clockMicros - backlogAt) * bytesPerMicro);
    backlogAt = clockMicros;
    if (backlog >= txCapacity) {
      uint64_t wait = (uint64_t)((backlog - txCapacity + 1) / bytesPerMicro);
      clockMicros += wait;
      blockedMicros += wait;
      backlog = txCapacity - 1;
      backlogAt = clockMicros;
    }
    backlog += 1;
    maxBacklog = std::max(maxBacklog, backlog);
  }
  tx.push_back({value, clockMicros});
  if (onTx) {
    onTx(value);
  }
}

} // namespace sim

// Arduino.h

uint32_t millis() { return (uint32_t)(sim::now() / 1000); }
uint32_t micros() { return (uint32_t)sim::now(); }
void delay(uint32_t ms) { sim::advance((uint64_t)ms * 1000); }
void delayMicroseconds(uint32_t us) { sim::advance(us); }

void pinMode(uint8_t, uint8_t) {}
uint8_t digitalRead(uint8_t pin) {
  return pin < sizeof(sim::pins) ? sim::pins[pin] : HIGH;
}
void digitalWrite(uint8_t, uint8_t) {}

size_t Print::write(const uint8_t *buffer, size_t size) {
  for (size_t i = 0; i < size; i++) {
    write(buffer[i]);
  }
  return size;
}
size_t Print::write(const char *text) {
  return write((const uint8_t *)text, strlen(text));
}
size_t Print::print(const char *text) { return write(text); }
size_t Print::print(int value) { return printf("%d", value); }
size_t Print::println() { return write("\r\n"); }
size_t Print::println(const char *text) { return write(text) + println(); }
size_t Print::println(int value) { return print(value) + println(); }

int Print::printf(const char *format, ...) {
  va_list args;
  va_start(args, format);
  va_list copy;
  va_copy(copy, args);
  int length = vsnprintf(nullptr, 0, format, copy);
  va_end(copy);
  if (length > 0) {
    std::vector<char> text(length + 1);
    vsnprintf(text.data(), text.size(), format, args);
    write((const uint8_t *)text.data(), length);
  }
  va_end(args);
  return length;
}

void HardwareSerial::begin(uint32_t baud, uint16_t) { port->baud = baud; }
int HardwareSerial::available() { return (int)port->rx.size(); }
int HardwareSerial::read() {
  if (port->rx.empty()) {
    return -1;
  }
  uint8_t value = port->rx.front();
  port->rx.pop_front();
  return value;
}
int HardwareSerial::peek() { return port->rx.empty() ? -1 : port->rx.front(); }
void HardwareSerial::flush() {}
void HardwareSerial::clear() { port->rx.clear(); }
int HardwareSerial::availableForWrite() { return 64; }
size_t HardwareSerial::addMemoryForWrite(void *, size_t length) {
  port->txCapacity += length;
  return length;
}
size_t HardwareSerial::addMemoryForRead(void *, size_t length) {
  return length;
}
size_t HardwareSerial::write(uint8_t b) {
  port->write(b);
  return 1;
}
bool HardwareSerial::dtr() { return port->dtr; }
uint32_t HardwareSerial::baud() { return port->baud; }

usb_serial_class Serial(&sim::debug);
usb_serial_class SerialUSB1(&sim::host);
HardwareSerial Serial1(&sim::din);
HardwareSerial Serial2(&sim::display);

// usbMIDI. Data is cut to 7 bits and the channel to 1-16 as the core does.

static void sendUsb(std::vector<uint8_t> bytes) {
  sim::usb.out.push_back({std::move(bytes), sim::now()});
}

static uint8_t status(uint8_t type, uint8_t channel) {
  return type | ((channel - 1) & 0x0f);
}

void usb_midi_class::setHandleSysEx(void (*handler)(const uint8_t *, uint16_t,
                                                    bool)) {
  sim::usb.sysexHandler = handler;
}

// The core collects a SysEx in a buffer of 290 bytes (USB_MIDI_SYSEX_MAX). A
// longer one reaches the handler in pieces, all but the last with `complete`
// false. Here each piece is handed over in a block of exactly its length, so
// that the sanitizer sees a read past its end.
bool usb_midi_class::read() {
  static const size_t SYSEX_MAX = 290;
  if (sim::usb.in.empty()) {
    return false;
  }
  std::vector<uint8_t> message = std::move(sim::usb.in.front());
  sim::usb.in.pop_front();
  auto handler = sim::usb.sysexHandler;
  if (!handler) {
    return true;
  }
  size_t offset = 0;
  while (message.size() - offset > SYSEX_MAX) {
    std::vector<uint8_t> piece(message.begin() + offset,
                               message.begin() + offset + SYSEX_MAX);
    handler(piece.data(), (uint16_t)piece.size(), false);
    offset += SYSEX_MAX;
  }
  std::vector<uint8_t> piece(message.begin() + offset, message.end());
  handler(piece.data(), (uint16_t)piece.size(), true);
  return true;
}

void usb_midi_class::sendNoteOff(uint8_t note, uint8_t velocity,
                                 uint8_t channel) {
  sendUsb({status(0x80, channel), (uint8_t)(note & 0x7f),
           (uint8_t)(velocity & 0x7f)});
}
void usb_midi_class::sendNoteOn(uint8_t note, uint8_t velocity,
                                uint8_t channel) {
  sendUsb({status(0x90, channel), (uint8_t)(note & 0x7f),
           (uint8_t)(velocity & 0x7f)});
}
void usb_midi_class::sendControlChange(uint8_t control, uint8_t value,
                                       uint8_t channel) {
  sendUsb({status(0xb0, channel), (uint8_t)(control & 0x7f),
           (uint8_t)(value & 0x7f)});
}
void usb_midi_class::sendProgramChange(uint8_t program, uint8_t channel) {
  sendUsb({status(0xc0, channel), (uint8_t)(program & 0x7f)});
}
void usb_midi_class::sendRealTime(uint8_t type) {
  switch (type) {
  case 0xF8:
  case 0xF9:
  case 0xFA:
  case 0xFB:
  case 0xFC:
  case 0xFE:
  case 0xFF:
    sendUsb({type});
    break;
  }
}
void usb_midi_class::sendSysEx(uint32_t length, const uint8_t *data,
                               bool hasTerm) {
  std::vector<uint8_t> bytes;
  if (!hasTerm) {
    bytes.push_back(0xf0);
  }
  bytes.insert(bytes.end(), data, data + length);
  if (!hasTerm) {
    bytes.push_back(0xf7);
  }
  for (size_t i = 1; i + 1 < bytes.size(); i++) {
    if (bytes[i] & 0x80) {
      sim::usb.badSysexBytes++;
    }
  }
  sendUsb(std::move(bytes));
}

usb_midi_class usbMIDI;

// The FRAM

static void framBusy(size_t bytes) {
  uint64_t micros = (uint64_t)bytes * sim::fram.microsPerByte;
  sim::fram.busyMicros += micros;
  sim::advance(micros);
}

bool Adafruit_FRAM_SPI::begin(uint8_t) { return true; }

bool Adafruit_FRAM_SPI::writeEnable(bool enable) {
  sim::fram.writeEnabled = enable;
  framBusy(1);
  return true;
}

bool Adafruit_FRAM_SPI::write(uint32_t address, const uint8_t *values,
                              size_t count) {
  framBusy(3 + count);
  if (!sim::fram.writeEnabled) {
    sim::fram.writesIgnored++;
    return true;
  }
  if (address + count > sim::Fram::SIZE) {
    sim::fram.outOfRange++;
  }
  for (size_t i = 0; i < count; i++) {
    sim::fram.bytes[(address + i) % sim::Fram::SIZE] = values[i];
  }
  sim::fram.writes++;
  sim::fram.bytesWritten += count;
  sim::fram.log.push_back({address, (uint32_t)count, sim::now()});
  sim::fram.writeEnabled = false;
  return true;
}

bool Adafruit_FRAM_SPI::write8(uint32_t address, uint8_t value) {
  return write(address, &value, 1);
}

bool Adafruit_FRAM_SPI::read(uint32_t address, uint8_t *values, size_t count) {
  framBusy(3 + count);
  if (address + count > sim::Fram::SIZE) {
    sim::fram.outOfRange++;
  }
  for (size_t i = 0; i < count; i++) {
    values[i] = sim::fram.bytes[(address + i) % sim::Fram::SIZE];
  }
  sim::fram.reads++;
  sim::fram.bytesRead += count;
  return true;
}

uint8_t Adafruit_FRAM_SPI::read8(uint32_t address) {
  uint8_t value = 0;
  read(address, &value, 1);
  return value;
}
