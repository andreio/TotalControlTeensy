#pragma once

// The AmpliFIRE's editor protocol from the host's side (amplifire-nam,
// docs/protocol.md; tools/afctl.py is its reference): what a host must do,
// as a state machine that loop() drives with tick() and that never waits.
// Total Control is the only host on its USB cable to the pedal.
//
// - At attach: B4 ping, B5 versions (the PIC answers both itself), HELLO.
//   Atomic's own DSP firmware (major version 3 and up) and another protocol
//   version are recognised and nothing more is sent to them. A pedal of
//   another schema is connected, but schemaMatches() is false and requests
//   by parameter index are refused: its indices are another schema's.
// - Then requests from a queue, one at a time: a frame with its sequence
//   number and CRC, the reply that matches it (everything else is skipped),
//   the same frame again after 150 ms of silence (3 s for the slow
//   requests), up to 3 times; then the link is down, the queue is cancelled
//   and it connects again.
// - POLL while nothing else is to do (four times a second, or as often as
//   setPollInterval says): the pedal's events and its current preset.
//
// Free of Arduino: the USB side is a Transport, the time comes with tick().
// Built only with AMPLIFIRE_LINK (platformio.ini); test/amplifire runs it on
// the computer against a scripted pedal.

#include "amplifire_params.h"
#include <stddef.h>
#include <stdint.h>

namespace amp {

const size_t REPORT_SIZE = 64;                 // HID reports, both ways
const uint8_t MAX_ARGS = afp::kMaxPayload - 3; // 59: seq, op, crc
const uint8_t MAX_DATA = afp::kMaxPayload - 4; // 58: seq, op, status, crc
const uint8_t HELLO_SIZE = 30;                 // HELLO's reply data
const uint8_t VERSION_SIZE = 8; // B5's: B5 s1 s2 s3 d1 d2 d3 model
const uint8_t PIC_ACK = 0xc0;
const uint8_t PIC_NACK = 0xc1;
const uint8_t PIC_PING = 0xb4;
const uint8_t PIC_VERSION = 0xb5;
const uint8_t STOCK_MAJOR = 3; // Atomic's DSP firmware reports 3 and up

// The USB side as the client sees it: the pedal's HID interface.
class Transport {
public:
  virtual bool attached() = 0;
  // One more at every attach, so that a quick unplug and plug is seen.
  virtual uint32_t attachCount() = 0;
  // A 64-byte output report. False: not now (the last one is still going
  // out, or nothing is attached); the client tries again at its next tick.
  virtual bool send(const uint8_t *report) = 0;
  // The next input report that came, if any: 64 bytes.
  virtual bool receive(uint8_t *report) = 0;
};

enum LinkState : uint8_t {
  LINK_NONE,       // nothing on the USB host port
  LINK_CONNECTING, // attached: ping, versions, HELLO
  LINK_SILENT,     // the PIC answers, DSP 1 doesn't (yet): asks again
  LINK_STOCK,      // Atomic's DSP firmware: nothing is sent
  LINK_PROTOCOL,   // our firmware, another protocol version: nothing is sent
  LINK_READY,
};

// A reply's result: 0-15 is the pedal's status (afp::Status), these are the
// client's own.
enum Result : uint8_t {
  RES_NO_PEDAL = 0x10,    // nothing attached, or not connected yet
  RES_TIMEOUT = 0x11,     // no reply after all the tries: the link is down
  RES_BUSY = 0x12,        // the queue is full
  RES_NOT_OURS = 0x13,    // Atomic's firmware or another protocol version
  RES_BAD_REQUEST = 0x14, // malformed; or by index while the schema differs
  RES_CANCELLED = 0x15,   // queued, then the pedal or the link went away
};

struct Reply {
  uint8_t op;
  uint8_t result; // afp::Status or Result
  uint8_t len;    // bytes of data (only with result 0)
  uint8_t data[MAX_DATA];
};

typedef void (*Done)(void *ctx, const Reply &reply);

// What HELLO says (docs/protocol.md, HELLO).
struct Info {
  uint8_t protocol;
  uint8_t firmware[3];
  uint16_t schemaVersion;
  uint32_t schemaHash;
  uint16_t params, presetParams;
  uint8_t blocks, presets, nameLen;
  uint16_t recordWords;
  uint8_t meters, events, storeLayout, recordFormat, bigFormat;
  uint8_t cabs;
  uint16_t cabWords;
  uint8_t nams;
  uint16_t namWords;
};

// An event from POLL: kind (afp::Event), index, value.
typedef void (*EventHandler)(void *ctx, uint8_t kind, uint16_t index,
                             int16_t value);
typedef void (*StateHandler)(void *ctx, LinkState state);

// The times, in milliseconds (docs/protocol.md section 4).
struct Timing {
  uint16_t reply = 150;  // a request's reply, each try
  uint16_t slow = 3000;  // LOAD, STORE, BLOB_COMMIT, BIG_COMMIT, BIG_ERASE
  uint8_t retries = 3;   // tries after the first
  uint16_t pic = 300;    // the PIC's own answer to B4, B5
  uint16_t settle = 100; // after the attach, before the first ping
  uint16_t again = 1000; // between two connection attempts
  uint16_t poll = 250;   // POLL while nothing else is to do
};

uint8_t crc8(const uint8_t *data, size_t length);
// The request frame (BE len seq op args crc) at the start of a report; the
// rest of the report is zeros. Returns the frame's length.
size_t buildRequest(uint8_t *report, uint8_t seq, uint8_t op,
                    const uint8_t *args, uint8_t argsLength);
// The requests whose reply comes when work inside the pedal is done.
bool isSlowOp(uint8_t op);
// The requests that go by parameter index.
bool isIndexOp(uint8_t op);

class Client {
public:
  static const uint8_t QUEUE_SIZE = 12;

  explicit Client(Transport &transport, const Timing &timing = Timing());

  // Call from loop(), as often as it comes.
  void tick(uint32_t now);

  // Queues a request. Returns 0, and `done` is called later with the reply
  // (also with RES_TIMEOUT or RES_CANCELLED); or a Result, and nothing is
  // queued. Requests by parameter index are refused (RES_BAD_REQUEST) while
  // the pedal's schema is another one.
  uint8_t submit(uint8_t op, const uint8_t *args, uint8_t argsLength,
                 Done done, void *ctx);
  // Ping, versions and HELLO again; what is queued is cancelled.
  void reconnect();

  LinkState state() const { return state_; }
  bool ready() const { return state_ == LINK_READY; }
  bool schemaMatches() const { return schemaMatches_; }
  // The PIC's answer to B5 (B5 s1 s2 s3 d1 d2 d3 model), valid once
  // hasVersions().
  bool hasVersions() const { return hasVersions_; }
  const uint8_t *versions() const { return versions_; }
  bool hasInfo() const { return hasInfo_; }
  const Info &info() const { return info_; }
  // From the last POLL reply.
  uint16_t pollFlags() const { return pollFlags_; }
  int16_t preset() const { return preset_; } // -1 unknown
  uint16_t counter() const { return counter_; }
  uint8_t queued() const { return count_; }

  void setEventHandler(EventHandler handler, void *ctx);
  void setStateHandler(StateHandler handler, void *ctx);
  void setPollInterval(uint16_t ms) { timing_.poll = ms; }

  // For tests and the debug output.
  uint32_t requestsSent() const { return requests_; }
  uint32_t repeats() const { return repeats_; }
  uint32_t skipped() const { return skipped_; }

private:
  struct Entry {
    uint8_t op, length;
    uint8_t args[MAX_ARGS];
    Done done; // nullptr: the client's own (HELLO, POLL)
    void *ctx;
  };
  enum Step : uint8_t { STEP_PING, STEP_VERSIONS, STEP_HELLO, STEP_REQUESTS };
  enum Kind : uint8_t { KIND_PIC, KIND_REQUEST };

  void setState(LinkState state);
  void detach();
  void startConnecting(uint32_t at);
  void cancelAll(uint8_t result);
  void finish(const Entry &entry, uint8_t result, const uint8_t *data,
              uint8_t length);
  void startPic(uint8_t cmd);
  void startRequest(const Entry &entry, uint8_t seq);
  void startNext(uint32_t now);
  void onReport(const uint8_t *report, uint32_t now);
  void onPicAnswer(const uint8_t *report, uint32_t now);
  void onReply(uint8_t status, const uint8_t *data, uint8_t length,
               uint32_t now);
  void onTimeout(uint32_t now);
  void onHello(uint8_t status, const uint8_t *data, uint8_t length,
               uint32_t now);
  void readPoll(const uint8_t *data, uint8_t length);
  void readHello(const uint8_t *data);
  bool popFront(Entry &entry);

  Transport &transport_;
  Timing timing_;
  LinkState state_ = LINK_NONE;
  Step step_ = STEP_PING;
  uint32_t attachSeen_ = 0;
  uint32_t nextTry_ = 0; // when the next connection step may start
  bool reconnectPending_ = false;
  bool cancelling_ = false; // a request sent from a cancel is refused

  // The exchange in progress: one at a time.
  bool busy_ = false;
  Kind kind_ = KIND_PIC;
  bool sent_ = false;
  uint8_t triesLeft_ = 0;
  uint16_t wait_ = 0;
  uint32_t deadline_ = 0;
  uint8_t report_[REPORT_SIZE] = {};
  uint8_t seq_ = 0;     // the last sequence number given
  uint8_t sentSeq_ = 0; // of the exchange in progress
  Entry current_ = {};

  // The queue: a ring in arrival order.
  Entry queue_[QUEUE_SIZE];
  uint8_t head_ = 0, count_ = 0;
  uint32_t lastPoll_ = 0;

  bool hasVersions_ = false;
  uint8_t versions_[VERSION_SIZE] = {};
  bool hasInfo_ = false;
  Info info_ = {};
  bool schemaMatches_ = false;
  uint16_t pollFlags_ = 0;
  int16_t preset_ = -1;
  uint16_t counter_ = 0;

  EventHandler eventHandler_ = nullptr;
  void *eventCtx_ = nullptr;
  StateHandler stateHandler_ = nullptr;
  void *stateCtx_ = nullptr;

  uint32_t requests_ = 0, repeats_ = 0, skipped_ = 0;
};

} // namespace amp
