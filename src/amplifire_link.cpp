// The AmpliFIRE link's glue on the Teensy: see amplifire_link.h.
#ifdef AMPLIFIRE_LINK

#include "amplifire_link.h"
#include "amplifire_usb.h"
#include "debug.h"
#include "nam_actions.h"
#include <Arduino.h>

static USBHost usbHost;
static AmplifireHid pedalHid(usbHost);
static amp::Client client(pedalHid);

static void (*listenerState)(amp::LinkState) = nullptr;
static amp::EventHandler listenerEvent = nullptr;
static void *listenerCtx = nullptr;

const char *amplifireStateName(amp::LinkState state) {
  switch (state) {
  case amp::LINK_NONE:
    return "no pedal";
  case amp::LINK_CONNECTING:
    return "connecting";
  case amp::LINK_SILENT:
    return "DSP silent";
  case amp::LINK_STOCK:
    return "Atomic firmware";
  case amp::LINK_PROTOCOL:
    return "other protocol";
  case amp::LINK_READY:
    return "ready";
  }
  return "?";
}

static void printState(amp::LinkState state) {
  DEBUG_PRINTF("amplifire: %s", amplifireStateName(state));
  if (state == amp::LINK_STOCK && client.hasVersions()) {
    const uint8_t *v = client.versions();
    DEBUG_PRINTF(", DSP %u.%u.%u: nothing is sent to it", v[4], v[5], v[6]);
  }
  if (client.hasInfo()) {
    const amp::Info &info = client.info();
    DEBUG_PRINTF(", firmware %u.%u.%u, protocol %u, schema %u %08lx (%s)",
                 info.firmware[0], info.firmware[1], info.firmware[2],
                 info.protocol, info.schemaVersion,
                 (unsigned long)info.schemaHash,
                 client.schemaMatches() ? "ours"
                                        : "NOT ours: not edited by index");
  }
  DEBUG_PRINTF("\n");
}

// The footswitches' side (nam_actions.h) hears of everything first, then
// the listener.
static void onState(void *, amp::LinkState state) {
  printState(state);
  namOnLinkState();
  if (listenerState) {
    listenerState(state);
  }
}

static void onEvent(void *, uint8_t kind, uint16_t index, int16_t value) {
  namOnEvent(kind, index, value);
  if (listenerEvent) {
    listenerEvent(listenerCtx, kind, index, value);
  }
}

void amplifireOwnChange(uint8_t kind, uint16_t index, int16_t value) {
  if (listenerEvent) {
    listenerEvent(listenerCtx, kind, index, value);
  }
}

void setupAmplifire() {
  client.setStateHandler(onState, nullptr);
  client.setEventHandler(onEvent, nullptr);
  usbHost.begin();
}

void processAmplifire() {
  usbHost.Task();
  client.tick(millis());
}

amp::LinkState amplifireState() { return client.state(); }

bool amplifireConnected() { return client.ready(); }

bool amplifireSchemaMatches() {
  return client.ready() && client.schemaMatches();
}

bool amplifireFirmware(uint8_t version[3]) {
  if (!client.hasInfo()) {
    return false;
  }
  memcpy(version, client.info().firmware, 3);
  return true;
}

int16_t amplifirePreset() { return client.preset(); }

uint16_t amplifireFlags() { return client.pollFlags(); }

amp::Client &amplifireClient() { return client; }

bool amplifireRequest(uint8_t op, const uint8_t *args, uint8_t length,
                      amp::Done done, void *ctx) {
  return client.submit(op, args, length, done, ctx) == 0;
}

bool amplifireGet(uint16_t index, amp::Done done, void *ctx) {
  const uint8_t args[] = {(uint8_t)index, (uint8_t)(index >> 8)};
  return amplifireRequest(afp::OP_GET, args, sizeof(args), done, ctx);
}

bool amplifireSet(uint16_t index, int16_t value, amp::Done done, void *ctx) {
  const uint8_t args[] = {(uint8_t)index, (uint8_t)(index >> 8),
                          (uint8_t)value, (uint8_t)((uint16_t)value >> 8)};
  return amplifireRequest(afp::OP_SET, args, sizeof(args), done, ctx);
}

bool amplifireGetN(uint16_t first, uint8_t count, amp::Done done,
                   void *ctx) {
  const uint8_t args[] = {(uint8_t)first, (uint8_t)(first >> 8), count};
  return amplifireRequest(afp::OP_GETN, args, sizeof(args), done, ctx);
}

bool amplifireLoad(uint8_t preset, amp::Done done, void *ctx) {
  return amplifireRequest(afp::OP_LOAD, &preset, 1, done, ctx);
}

bool amplifireStore(uint8_t preset, amp::Done done, void *ctx) {
  return amplifireRequest(afp::OP_STORE, &preset, 1, done, ctx);
}

bool amplifireMeters(amp::Done done, void *ctx) {
  return amplifireRequest(afp::OP_METERS, nullptr, 0, done, ctx);
}

void amplifireListen(void (*onStateChange)(amp::LinkState),
                     amp::EventHandler onPedalEvent, void *ctx) {
  listenerState = onStateChange;
  listenerEvent = onPedalEvent;
  listenerCtx = ctx;
}

#endif // AMPLIFIRE_LINK
