#include "nam_actions.h"
#include "amplifire_params.h"
#include <string.h>

// The contract's helpers are complete here; the rest are the core's to fill
// (docs/AMPLIFIRE-LINK.md, "Switches").

uint16_t namUnpack(const uint8_t *three) {
  return (uint16_t)((three[0] & 0x7f) | ((three[1] & 0x7f) << 7) |
                    ((three[2] & 0x03) << 14));
}

void namPack(uint8_t *three, uint16_t value) {
  three[0] = value & 0x7f;
  three[1] = (value >> 7) & 0x7f;
  three[2] = (value >> 14) & 0x03;
}

void namClearMessage(Message &m, NAM_OP op) {
  MSG_ACTION action = m.action;
  m = Message();
  m.type = NAM_TYPE;
  m.action = action;
  m.omni = op;
}

int16_t namParamIndex(uint16_t id16) {
  for (uint16_t i = 0; i < afp::kParamCount; i++) {
    if (afp::kParams[i].id16 == id16) {
      return i;
    }
  }
  return -1;
}

uint16_t namIdOf(uint16_t index) {
  return index < afp::kParamCount ? afp::kParams[index].id16 : 0;
}

static bool isOn(const char *id) {
  size_t n = strlen(id);
  return n > 3 && strcmp(id + n - 3, ".on") == 0;
}

int16_t namOnParam(uint8_t block) {
  if (block >= afp::kBlockCount) {
    return -1;
  }
  const afp::Block &b = afp::kBlocks[block];
  for (uint16_t i = b.first; i < b.first + b.count && i < afp::kParamCount;
       i++) {
    if (afp::kParams[i].block == block && isOn(afp::kParams[i].id)) {
      return i;
    }
  }
  return -1;
}

int16_t namBlockOf(uint16_t onIndex) {
  if (onIndex >= afp::kParamCount || !isOn(afp::kParams[onIndex].id)) {
    return -1;
  }
  return afp::kParams[onIndex].block;
}

static int16_t blockNamed(const char *id) {
  for (uint8_t b = 0; b < afp::kBlockCount; b++) {
    if (strcmp(afp::kBlocks[b].id, id) == 0) {
      return b;
    }
  }
  return -1;
}

void namDefaultView(View view) {
  static const char *const BLOCKS[] = {"comp",  "drive",  "mod",
                                       "delay", "reverb", "tuner"};
  for (uint8_t i = 0; i < VIEW_SLOTS; i++) {
    view[i] = Link();
  }
  view[0].type = LINK_NAM_FUNCTION;
  view[0].target = NAM_FUNCTION_PRESET_DOWN;
  view[1].type = LINK_NAM_FUNCTION;
  view[1].target = NAM_FUNCTION_PRESET_UP;
  for (uint8_t i = 0; i < 6; i++) {
    int16_t b = blockNamed(BLOCKS[i]);
    if (b >= 0) {
      view[2 + i].type = LINK_NAM_BLOCK;
      view[2 + i].target = b;
    }
  }
}

// ---- the core's (stubs until it is filled) -------------------------------------
void namFire(const Message &) {}
void namLinkPressed(Link) {}
void namLinkReleased(Link) {}
int8_t namBlockOn(uint8_t) { return -1; }
int16_t namPreset() { return -1; }
bool namPresetName(uint8_t, char *name13) {
  name13[0] = '\0';
  return false;
}
void namViewShown() {}
void namViewHidden() {}
void namLearnStart() {}
void namLearnStop() {}
bool namLearning() { return false; }
const char *namLearnStatus() { return ""; }
bool namLearnPress(uint8_t) { return false; }
void namNoteChange(uint16_t, int16_t) {}
void namOnEvent(uint8_t, uint16_t, int16_t) {}
void namOnLinkState() {}
void namTick(uint32_t) {}
