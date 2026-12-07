#pragma once

// Arduino.h for the simulator: what the firmware and its libraries (MIDI
// Library, Bounce2) use of the Teensy core, on top of the simulated hardware
// in hw/sim_hw.h. Nothing here is built for the pedal.

#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h> // uint
#include <utility>

typedef uint8_t byte;
typedef bool boolean;

#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define INPUT_PULLDOWN 3

// As in the Teensy core (cores/teensy4/wiring.h).
template <class A, class B>
constexpr auto min(A &&a, B &&b)
    -> decltype(a < b ? std::forward<A>(a) : std::forward<B>(b)) {
  return a < b ? std::forward<A>(a) : std::forward<B>(b);
}
template <class A, class B>
constexpr auto max(A &&a, B &&b)
    -> decltype(a < b ? std::forward<A>(a) : std::forward<B>(b)) {
  return a >= b ? std::forward<A>(a) : std::forward<B>(b);
}
#define constrain(amt, low, high)                                              \
  ({                                                                           \
    typeof(amt) _amt = (amt);                                                  \
    typeof(low) _low = (low);                                                  \
    typeof(high) _high = (high);                                               \
    (_amt < _low) ? _low : ((_amt > _high) ? _high : _amt);                    \
  })

// The simulated clock: it moves when the test says so, and while the
// firmware waits for a serial port or the FRAM.
uint32_t millis();
uint32_t micros();
void delay(uint32_t ms);
void delayMicroseconds(uint32_t us);

void pinMode(uint8_t pin, uint8_t mode);
uint8_t digitalRead(uint8_t pin);
void digitalWrite(uint8_t pin, uint8_t value);

class Print {
public:
  virtual ~Print() {}
  virtual size_t write(uint8_t b) = 0;
  virtual size_t write(const uint8_t *buffer, size_t size);
  size_t write(const char *text);
  size_t print(const char *text);
  size_t print(int value);
  size_t println();
  size_t println(const char *text);
  size_t println(int value);
  int printf(const char *format, ...) __attribute__((format(printf, 2, 3)));
};

class Stream : public Print {
public:
  virtual int available() = 0;
  virtual int read() = 0;
  virtual int peek() = 0;
};

namespace sim {
struct Port;
}

// One class for the UARTs (Serial1, Serial2) and the USB serial ports
// (Serial, SerialUSB1): each is a simulated port.
class HardwareSerial : public Stream {
public:
  explicit HardwareSerial(sim::Port *port) : port(port) {}
  void begin(uint32_t baud, uint16_t format = 0);
  void end() {}
  int available() override;
  int read() override;
  int peek() override;
  void flush();
  void clear();
  int availableForWrite();
  size_t addMemoryForWrite(void *buffer, size_t length);
  size_t addMemoryForRead(void *buffer, size_t length);
  size_t write(uint8_t b) override;
  using Print::write;
  // USB serial only.
  bool dtr();
  uint32_t baud();
  operator bool() { return true; }

private:
  sim::Port *port;
};
typedef HardwareSerial usb_serial_class;

extern usb_serial_class Serial;     // debug output
extern usb_serial_class SerialUSB1; // pass-through to the display and the rack
extern HardwareSerial Serial1;      // DIN MIDI, the rack
extern HardwareSerial Serial2;      // the Nextion display

// usbMIDI as the Teensy core has it, as far as the firmware uses it.
class usb_midi_class {
public:
  enum { Clock = 0xF8, Start = 0xFA, Continue = 0xFB, Stop = 0xFC };
  void begin() {}
  void setHandleSysEx(void (*handler)(const uint8_t *data, uint16_t length,
                                      bool complete));
  bool read();
  void sendNoteOff(uint8_t note, uint8_t velocity, uint8_t channel);
  void sendNoteOn(uint8_t note, uint8_t velocity, uint8_t channel);
  void sendControlChange(uint8_t control, uint8_t value, uint8_t channel);
  void sendProgramChange(uint8_t program, uint8_t channel);
  void sendRealTime(uint8_t type);
  void sendSysEx(uint32_t length, const uint8_t *data, bool hasTerm = false);
  void send_now() {}
};
extern usb_midi_class usbMIDI;
