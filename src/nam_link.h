#pragma once

// What nam_actions.cpp needs of the link to the NAMplifire: a seam, so that
// the actions, the live state and learn run the same with the link
// (amplifire_link.h), without it (nothing is ever ready), and in the
// simulator against a stand-in (test/sim/harness/fw_shim.cpp).

#include <stdint.h>

struct NamLink {
  // Connected, and the pedal's schema is amplifire_params.h's.
  bool (*ready)();
  // The pedal's preset from the last POLL, -1 unknown.
  int16_t (*preset)();
  // A request (afp::Op and its arguments). False: not queued. Otherwise its
  // reply comes to namOnReply with the tag, also when it failed.
  bool (*request)(uint8_t op, const uint8_t *args, uint8_t length,
                  uint32_t tag);
  // While the NAMplifire view shows the pedal is polled more often.
  void (*follow)(bool often);
  // What one of our requests changed, once its reply says so: a parameter's
  // value now (afp::EV_PARAM, its index) or the preset loaded
  // (afp::EV_PRESET, index 0). The NAMplifire raises no event for what an
  // editor asks of it, so the NAMplifire's pages hear of it here, as they
  // hear of the pedal's own changes. Null: nobody else listens.
  void (*changed)(uint8_t kind, uint16_t index, int16_t value);
};

// The link in use: amplifire_link.h's with AMPLIFIRE_LINK, else none.
const NamLink *namLink();
// Another one: the simulator's stand-in. Then namOnLinkState.
void namSetLink(const NamLink *link);

// A request's reply: its tag, the result (0 ok, else afp::Status or
// amp::Result) and the reply's data.
void namOnReply(uint32_t tag, uint8_t result, const uint8_t *data,
                uint8_t length);
