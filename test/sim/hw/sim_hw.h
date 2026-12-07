#pragma once

// The simulated hardware of the pedal: a clock, the switch pins, four serial
// ports, USB MIDI and the FRAM. The firmware reaches it through the stand-ins
// in stubs/ (Arduino.h, Adafruit_FRAM_SPI.h); the harness drives and reads it
// directly. It outlives the firmware: a power cycle loads the firmware anew
// and keeps the FRAM and the switches.

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <vector>

namespace sim {

// Time, in microseconds since the harness started.
uint64_t now();
void advance(uint64_t micros);

struct TxByte {
  uint8_t value;
  uint64_t at; // when the firmware wrote it
};

// A serial port, seen from the firmware: tx is what it wrote, rx what it
// will read.
struct Port {
  std::vector<TxByte> tx;
  std::deque<uint8_t> rx;
  uint32_t baud = 0;
  bool dtr = false; // USB serial: a terminal holds the port
  // A UART sends 10 bits per byte at its baud rate, out of a buffer. While
  // the buffer is full, a write waits (the clock moves). 0: not a UART, a
  // write never waits.
  size_t txCapacity = 0;
  double backlog = 0; // bytes in the buffer
  uint64_t backlogAt = 0;
  // Since the harness started, over all boots.
  double maxBacklog = 0;
  uint64_t blockedMicros = 0; // how long writes have waited
  // Called for every byte the firmware writes.
  std::function<void(uint8_t)> onTx;

  void write(uint8_t value);
};

extern Port din;     // Serial1: DIN MIDI, the rack
extern Port display; // Serial2: the Nextion
extern Port debug;   // Serial: USB serial, debug output
extern Port host;    // SerialUSB1: USB serial, the pass-through

// Digital pins: HIGH unless the harness pulls one LOW (a switch pressed).
extern uint8_t pins[64];

// An SPI FRAM of 64 KB. A write needs the write-enable latch, which the
// chip drops after every write.
struct Fram {
  static const size_t SIZE = 65536;
  uint8_t bytes[SIZE] = {};
  bool writeEnabled = false;
  uint64_t reads = 0;
  uint64_t writes = 0;
  uint64_t bytesRead = 0;
  uint64_t bytesWritten = 0;
  uint64_t outOfRange = 0;    // reads and writes that leave the chip
  uint64_t writesIgnored = 0; // writes without the write-enable latch
  // SPI at the library's 1 MHz: 8 microseconds per byte, 3 bytes of opcode
  // and address per transfer. The clock moves by it.
  uint32_t microsPerByte = 8;
  uint64_t busyMicros = 0;
  struct Write {
    uint32_t address;
    uint32_t size;
    uint64_t at;
  };
  std::vector<Write> log;
};
extern Fram fram;

struct UsbMessage {
  std::vector<uint8_t> bytes; // as on a MIDI wire; a SysEx with F0 and F7
  uint64_t at;
};

struct UsbMidi {
  std::vector<UsbMessage> out;
  // SysEx messages from the host, each with F0 and F7.
  std::deque<std::vector<uint8_t>> in;
  void (*sysexHandler)(const uint8_t *data, uint16_t length,
                       bool complete) = nullptr;
  // Data bytes over 0x7F that the firmware put in a SysEx: they would break
  // the MIDI stream.
  uint64_t badSysexBytes = 0;
};
extern UsbMidi usb;

// Power off and on: the ports are empty and at no baud, the USB handler is
// gone. The FRAM, the pins and the clock stay.
void powerCycle();

} // namespace sim
