// The NAMplifire's actions on the link: see nam_link.h.
#include "nam_link.h"

#ifdef AMPLIFIRE_LINK

#include "amplifire_link.h"
#include "nextion_main.h"
#include "ui.h"

// The poll while the NAMplifire view shows, and otherwise: as the
// NAMplifire pages have it (amplifire_pages.cpp).
const uint16_t POLL_OFTEN_MS = 100;
const uint16_t POLL_QUIET_MS = 250;

static bool linkReady() { return amplifireSchemaMatches(); }

static int16_t linkPreset() { return amplifirePreset(); }

static void onDone(void *ctx, const amp::Reply &reply) {
  namOnReply((uint32_t)(uintptr_t)ctx, reply.result, reply.data,
             reply.result == 0 ? reply.len : 0);
}

static bool linkRequest(uint8_t op, const uint8_t *args, uint8_t length,
                        uint32_t tag) {
  return amplifireRequest(op, args, length, onDone, (void *)(uintptr_t)tag);
}

// The NAMplifire pages set the poll of their own while they show.
static void linkFollow(bool often) {
  if (often) {
    amplifireClient().setPollInterval(POLL_OFTEN_MS);
  } else if (nextionPage != AMP_PAGE && nextionPage != AMP_PARAM_PAGE &&
             nextionPage != AMP_LIST_PAGE) {
    amplifireClient().setPollInterval(POLL_QUIET_MS);
  }
}

// The pages listen to the link (amplifireListen): they hear of it there.
static void linkChanged(uint8_t kind, uint16_t index, int16_t value) {
  amplifireOwnChange(kind, index, value);
}

static const NamLink AMPLIFIRE = {linkReady, linkPreset, linkRequest,
                                  linkFollow, linkChanged};
static const NamLink *current = &AMPLIFIRE;

#else

static const NamLink *current = nullptr;

#endif // AMPLIFIRE_LINK

const NamLink *namLink() { return current; }

void namSetLink(const NamLink *link) { current = link; }
