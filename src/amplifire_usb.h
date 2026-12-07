#pragma once

// The AmpliFIRE's front-panel PIC on Total Control's USB host port (the
// Teensy 4.0's second USB controller, the two pads underneath; USBHost_t36):
// 04D8:003F, one HID interface, 64-byte reports both ways, no report IDs.
//
// USBHost_t36's own HID drivers don't fit: RawHIDController takes only
// PJRC's devices, and the HID parser is for keyboards and joysticks. This
// driver claims the interface by its VID:PID and moves whole reports:
// - the host controller's interrupt hands each input report to a ring of
//   RX_REPORTS; receive() takes them in loop(), in order;
// - send() hands one output report to the interrupt OUT endpoint (or, if
//   the interface had none, to a SET_REPORT control transfer) and says false
//   while the one before is still going out;
// - plugged and unplugged at any time: attached() and attachCount() follow.
// Nothing here waits.

#ifdef AMPLIFIRE_LINK

#include "amplifire_client.h"
#include <USBHost_t36.h>

class AmplifireHid : public USBDriver, public amp::Transport {
public:
  static const uint16_t VENDOR = 0x04d8;
  static const uint16_t PRODUCT = 0x003f;
  static const uint8_t RX_REPORTS = 8;

  explicit AmplifireHid(USBHost &host);

  bool attached() override { return ready_; }
  uint32_t attachCount() override { return attaches_; }
  bool send(const uint8_t *report) override;
  bool receive(uint8_t *report) override;
  // Input reports thrown away because the ring was full.
  uint32_t dropped() const { return dropped_; }

protected:
  bool claim(Device_t *device, int type, const uint8_t *descriptors,
             uint32_t length) override;
  void control(const Transfer_t *transfer) override;
  void disconnect() override;

private:
  static void inCallback(const Transfer_t *transfer);
  static void outCallback(const Transfer_t *transfer);
  void received(const Transfer_t *transfer);

  Pipe_t pipes_[2] __attribute__((aligned(32)));
  Transfer_t transfers_[8] __attribute__((aligned(32)));
  strbuf_t strings_[1];

  Pipe_t *in_ = nullptr;
  Pipe_t *out_ = nullptr; // nullptr: output reports by SET_REPORT
  uint8_t interface_ = 0;
  setup_t setup_;
  uint8_t inBuffer_[2][amp::REPORT_SIZE] __attribute__((aligned(32)));
  uint8_t outBuffer_[amp::REPORT_SIZE] __attribute__((aligned(32)));

  // Filled by the interrupt, emptied by loop().
  uint8_t ring_[RX_REPORTS][amp::REPORT_SIZE];
  volatile uint8_t ringHead_ = 0, ringTail_ = 0;
  volatile bool ready_ = false;
  volatile bool sending_ = false;
  volatile uint32_t attaches_ = 0;
  volatile uint32_t dropped_ = 0;
};

#endif // AMPLIFIRE_LINK
