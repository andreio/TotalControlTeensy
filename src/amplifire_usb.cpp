// The AmpliFIRE's HID interface on the USB host port: see amplifire_usb.h.
#ifdef AMPLIFIRE_LINK

#include "amplifire_usb.h"
#include <string.h>

const uint8_t DESCRIPTOR_INTERFACE = 4;
const uint8_t DESCRIPTOR_ENDPOINT = 5;
const uint8_t CLASS_HID = 3;
const uint8_t ENDPOINT_INTERRUPT = 3;
const uint32_t SET_REPORT = 0x09;
const uint32_t REPORT_OUTPUT = 0x0200; // wValue: output report, no ID

// On the Teensy 4 a buffer outside the tightly coupled RAM goes through the
// data cache, which the USB controller doesn't see.
static void cacheFlush(void *buffer, uint32_t length) {
#if defined(__IMXRT1062__)
  if ((uint32_t)buffer >= 0x20200000u) {
    arm_dcache_flush_delete(buffer, length);
  }
#endif
}

AmplifireHid::AmplifireHid(USBHost &host) {
  contribute_Pipes(pipes_, sizeof(pipes_) / sizeof(Pipe_t));
  contribute_Transfers(transfers_, sizeof(transfers_) / sizeof(Transfer_t));
  contribute_String_Buffers(strings_, sizeof(strings_) / sizeof(strbuf_t));
  driver_ready_for_device(this);
}

// Called by USBHost_t36 (in its interrupt) for every interface of every new
// device: ours is the HID interface of 04D8:003F.
bool AmplifireHid::claim(Device_t *device, int type,
                         const uint8_t *descriptors, uint32_t length) {
  if (type != 1 || device->idVendor != VENDOR ||
      device->idProduct != PRODUCT || length < 9 ||
      descriptors[1] != DESCRIPTOR_INTERFACE ||
      descriptors[5] != CLASS_HID) {
    return false;
  }
  // Its endpoints follow, after the HID descriptor, up to the next
  // interface.
  uint32_t inEndpoint = 0, inSize = 0, inInterval = 1;
  uint32_t outEndpoint = 0, outSize = 0, outInterval = 1;
  for (uint32_t at = descriptors[0]; at + 2 <= length;) {
    const uint8_t *d = descriptors + at;
    if (d[0] < 2 || at + d[0] > length || d[1] == DESCRIPTOR_INTERFACE) {
      break;
    }
    if (d[1] == DESCRIPTOR_ENDPOINT && d[0] >= 7 &&
        (d[3] & 3) == ENDPOINT_INTERRUPT && (d[2] & 0x0f)) {
      const uint32_t size = d[4] | (d[5] << 8);
      if ((d[2] & 0x80) && !inEndpoint) {
        inEndpoint = d[2] & 0x0f;
        inSize = size;
        inInterval = d[6];
      } else if (!(d[2] & 0x80) && !outEndpoint) {
        outEndpoint = d[2] & 0x0f;
        outSize = size;
        outInterval = d[6];
      }
    }
    at += d[0];
  }
  if (!inEndpoint || !inSize) {
    return false;
  }
  in_ = new_Pipe(device, 3, inEndpoint, 1, inSize, inInterval);
  if (!in_) {
    return false;
  }
  in_->callback_function = inCallback;
  out_ = nullptr;
  if (outEndpoint && outSize) {
    out_ = new_Pipe(device, 3, outEndpoint, 0, outSize, outInterval);
    if (out_) {
      out_->callback_function = outCallback;
    }
  }
  interface_ = descriptors[2];
  ringHead_ = ringTail_ = 0;
  sending_ = false;
  // Two input transfers waiting at all times: the next report is taken
  // while the last one is being copied.
  for (uint8_t i = 0; i < 2; i++) {
    queue_Data_Transfer(in_, inBuffer_[i], amp::REPORT_SIZE, this);
  }
  ready_ = true;
  attaches_ = attaches_ + 1;
  return true;
}

void AmplifireHid::inCallback(const Transfer_t *transfer) {
  if (transfer->driver) {
    ((AmplifireHid *)transfer->driver)->received(transfer);
  }
}

void AmplifireHid::outCallback(const Transfer_t *transfer) {
  if (transfer->driver) {
    ((AmplifireHid *)transfer->driver)->sending_ = false;
  }
}

// In the interrupt: the report into the ring, the transfer queued again.
void AmplifireHid::received(const Transfer_t *transfer) {
  uint8_t *buffer = (uint8_t *)transfer->buffer;
  const uint32_t missing = (transfer->qtd.token >> 16) & 0x7fff;
  const uint32_t length =
      transfer->length > missing ? transfer->length - missing : 0;
  const uint8_t next = (ringHead_ + 1) % RX_REPORTS;
  if (!in_) {
    return; // unplugged meanwhile
  }
  if (next == ringTail_) {
    dropped_ = dropped_ + 1;
  } else {
    uint8_t *slot = ring_[ringHead_];
    const uint32_t n = length < amp::REPORT_SIZE ? length : amp::REPORT_SIZE;
    memcpy(slot, buffer, n);
    memset(slot + n, 0, amp::REPORT_SIZE - n);
    ringHead_ = next;
  }
  cacheFlush(buffer, amp::REPORT_SIZE);
  queue_Data_Transfer(in_, buffer, amp::REPORT_SIZE, this);
}

// The SET_REPORT of an interface without an OUT endpoint has ended.
void AmplifireHid::control(const Transfer_t *transfer) {
  if (transfer->setup.bRequest == SET_REPORT) {
    sending_ = false;
  }
}

bool AmplifireHid::receive(uint8_t *report) {
  if (ringTail_ == ringHead_) {
    return false;
  }
  memcpy(report, ring_[ringTail_], amp::REPORT_SIZE);
  ringTail_ = (ringTail_ + 1) % RX_REPORTS;
  return true;
}

bool AmplifireHid::send(const uint8_t *report) {
  if (!ready_ || sending_) {
    return false;
  }
  bool queued = false;
  // The pipes go away in the interrupt when the pedal is unplugged.
  const bool enabled = NVIC_IS_ENABLED(IRQ_USBHS);
  NVIC_DISABLE_IRQ(IRQ_USBHS);
  if (ready_ && device) {
    memcpy(outBuffer_, report, amp::REPORT_SIZE);
    cacheFlush(outBuffer_, amp::REPORT_SIZE);
    sending_ = true;
    if (out_) {
      queued = queue_Data_Transfer(out_, outBuffer_, amp::REPORT_SIZE, this);
    } else {
      mk_setup(setup_, 0x21, SET_REPORT, REPORT_OUTPUT, interface_,
               amp::REPORT_SIZE);
      queued = queue_Control_Transfer(device, &setup_, outBuffer_, this);
    }
    if (!queued) {
      sending_ = false;
    }
  }
  if (enabled) {
    NVIC_ENABLE_IRQ(IRQ_USBHS);
  }
  return queued;
}

// USBHost_t36 frees the pipes and transfers itself.
void AmplifireHid::disconnect() {
  ready_ = false;
  in_ = nullptr;
  out_ = nullptr;
  sending_ = false;
}

#endif // AMPLIFIRE_LINK
