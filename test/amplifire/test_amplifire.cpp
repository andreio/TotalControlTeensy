// The AmpliFIRE link's protocol client, on this computer:
// src/amplifire_client.cpp as it is built for the pedal, against a scripted
// AmpliFIRE (its PIC and DSP 1 as docs/protocol.md describes them) that
// loses, repeats and damages frames when told to. Run by
// test/amplifire/run.sh.

#include "amplifire_client.h"

#include <array>
#include <deque>
#include <map>
#include <stdio.h>
#include <string.h>
#include <vector>

using Bytes = std::vector<uint8_t>;

static int failures = 0;
static int checks = 0;
#define CHECK(cond)                                                            \
  do {                                                                         \
    checks++;                                                                  \
    if (!(cond)) {                                                             \
      failures++;                                                              \
      printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);               \
    }                                                                          \
  } while (0)

static uint16_t word(const uint8_t *p) { return p[0] | p[1] << 8; }

// ------------------------------------------------------------ the pedal
struct FakePedal : amp::Transport {
  uint32_t now = 0;
  bool plugged = false;
  uint32_t plugs = 0;

  // the PIC
  bool dspAlive = true;      // DSP 1 has sent the PIC its version
  uint8_t dspVersion[3] = {0, 1, 0};
  // DSP 1
  uint8_t protocol = afp::kProtocolVersion;
  uint32_t schemaHash = afp::kSchemaHash;
  std::vector<int16_t> values = std::vector<int16_t>(afp::kParamCount, 0);
  uint8_t preset = 0;
  uint16_t counter = 0;
  std::deque<std::array<uint8_t, 4>> events;
  bool haveLast = false;
  uint8_t lastSeq = 0, lastCrc = 0;
  Bytes lastReply;

  // faults
  int dropRequests = 0; // the next frames are lost on the way to the DSP
  int dropReplies = 0;  // the next replies are lost on the way back
  int duplicateReplies = 0;
  bool deaf = false;    // the DSP answers nothing (the link is down)
  int refuseSends = 0;  // send() says "not now" this many times
  uint32_t latency = 3; // ms from a request to its reply

  // what the host did
  int frames = 0, pics = 0, violations = 0, runs = 0;
  std::map<uint8_t, int> ranOp;
  bool outstanding = false; // a request without its reply yet
  uint32_t sentAt = 0;
  Bytes lastFrame;

  std::deque<std::pair<uint32_t, Bytes>> toHost;

  bool attached() override { return plugged; }
  uint32_t attachCount() override { return plugs; }

  void plug() {
    plugged = true;
    plugs++;
    toHost.clear();
    outstanding = false;
  }
  void unplug() {
    plugged = false;
    toHost.clear();
  }

  void deliver(const Bytes &reply, uint32_t delay) {
    Bytes report(reply);
    report.resize(amp::REPORT_SIZE, 0);
    toHost.push_back({now + delay, report});
  }

  bool receive(uint8_t *report) override {
    if (toHost.empty() || toHost.front().first > now) {
      return false;
    }
    memcpy(report, toHost.front().second.data(), amp::REPORT_SIZE);
    toHost.pop_front();
    outstanding = false;
    return true;
  }

  bool send(const uint8_t *report) override {
    if (!plugged) {
      return false;
    }
    if (refuseSends > 0) {
      refuseSends--;
      return false;
    }
    Bytes frame(report, report + amp::REPORT_SIZE);
    // One request at a time: nothing new before the reply or 150 ms of
    // silence; a repeat only after 150 ms.
    if (outstanding && now - sentAt < 150) {
      violations++;
      printf("  pacing: %02x sent %u ms after %02x\n", report[0],
             now - sentAt, lastFrame[0]);
    }
    outstanding = true;
    sentAt = now;
    lastFrame = frame;
    if (report[0] >= 0xb1 && report[0] <= 0xb3) {
      violations++; // the firmware update: never
      return true;
    }
    if (report[0] == amp::PIC_PING) {
      pics++;
      deliver({(uint8_t)(dspAlive ? 0xc0 : 0xc1), 1, 0xb4}, 1);
      return true;
    }
    if (report[0] == amp::PIC_VERSION) {
      pics++;
      if (dspAlive) {
        deliver({0xc0, 8, 0xb5, 3, 4, 1, dspVersion[0], dspVersion[1],
                 dspVersion[2], 1},
                1);
      } else {
        deliver({0xc1, 1, 0xb5}, 1);
      }
      return true;
    }
    if (report[0] != afp::kCmdRequest) {
      violations++;
      return true;
    }
    frames++;
    const uint8_t len = report[1];
    if (len < 3 || len > afp::kMaxPayload ||
        amp::crc8(report, 1 + len) != report[1 + len]) {
      violations++; // the client built a bad frame
      return true;
    }
    if (dropRequests > 0) {
      dropRequests--;
      return true;
    }
    if (deaf) {
      return true;
    }
    const uint8_t seq = report[2], crc = report[1 + len];
    Bytes reply;
    if (seq && haveLast && seq == lastSeq && crc == lastCrc) {
      reply = lastReply; // a repeat: the same reply, not run again
    } else {
      reply = run(seq, report[3], report + 4, len - 3);
      lastSeq = seq;
      lastCrc = crc;
      haveLast = report[3] != afp::OP_HELLO;
      lastReply = reply;
    }
    if (dropReplies > 0) {
      dropReplies--;
      return true;
    }
    deliver(reply, latency);
    if (duplicateReplies > 0) {
      duplicateReplies--;
      deliver(reply, latency + 1);
    }
    return true;
  }

  static Bytes frameReply(uint8_t seq, uint8_t op, uint8_t status,
                          const Bytes &data) {
    Bytes r = {afp::kCmdReply, (uint8_t)(4 + data.size()), seq, op, status};
    r.insert(r.end(), data.begin(), data.end());
    r.push_back(amp::crc8(r.data(), r.size()));
    return r;
  }

  Bytes run(uint8_t seq, uint8_t op, const uint8_t *a, uint8_t n) {
    runs++;
    ranOp[op]++;
    Bytes d;
    auto put16 = [&](uint16_t v) {
      d.push_back(v);
      d.push_back(v >> 8);
    };
    auto put32 = [&](uint32_t v) {
      put16(v);
      put16(v >> 16);
    };
    switch (op) {
    case afp::OP_HELLO:
      events.clear();
      d = {protocol, 0, 1, 0};
      put16(afp::kSchemaVersion);
      put32(schemaHash);
      put16(afp::kParamCount);
      put16(afp::kPresetParamCount);
      d.push_back(afp::kBlockCount);
      d.push_back(afp::kPresetCount);
      d.push_back(afp::kNameLen);
      put16(afp::kRecordWords);
      d.push_back(afp::kMeterCount);
      d.push_back(16);
      d.push_back(1);
      d.push_back(1);
      d.push_back(1);
      d.push_back(afp::kCabCount);
      put16(afp::kCabWords);
      d.push_back(afp::kNamCount);
      put16(afp::kNamWords);
      return frameReply(seq, op, 0, d);
    case afp::OP_POLL: {
      put16(0);
      d.push_back(preset);
      put16(counter);
      uint8_t k = events.size() > 12 ? 12 : events.size();
      d.push_back(k);
      for (uint8_t i = 0; i < k; i++) {
        d.insert(d.end(), events.front().begin(), events.front().end());
        events.pop_front();
      }
      return frameReply(seq, op, 0, d);
    }
    case afp::OP_GET: {
      if (n != 2) {
        return frameReply(seq, op, afp::ST_BAD_LEN, {});
      }
      uint16_t i = word(a);
      if (i >= afp::kParamCount) {
        return frameReply(seq, op, afp::ST_BAD_ARG, {});
      }
      put16(values[i]);
      return frameReply(seq, op, 0, d);
    }
    case afp::OP_SET: {
      if (n != 4) {
        return frameReply(seq, op, afp::ST_BAD_LEN, {});
      }
      uint16_t i = word(a);
      if (i >= afp::kParamCount) {
        return frameReply(seq, op, afp::ST_BAD_ARG, {});
      }
      int16_t v = (int16_t)word(a + 2);
      const afp::Param &p = afp::kParams[i];
      values[i] = v < p.min ? p.min : v > p.max ? p.max : v;
      put16(values[i]);
      return frameReply(seq, op, 0, d);
    }
    case afp::OP_GETN: {
      uint16_t i = word(a);
      uint8_t k = a[2];
      if (n != 3 || k < 1 || k > 29 || i + k > afp::kParamCount) {
        return frameReply(seq, op, afp::ST_BAD_ARG, {});
      }
      for (uint8_t j = 0; j < k; j++) {
        put16(values[i + j]);
      }
      return frameReply(seq, op, 0, d);
    }
    case afp::OP_LOAD:
      preset = a[0];
      return frameReply(seq, op, 0, {});
    case afp::OP_METERS:
      for (int i = 0; i < afp::kMeterCount; i++) {
        put32(i);
      }
      return frameReply(seq, op, 0, d);
    }
    return frameReply(seq, op, afp::ST_BAD_OP, {});
  }
};

// ------------------------------------------------------------ the rig
struct Rig {
  FakePedal pedal;
  amp::Client client;
  uint32_t now = 1000;
  std::vector<amp::LinkState> states;

  Rig() : client(pedal) {
    client.setStateHandler(
        [](void *ctx, amp::LinkState s) { ((Rig *)ctx)->states.push_back(s); },
        this);
  }
  void run(uint32_t ms) {
    for (uint32_t i = 0; i < ms; i++) {
      pedal.now = now;
      client.tick(now);
      now++;
    }
  }
  template <typename F> bool runUntil(F done, uint32_t ms) {
    for (uint32_t i = 0; i < ms && !done(); i++) {
      run(1);
    }
    return done();
  }
  bool connect() {
    pedal.plug();
    return runUntil([&] { return client.ready(); }, 3000);
  }
};

struct Captured {
  int calls = 0;
  amp::Reply last = {};
};
static void capture(void *ctx, const amp::Reply &r) {
  Captured *c = (Captured *)ctx;
  c->calls++;
  c->last = r;
}

// ------------------------------------------------------------ the tests
static void testFrames() {
  // docs/protocol.md section 3
  const uint8_t digits[] = "123456789";
  CHECK(amp::crc8(digits, 9) == 0xfb);
  uint8_t r[64];
  CHECK(amp::buildRequest(r, 0, afp::OP_HELLO, nullptr, 0) == 5);
  CHECK(Bytes(r, r + 5) == Bytes({0xbe, 0x03, 0x00, 0x01, 0x37}));
  const uint8_t get2[] = {0x02, 0x00};
  amp::buildRequest(r, 1, afp::OP_GET, get2, 2);
  CHECK(Bytes(r, r + 7) == Bytes({0xbe, 0x05, 0x01, 0x03, 0x02, 0x00, 0x33}));
  const uint8_t set2[] = {0x02, 0x00, 0x0b, 0xff};
  amp::buildRequest(r, 2, afp::OP_SET, set2, 4);
  CHECK(Bytes(r, r + 9) ==
        Bytes({0xbe, 0x07, 0x02, 0x04, 0x02, 0x00, 0x0b, 0xff, 0x49}));
  const uint8_t reply[] = {0xce, 0x06, 0x01, 0x03, 0x00, 0x38, 0xff, 0xa1};
  CHECK(amp::crc8(reply, 7) == 0xa1);
}

// The HELLO reply exactly as docs/protocol.md shows it.
static void testDocHello() {
  struct Scripted : amp::Transport {
    std::deque<Bytes> answers;
    std::deque<Bytes> inbox;
    bool attached() override { return true; }
    uint32_t attachCount() override { return 1; }
    bool send(const uint8_t *report) override {
      if (!answers.empty()) {
        inbox.push_back(answers.front());
        answers.pop_front();
      }
      return true;
    }
    bool receive(uint8_t *report) override {
      if (inbox.empty()) {
        return false;
      }
      memset(report, 0, 64);
      memcpy(report, inbox.front().data(), inbox.front().size());
      inbox.pop_front();
      return true;
    }
  } t;
  t.answers = {{0xc0, 0x01, 0xb4},
               {0xc0, 0x08, 0xb5, 0x03, 0x04, 0x01, 0x00, 0x01, 0x00, 0x01},
               {0xce, 0x22, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00,
                0x01, 0x00, 0xdc, 0x46, 0x8f, 0x81, 0x96, 0x00, 0x53,
                0x00, 0x10, 0x80, 0x0c, 0x00, 0x04, 0x0c, 0x10, 0x01,
                0x01, 0x01, 0x40, 0x22, 0x04, 0x20, 0x00, 0x40, 0xe5}};
  amp::Client c(t);
  for (uint32_t now = 0; now < 1000 && !c.ready(); now++) {
    c.tick(now);
  }
  CHECK(c.ready());
  CHECK(c.info().firmware[1] == 1 && c.info().schemaHash == 0x818f46dc);
  CHECK(c.info().params == 150 && c.info().presetParams == 83);
  CHECK(c.info().cabWords == 1058 && c.info().namWords == 0x4000);
  CHECK(c.versions()[4] == 0 && c.versions()[7] == 1);
  CHECK(!c.schemaMatches() || afp::kSchemaHash == 0x818f46dc);
}

static void testConnect() {
  Rig rig;
  rig.run(50);
  CHECK(rig.client.state() == amp::LINK_NONE);
  CHECK(rig.connect());
  CHECK(rig.client.schemaMatches());
  CHECK(rig.client.info().schemaHash == afp::kSchemaHash);
  CHECK(rig.states.size() == 2 && rig.states[0] == amp::LINK_CONNECTING);
  CHECK(rig.pedal.pics == 2 && rig.pedal.ranOp[afp::OP_HELLO] == 1);
  // It polls by itself, 4 times a second, or as often as it is told.
  rig.run(1000);
  CHECK(rig.pedal.ranOp[afp::OP_POLL] >= 4 &&
        rig.pedal.ranOp[afp::OP_POLL] <= 5);
  rig.client.setPollInterval(50);
  int polls = rig.pedal.ranOp[afp::OP_POLL];
  rig.run(1000);
  CHECK(rig.pedal.ranOp[afp::OP_POLL] - polls >= 19);
  rig.client.setPollInterval(250);
  // An event on the pedal reaches the handler and the preset.
  int seen = 0;
  rig.client.setEventHandler(
      [](void *ctx, uint8_t kind, uint16_t index, int16_t value) {
        if (kind == afp::EV_PRESET && value == 7) {
          (*(int *)ctx)++;
        }
      },
      &seen);
  rig.pedal.events.push_back({0x00, 0x20, 7, 0}); // kind 2 preset, value 7
  rig.pedal.preset = 7;
  rig.run(300);
  CHECK(seen == 1 && rig.client.preset() == 7);
  // SET is held to the range.
  Captured got;
  const uint16_t index = afp::kParams[1].max > 100 ? 1 : 2;
  const uint8_t set[] = {(uint8_t)index, 0, 0xff, 0x7f}; // 32767
  CHECK(rig.client.submit(afp::OP_SET, set, 4, capture, &got) == 0);
  rig.run(20);
  CHECK(got.calls == 1 && got.last.result == 0 && got.last.len == 2);
  CHECK((int16_t)word(got.last.data) == afp::kParams[index].max);
  CHECK(rig.pedal.violations == 0);
}

static void testStockAndSilent() {
  {
    Rig rig;
    rig.pedal.dspVersion[0] = 6; // Atomic's 6.2.0
    rig.pedal.plug();
    rig.run(2000);
    CHECK(rig.client.state() == amp::LINK_STOCK);
    CHECK(rig.pedal.frames == 0); // not one of our frames
    const uint8_t get[] = {0, 0};
    CHECK(rig.client.submit(afp::OP_GET, get, 2, capture, nullptr) ==
          amp::RES_NOT_OURS);
  }
  {
    Rig rig;
    rig.pedal.dspAlive = false; // DSP 1 starting
    rig.pedal.plug();
    rig.run(2500);
    CHECK(rig.client.state() == amp::LINK_SILENT);
    CHECK(rig.pedal.pics >= 2 && rig.pedal.frames == 0);
    rig.pedal.dspAlive = true;
    rig.run(1500);
    CHECK(rig.client.ready());
    CHECK(rig.pedal.violations == 0);
  }
  {
    Rig rig;
    rig.pedal.protocol = 2;
    rig.pedal.plug();
    rig.run(1000);
    CHECK(rig.client.state() == amp::LINK_PROTOCOL);
  }
}

static void testSchemaMismatch() {
  Rig rig;
  rig.pedal.schemaHash = afp::kSchemaHash ^ 1;
  CHECK(rig.connect());
  CHECK(!rig.client.schemaMatches());
  Captured got;
  const uint8_t get[] = {0, 0};
  // Not edited by index: its indices are another schema's ...
  CHECK(rig.client.submit(afp::OP_GET, get, 2, capture, &got) ==
        amp::RES_BAD_REQUEST);
  // ... but what doesn't go by index does: presets, names, POLL, meters.
  CHECK(rig.client.submit(afp::OP_LOAD, get, 1, capture, &got) == 0);
  rig.run(30);
  CHECK(got.calls == 1 && got.last.result == 0);
  CHECK(rig.client.ready() &&
        rig.client.info().schemaHash == (afp::kSchemaHash ^ 1));
  CHECK(rig.pedal.ranOp[afp::OP_GET] == 0);
}

static void testLostAndRepeated() {
  Rig rig;
  CHECK(rig.connect());
  rig.run(10);
  Captured got;
  const uint8_t set[] = {0, 0, 1, 0};
  // The request is lost: the same frame again after 150 ms.
  rig.pedal.dropRequests = 1;
  int before = rig.pedal.ranOp[afp::OP_SET];
  rig.client.submit(afp::OP_SET, set, 4, capture, &got);
  rig.run(140);
  CHECK(got.calls == 0);
  rig.run(30);
  CHECK(got.calls == 1 && got.last.result == 0);
  CHECK(rig.pedal.ranOp[afp::OP_SET] == before + 1);
  CHECK(rig.client.repeats() == 1);
  // The reply is lost: the repeat is answered from the DSP's memory, the
  // request isn't run twice.
  rig.pedal.dropReplies = 1;
  rig.client.submit(afp::OP_SET, set, 4, capture, &got);
  rig.run(200);
  CHECK(got.calls == 2 && got.last.result == 0);
  CHECK(rig.pedal.ranOp[afp::OP_SET] == before + 2);
  // A reply twice, a stale one and a damaged one are skipped.
  rig.pedal.duplicateReplies = 1;
  rig.client.submit(afp::OP_SET, set, 4, capture, &got);
  rig.pedal.deliver({0xce, 0x06, 0x99, afp::OP_SET, 0, 1, 0, 0x00}, 0);
  rig.pedal.deliver({0xc0, 0x01, 0xb4}, 0);
  rig.run(20);
  CHECK(got.calls == 3);
  CHECK(rig.client.skipped() >= 3);
  // "Not now" from the OUT endpoint: sent at the next tick.
  rig.pedal.refuseSends = 3;
  rig.client.submit(afp::OP_SET, set, 4, capture, &got);
  rig.run(20);
  CHECK(got.calls == 4 && got.last.result == 0);
  CHECK(rig.pedal.violations == 0);
}

static void testTimeoutAndUnplug() {
  Rig rig;
  CHECK(rig.connect());
  rig.run(10);
  Captured a, b, c;
  const uint8_t get[] = {0, 0};
  rig.pedal.deaf = true;
  rig.client.submit(afp::OP_GET, get, 2, capture, &a);
  rig.client.submit(afp::OP_GET, get, 2, capture, &b);
  rig.run(550);
  CHECK(a.calls == 0); // 4 tries x 150 ms
  rig.run(100);
  CHECK(a.calls == 1 && a.last.result == amp::RES_TIMEOUT);
  CHECK(b.calls == 1 && b.last.result == amp::RES_CANCELLED);
  CHECK(rig.client.state() == amp::LINK_CONNECTING);
  rig.pedal.deaf = false;
  rig.run(500);
  CHECK(rig.client.ready());
  // Unplugged with a request on its way and one queued.
  rig.run(10);
  rig.pedal.latency = 50;
  rig.client.submit(afp::OP_GET, get, 2, capture, &a);
  rig.client.submit(afp::OP_GET, get, 2, capture, &c);
  rig.run(5);
  rig.pedal.unplug();
  rig.run(5);
  CHECK(a.calls == 2 && a.last.result == amp::RES_CANCELLED);
  CHECK(c.calls == 1 && c.last.result == amp::RES_CANCELLED);
  CHECK(rig.client.state() == amp::LINK_NONE);
  CHECK(rig.client.submit(afp::OP_GET, get, 2, capture, &a) ==
        amp::RES_NO_PEDAL);
  rig.pedal.latency = 3;
  CHECK(rig.connect());
  CHECK(rig.pedal.violations == 0);
}

// The whole state, 29 values a request, as the parameter pages read a block:
// each request queued from the reply to the one before; frames lost, replies
// lost and repeated on the way.
struct StateRead {
  Rig *rig;
  std::vector<int16_t> values;
  int failures = 0;
  bool done = false;
};
static void readNext(StateRead &read);
static void onValues(void *ctx, const amp::Reply &reply) {
  StateRead &read = *(StateRead *)ctx;
  if (reply.result != 0) {
    read.failures++;
    read.done = true;
    return;
  }
  for (uint8_t i = 0; i + 1 < reply.len; i += 2) {
    read.values.push_back((int16_t)word(reply.data + i));
  }
  readNext(read);
}
static void readNext(StateRead &read) {
  const uint16_t first = read.values.size();
  if (first >= afp::kParamCount) {
    read.done = true;
    return;
  }
  const uint16_t left = afp::kParamCount - first;
  const uint8_t n = left < 29 ? left : 29;
  const uint8_t args[] = {(uint8_t)first, (uint8_t)(first >> 8), n};
  CHECK(read.rig->client.submit(afp::OP_GETN, args, 3, onValues, &read) == 0);
}

static void testWholeState() {
  Rig rig;
  CHECK(rig.connect());
  rig.run(10);
  for (uint16_t i = 0; i < afp::kParamCount; i++) {
    rig.pedal.values[i] = (int16_t)(i * 7 - 300);
  }
  StateRead read;
  read.rig = &rig;
  const int before = rig.pedal.ranOp[afp::OP_GETN];
  const uint32_t start = rig.now;
  readNext(read);
  rig.pedal.dropRequests = 1;
  rig.run(40);
  rig.pedal.dropReplies = 1;
  rig.run(200);
  rig.pedal.duplicateReplies = 2;
  rig.runUntil([&] { return read.done; }, 5000);
  const int requests = (afp::kParamCount + 28) / 29;
  CHECK(read.done && read.failures == 0);
  CHECK(read.values == rig.pedal.values);
  CHECK(rig.pedal.ranOp[afp::OP_GETN] - before == requests);
  printf("  %u values in %d requests, %u ms (simulated), %u repeats\n",
         (unsigned)read.values.size(), requests, rig.now - start,
         rig.client.repeats());
  CHECK(rig.pedal.violations == 0);
}

static void testQueue() {
  Rig rig;
  CHECK(rig.connect());
  rig.run(10);
  // The queue holds 12; the 13th is refused at once and nothing is lost.
  Captured got;
  const uint8_t get[] = {0, 0};
  for (int i = 0; i < amp::Client::QUEUE_SIZE; i++) {
    CHECK(rig.client.submit(afp::OP_GET, get, 2, capture, &got) == 0);
  }
  CHECK(rig.client.submit(afp::OP_GET, get, 2, capture, &got) ==
        amp::RES_BUSY);
  rig.run(100);
  CHECK(got.calls == amp::Client::QUEUE_SIZE && got.last.result == 0);
  // Malformed: no op, too many arguments.
  uint8_t many[60] = {};
  CHECK(rig.client.submit(0, nullptr, 0, capture, &got) ==
        amp::RES_BAD_REQUEST);
  CHECK(rig.client.submit(afp::OP_SETN, many, 60, capture, &got) ==
        amp::RES_BAD_REQUEST);
  // A callback that asks again while the queue is cancelled is refused, so
  // the cancel ends.
  static amp::Client *client = &rig.client;
  static int again = 0;
  auto resubmit = [](void *, const amp::Reply &r) {
    again++;
    const uint8_t a[] = {0, 0};
    client->submit(afp::OP_GET, a, 2, nullptr, nullptr);
  };
  rig.client.submit(afp::OP_GET, get, 2, resubmit, nullptr);
  rig.client.submit(afp::OP_GET, get, 2, resubmit, nullptr);
  // Connect again on request: what is queued is cancelled, HELLO again.
  rig.client.reconnect();
  CHECK(again == 2);
  rig.run(500);
  CHECK(rig.client.ready() && rig.pedal.ranOp[afp::OP_HELLO] == 2);
  CHECK(rig.pedal.violations == 0);
}

int main() {
  struct {
    const char *name;
    void (*run)();
  } tests[] = {
      {"frames", testFrames},
      {"HELLO as in protocol.md", testDocHello},
      {"connect, poll, events, set", testConnect},
      {"stock firmware, silent DSP, other protocol", testStockAndSilent},
      {"schema mismatch", testSchemaMismatch},
      {"lost, repeated, damaged frames", testLostAndRepeated},
      {"time-out and unplug", testTimeoutAndUnplug},
      {"the whole state through a lossy link", testWholeState},
      {"the queue, reconnect", testQueue},
  };
  for (auto &t : tests) {
    int before = failures;
    t.run();
    printf("%s %s\n", failures == before ? "ok  " : "FAIL", t.name);
  }
  printf("%d checks, %d failed\n", checks, failures);
  return failures ? 1 : 0;
}
