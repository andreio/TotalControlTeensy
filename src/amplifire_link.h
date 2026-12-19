#pragma once

// Total Control's link to an Atomic AmpliFIRE 12 running the amplifire-nam
// firmware, on the USB host port (docs/AMPLIFIRE-LINK.md). Built in only
// with AMPLIFIRE_LINK (platformio.ini build_flags); without it nothing of
// this is compiled and the firmware is as it was.
//
// - setupAmplifire() starts the USB host; processAmplifire() runs the link,
//   at the top of loop(): it never waits.
// - The rest of the firmware asks what is there (the functions below) and
//   sends requests through the client's queue; the replies come to a
//   callback, from processAmplifire().
// - The link is there for editing the AmpliFIRE from Total Control's own
//   display. The web editor talks to the pedal over the pedal's own USB
//   (WebHID), never through Total Control: the pedal's one USB socket goes
//   either to Total Control or to the computer.

#include "amplifire_client.h"
#include <stdint.h>

void setupAmplifire();
void processAmplifire();

// What is on the USB host port.
amp::LinkState amplifireState();
const char *amplifireStateName(amp::LinkState state);
// A pedal with our firmware answered HELLO (whatever its schema).
bool amplifireConnected();
// ... and its schema is amplifire_params.h's: it can be edited by index.
bool amplifireSchemaMatches();
// The DSP firmware's version from HELLO (major, minor, patch): false while
// not connected.
bool amplifireFirmware(uint8_t version[3]);
// From the last POLL: the pedal's current preset (-1 unknown), its flags.
int16_t amplifirePreset();
uint16_t amplifireFlags();

// Requests. False: not queued (not connected, by index while the schema
// differs, or the queue is full); otherwise `done` gets the reply.
amp::Client &amplifireClient();
bool amplifireRequest(uint8_t op, const uint8_t *args, uint8_t length,
                      amp::Done done, void *ctx);
bool amplifireGet(uint16_t index, amp::Done done, void *ctx);
bool amplifireSet(uint16_t index, int16_t value, amp::Done done, void *ctx);
bool amplifireGetN(uint16_t first, uint8_t count, amp::Done done, void *ctx);
bool amplifireLoad(uint8_t preset, amp::Done done, void *ctx);
bool amplifireStore(uint8_t preset, amp::Done done, void *ctx);
bool amplifireMeters(amp::Done done, void *ctx);

// One listener (the AmpliFIRE pages): told of every change of the link's
// state and of every event POLL brings, from processAmplifire(). The
// footswitches' side (namOnLinkState, namOnEvent) is told first, always.
void amplifireListen(void (*onState)(amp::LinkState state),
                     amp::EventHandler onEvent, void *ctx);
// A change the footswitches' own request made (a SET, a LOAD: nam_link.h),
// for which the pedal raises no event: the listener hears of it as of an
// event. The footswitches' side knows it already.
void amplifireOwnChange(uint8_t kind, uint16_t index, int16_t value);
