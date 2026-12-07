// The AmpliFIRE link's protocol client: see amplifire_client.h.
#ifdef AMPLIFIRE_LINK

#include "amplifire_client.h"
#include <string.h>

namespace amp {

uint8_t crc8(const uint8_t *data, size_t length) {
  return afp::crc8(data, length, afp::kCrcInit);
}

size_t buildRequest(uint8_t *report, uint8_t seq, uint8_t op,
                    const uint8_t *args, uint8_t argsLength) {
  memset(report, 0, REPORT_SIZE);
  report[0] = afp::kCmdRequest;
  report[1] = 3 + argsLength;
  report[2] = seq;
  report[3] = op;
  if (argsLength) {
    memcpy(report + 4, args, argsLength);
  }
  report[4 + argsLength] = crc8(report, 4 + argsLength);
  return 5 + argsLength;
}

bool isSlowOp(uint8_t op) {
  return op == afp::OP_LOAD || op == afp::OP_STORE ||
         op == afp::OP_BLOB_COMMIT || op == afp::OP_BIG_COMMIT ||
         op == afp::OP_BIG_ERASE;
}

bool isIndexOp(uint8_t op) {
  return op == afp::OP_GET || op == afp::OP_SET || op == afp::OP_GETN ||
         op == afp::OP_SETN;
}

static bool reached(uint32_t now, uint32_t when) {
  return (int32_t)(now - when) >= 0;
}

static uint16_t word(const uint8_t *p) { return p[0] | p[1] << 8; }

Client::Client(Transport &transport, const Timing &timing)
    : transport_(transport), timing_(timing) {}

void Client::setEventHandler(EventHandler handler, void *ctx) {
  eventHandler_ = handler;
  eventCtx_ = ctx;
}

void Client::setStateHandler(StateHandler handler, void *ctx) {
  stateHandler_ = handler;
  stateCtx_ = ctx;
}

void Client::setState(LinkState state) {
  if (state == state_) {
    return;
  }
  state_ = state;
  if (stateHandler_) {
    stateHandler_(stateCtx_, state);
  }
}

uint8_t Client::submit(uint8_t op, const uint8_t *args, uint8_t argsLength,
                       Done done, void *ctx) {
  if (op == 0 || argsLength > MAX_ARGS || (argsLength && !args)) {
    return RES_BAD_REQUEST;
  }
  if (cancelling_) {
    return RES_CANCELLED;
  }
  if (state_ == LINK_STOCK || state_ == LINK_PROTOCOL) {
    return RES_NOT_OURS;
  }
  if (state_ != LINK_READY) {
    return RES_NO_PEDAL;
  }
  // By index only with the schema the indices are of.
  if (isIndexOp(op) && !schemaMatches_) {
    return RES_BAD_REQUEST;
  }
  if (count_ >= QUEUE_SIZE) {
    return RES_BUSY;
  }
  Entry &entry = queue_[(head_ + count_) % QUEUE_SIZE];
  entry.op = op;
  entry.length = argsLength;
  if (argsLength) {
    memcpy(entry.args, args, argsLength);
  }
  entry.done = done;
  entry.ctx = ctx;
  count_++;
  return 0;
}

bool Client::popFront(Entry &entry) {
  if (!count_) {
    return false;
  }
  entry = queue_[head_];
  head_ = (head_ + 1) % QUEUE_SIZE;
  count_--;
  return true;
}

// The request's end, whatever it was: whoever sent it hears of it.
void Client::finish(const Entry &entry, uint8_t result, const uint8_t *data,
                    uint8_t length) {
  if (!entry.done) {
    return;
  }
  Reply reply;
  reply.op = entry.op;
  reply.result = result;
  reply.len = data ? length : 0;
  if (reply.len) {
    memcpy(reply.data, data, reply.len);
  }
  entry.done(entry.ctx, reply);
}

void Client::cancelAll(uint8_t result) {
  const bool was = cancelling_;
  cancelling_ = true;
  Entry entry;
  while (popFront(entry)) {
    finish(entry, result, nullptr, 0);
  }
  cancelling_ = was;
}

void Client::startConnecting(uint32_t at) {
  busy_ = false;
  step_ = STEP_PING;
  nextTry_ = at;
  hasVersions_ = false;
  hasInfo_ = false;
  schemaMatches_ = false;
  pollFlags_ = 0;
  preset_ = -1;
  setState(LINK_CONNECTING);
}

// The pedal went away: whatever was going on ends.
void Client::detach() {
  if (busy_ && kind_ == KIND_REQUEST && state_ == LINK_READY) {
    busy_ = false;
    finish(current_, RES_CANCELLED, nullptr, 0);
  }
  busy_ = false;
  reconnectPending_ = false;
  cancelAll(RES_CANCELLED);
  hasVersions_ = false;
  hasInfo_ = false;
  schemaMatches_ = false;
  pollFlags_ = 0;
  preset_ = -1;
  setState(LINK_NONE);
}

void Client::reconnect() {
  if (state_ == LINK_NONE) {
    return;
  }
  cancelAll(RES_CANCELLED);
  // What is on its way finishes first: nothing else may go to the pedal
  // before its reply or its time-out.
  reconnectPending_ = true;
}

void Client::startPic(uint8_t cmd) {
  memset(report_, 0, sizeof(report_));
  report_[0] = cmd;
  report_[1] = 0;
  kind_ = KIND_PIC;
  current_.op = cmd;
  current_.done = nullptr;
  wait_ = timing_.pic;
  triesLeft_ = 0; // the connection steps try again themselves
  busy_ = true;
  sent_ = false;
}

void Client::startRequest(const Entry &entry, uint8_t seq) {
  buildRequest(report_, seq, entry.op, entry.args, entry.length);
  kind_ = KIND_REQUEST;
  current_ = entry;
  sentSeq_ = seq;
  wait_ = isSlowOp(entry.op) ? timing_.slow : timing_.reply;
  triesLeft_ = timing_.retries;
  busy_ = true;
  sent_ = false;
  requests_++;
}

void Client::startNext(uint32_t now) {
  if (reconnectPending_) {
    reconnectPending_ = false;
    cancelAll(RES_CANCELLED);
    startConnecting(now);
  }
  switch (state_) {
  case LINK_CONNECTING:
  case LINK_SILENT:
    if (!reached(now, nextTry_)) {
      return;
    }
    if (step_ == STEP_PING) {
      startPic(PIC_PING);
    } else if (step_ == STEP_VERSIONS) {
      startPic(PIC_VERSION);
    } else {
      // seq 0: always run, and it starts a session.
      Entry hello = {};
      hello.op = afp::OP_HELLO;
      startRequest(hello, 0);
    }
    return;
  case LINK_READY: {
    Entry entry;
    if (popFront(entry)) {
      seq_ = seq_ % 255 + 1; // 1-255: 0 is never taken for a repeat
      startRequest(entry, seq_);
      return;
    }
    if (now - lastPoll_ >= timing_.poll) {
      Entry poll = {};
      poll.op = afp::OP_POLL;
      lastPoll_ = now;
      seq_ = seq_ % 255 + 1;
      startRequest(poll, seq_);
    }
    return;
  }
  default:
    return;
  }
}

void Client::tick(uint32_t now) {
  const bool attached = transport_.attached();
  const uint32_t attaches = transport_.attachCount();
  if (!attached || attaches != attachSeen_) {
    if (state_ != LINK_NONE) {
      detach();
    }
    if (!attached) {
      uint8_t stale[REPORT_SIZE];
      while (transport_.receive(stale)) {
      }
      return;
    }
    attachSeen_ = attaches;
    startConnecting(now + timing_.settle);
  }

  uint8_t report[REPORT_SIZE];
  while (transport_.receive(report)) {
    onReport(report, now);
  }

  if (busy_ && sent_ && reached(now, deadline_)) {
    if (triesLeft_) {
      // The same frame, the same sequence number: the DSP answers a repeat
      // with the reply it gave and doesn't run it twice.
      triesLeft_--;
      repeats_++;
      sent_ = false;
    } else {
      onTimeout(now);
    }
  }
  if (!busy_) {
    startNext(now);
  }
  if (busy_ && !sent_ && transport_.send(report_)) {
    sent_ = true;
    deadline_ = now + wait_;
  }
}

void Client::onReport(const uint8_t *report, uint32_t now) {
  if (!busy_) {
    skipped_++;
    return;
  }
  if (kind_ == KIND_PIC) {
    if ((report[0] == PIC_ACK || report[0] == PIC_NACK) && report[1] >= 1 &&
        report[2] == current_.op) {
      onPicAnswer(report, now);
    } else {
      skipped_++;
    }
    return;
  }
  // CE len seq op status data crc: ours, whole, and the reply to this.
  const uint8_t length = report[1];
  if (report[0] != afp::kCmdReply || length < 4 ||
      length > afp::kMaxPayload ||
      crc8(report, 1 + length) != report[1 + length] ||
      report[2] != sentSeq_ || report[3] != current_.op) {
    skipped_++;
    return;
  }
  onReply(report[4], report + 5, length - 4, now);
}

void Client::onPicAnswer(const uint8_t *report, uint32_t now) {
  busy_ = false;
  const bool yes = report[0] == PIC_ACK;
  if (current_.op == PIC_PING) {
    if (yes) {
      step_ = STEP_VERSIONS;
      nextTry_ = now;
    } else {
      // DSP 1 hasn't sent the PIC its version: not running, or starting.
      setState(LINK_SILENT);
      step_ = STEP_PING;
      nextTry_ = now + timing_.again;
    }
    return;
  }
  if (!yes || report[1] < VERSION_SIZE) {
    setState(LINK_SILENT);
    step_ = STEP_PING;
    nextTry_ = now + timing_.again;
    return;
  }
  memcpy(versions_, report + 2, VERSION_SIZE);
  hasVersions_ = true;
  if (versions_[4] >= STOCK_MAJOR) {
    // Atomic's firmware would take our frames for commands of its own.
    setState(LINK_STOCK);
    return;
  }
  step_ = STEP_HELLO;
  nextTry_ = now;
}

void Client::readHello(const uint8_t *d) {
  info_.protocol = d[0];
  info_.firmware[0] = d[1];
  info_.firmware[1] = d[2];
  info_.firmware[2] = d[3];
  info_.schemaVersion = word(d + 4);
  info_.schemaHash = (uint32_t)word(d + 6) | (uint32_t)word(d + 8) << 16;
  info_.params = word(d + 10);
  info_.presetParams = word(d + 12);
  info_.blocks = d[14];
  info_.presets = d[15];
  info_.nameLen = d[16];
  info_.recordWords = word(d + 17);
  info_.meters = d[19];
  info_.events = d[20];
  info_.storeLayout = d[21];
  info_.recordFormat = d[22];
  info_.bigFormat = d[23];
  info_.cabs = d[24];
  info_.cabWords = word(d + 25);
  info_.nams = d[27];
  info_.namWords = word(d + 28);
  hasInfo_ = true;
  schemaMatches_ = info_.schemaHash == afp::kSchemaHash;
}

void Client::onHello(uint8_t status, const uint8_t *data, uint8_t length,
                     uint32_t now) {
  if (status != afp::ST_OK || length < HELLO_SIZE) {
    // A DSP firmware that answers our frames but not HELLO.
    setState(LINK_PROTOCOL);
    return;
  }
  readHello(data);
  if (info_.protocol != afp::kProtocolVersion) {
    setState(LINK_PROTOCOL);
    return;
  }
  step_ = STEP_REQUESTS;
  lastPoll_ = now - timing_.poll; // the first POLL right away
  setState(LINK_READY);
}

// flags: 2, preset: 1, counter: 2, n: 1, n events of 4 bytes.
void Client::readPoll(const uint8_t *data, uint8_t length) {
  if (length < 6) {
    return;
  }
  pollFlags_ = word(data);
  preset_ = data[2];
  counter_ = word(data + 3);
  const uint8_t events = data[5];
  for (uint8_t i = 0; i < events && 6 + 4 * i + 4 <= length; i++) {
    const uint8_t *event = data + 6 + 4 * i;
    const uint16_t first = word(event);
    const int16_t value = (int16_t)word(event + 2);
    const uint8_t kind = first >> 12;
    if (kind == afp::EV_PRESET) {
      preset_ = value;
    }
    if (eventHandler_) {
      eventHandler_(eventCtx_, kind, first & 0xfff, value);
    }
  }
}

void Client::onReply(uint8_t status, const uint8_t *data, uint8_t length,
                     uint32_t now) {
  busy_ = false;
  if (state_ != LINK_READY) {
    onHello(status, data, length, now); // the only request while connecting
    return;
  }
  const Entry entry = current_;
  bool otherProtocol = false;
  if (status == afp::ST_OK) {
    // Whoever asked, the client learns from it.
    if (entry.op == afp::OP_POLL) {
      readPoll(data, length);
    } else if (entry.op == afp::OP_HELLO && length >= HELLO_SIZE) {
      readHello(data);
      otherProtocol = info_.protocol != afp::kProtocolVersion;
    } else if (entry.op == afp::OP_LOAD && entry.length >= 1 &&
               entry.args[0] < afp::kPresetCount) {
      preset_ = entry.args[0];
    }
  }
  finish(entry, status, status == afp::ST_OK ? data : nullptr, length);
  if (otherProtocol) {
    cancelAll(RES_NOT_OURS);
    setState(LINK_PROTOCOL);
  }
}

void Client::onTimeout(uint32_t now) {
  busy_ = false;
  if (state_ != LINK_READY) {
    // A connection step: the PIC or the DSP didn't answer. Again, later.
    step_ = STEP_PING;
    nextTry_ = now + timing_.again;
    return;
  }
  // No reply after all the tries: the link is down.
  finish(current_, RES_TIMEOUT, nullptr, 0);
  cancelAll(RES_CANCELLED);
  startConnecting(now + timing_.settle);
}

} // namespace amp

#endif // AMPLIFIRE_LINK
