// The NAMplifire on the setup pages, as far as a firmware without the link
// has it (NAM-SWITCHES-CONTRACT, WP-ui): the NAM message type, its
// operations, its block and parameter, and the three kinds of a view's slot.
// The pickers on the NAMplifire's pages need the link and are not here.

#include "fixtures.h"
#include "nam_actions.h"
#include <amplifire_params.h>

// The harness is not linked with the firmware: the packing is read here
// again, 7, 7 and 2 bits.
static uint16_t unpacked(const Message &m, int at) {
  return (uint16_t)((m.loops[at] & 0x7f) | (m.loops[at + 1] & 0x7f) << 7 |
                    (m.loops[at + 2] & 0x03) << 14);
}

static void step(Pedal &p, uint8_t id) {
  p.touchDown(id);
  p.touchUp(id);
}

SCENARIO("nam pages: a NAM message, from LOAD to TOGGLE, and its summary") {
  Pedal p;
  p.storePreset(0, makePreset("A", {}));
  p.boot();
  p.open(PRESET_PAGE);
  p.touch(PRESET_MSG0);
  p.open(MESSAGE_PAGE);
  p.touch(MESSAGE_MTYPE_X);
  CHECK_EQ(p.display.page(), TYPES_PAGE);
  p.touch(TYPES_T14);
  CHECK_EQ(p.display.page(), MESSAGE_PAGE);
  CHECK_EQ(p.display.text("mtypeX"), "NAMPLIFIRE");
  // It loads preset 1; the presets are 1-128, round and round.
  CHECK_EQ(p.display.text("omniT"), "LOAD");
  CHECK_EQ(p.display.text("numL"), "PRESET");
  CHECK_EQ(p.display.text("numT"), "001");
  CHECK(p.display.visible("numM"));
  // Without the link there is nothing to pick with.
  CHECK(!p.display.visible("loopsBtn"));
  step(p, MESSAGE_NUM_M);
  CHECK_EQ(p.display.text("numT"), "128");
  p.touch(MESSAGE_OMNI);
  CHECK_EQ(p.display.text("omniT"), "PRESET -");
  p.touch(MESSAGE_OMNI);
  CHECK_EQ(p.display.text("omniT"), "PRESET +");
  CHECK_EQ(p.display.text("numT"), "-");
  // A block by its on switch: the first that has one (the Drop, since table
  // 1.5), then the others that have one.
  p.touch(MESSAGE_OMNI);
  CHECK_EQ(p.display.text("omniT"), "BLOCK OFF");
  CHECK_EQ(p.display.text("numL"), "BLOCK");
  CHECK_EQ(p.display.text("numT"), "DROP");
  step(p, MESSAGE_NUM_P);
  CHECK(p.display.text("numT") != "DROP");
  step(p, MESSAGE_NUM_M);
  CHECK_EQ(p.display.text("numT"), "DROP");
  // A parameter: the three tiles in the place of the steppers.
  p.touch(MESSAGE_OMNI); // BLOCK ON
  p.touch(MESSAGE_OMNI); // BLOCK TGL
  p.touch(MESSAGE_OMNI);
  CHECK_EQ(p.display.text("omniT"), "SET");
  CHECK(p.display.visible("namP"));
  CHECK(p.display.visible("namA"));
  CHECK(p.display.visible("namB"));
  CHECK(!p.display.visible("numM"));
  CHECK(!p.display.visible("valT"));
  CHECK(!p.display.visible("chanP"));
  CHECK_EQ(p.display.text("numL"), "PARAMETER");
  CHECK_EQ(p.display.text("valL"), "VALUE");
  CHECK_EQ(p.display.text("namP"), "DROP ON");
  CHECK_EQ(p.display.text("namA"), "OFF");
  CHECK_EQ(p.display.text("namB"), "-");
  p.touch(MESSAGE_OMNI);
  CHECK_EQ(p.display.text("omniT"), "TOGGLE");
  CHECK_EQ(p.display.text("valL"), "VALUE A");
  CHECK_EQ(p.display.text("chanL"), "VALUE B");
  CHECK_EQ(p.display.text("namB"), "ON");
  p.open(PRESET_PAGE);
  CHECK_EQ(p.display.text("msg0"), "ON OFF/ON");
  p.touch(PRESET_SAVE);
  Message stored = p.storedPreset(0).messages[0];
  CHECK_EQ(stored.type, NAM_TYPE);
  CHECK_EQ(stored.action, PRESS);
  CHECK_EQ(stored.omni, NAM_PARAM_TOGGLE);
  CHECK_EQ(unpacked(stored, 0), afp::kParams[0].id16); // gate.on
  CHECK_EQ((int16_t)unpacked(stored, 3), 0);
  CHECK_EQ((int16_t)unpacked(stored, 6), 1);
  // A step; and back to LOAD, the steppers again.
  p.touch(PRESET_MSG0);
  p.open(MESSAGE_PAGE);
  CHECK(p.display.visible("namP"));
  CHECK(!p.display.visible("numT"));
  p.touch(MESSAGE_OMNI);
  CHECK_EQ(p.display.text("omniT"), "STEP");
  CHECK_EQ(p.display.text("valL"), "STEP");
  CHECK_EQ(p.display.text("namA"), "+1");
  p.touch(MESSAGE_OMNI);
  CHECK_EQ(p.display.text("omniT"), "LOAD");
  CHECK(!p.display.visible("namP"));
  CHECK(p.display.visible("numT"));
  CHECK(p.display.visible("chanM"));
  CHECK_EQ(p.display.text("numT"), "128");
}

SCENARIO("nam pages: a view's slot has the NAMplifire's three kinds; a NAM block can be momentary") {
  Pedal p;
  p.boot();
  enterViews(p);
  // The other views keep the bank and the loops, and no LEARN.
  CHECK(!p.display.visible("learnB"));
  CHECK(!p.display.visible("learnT"));
  CHECK(p.display.visible("bankT"));
  CHECK(p.display.visible("loopsT"));
  p.touch(PERF_USER_EDIT);
  p.touch(PERF_USER_FS0);
  CHECK_EQ(p.display.page(), ASSIGN_PAGE);
  CHECK(p.display.visible("kS6"));
  CHECK(p.display.visible("kS7"));
  CHECK(p.display.visible("kS8"));
  p.touch(ASSIGN_K_S6);
  CHECK_EQ(p.display.attr("kS6.picc"), std::to_string(PIC_GEN_ASSIGN_SHEET_LIT));
  CHECK_EQ(p.display.attr("kS0.picc"), std::to_string(PIC_GEN_ASSIGN_SHEET_NORMAL));
  CHECK(p.display.visible("mom"));
  // Without the link there is nothing to pick with.
  CHECK(!p.display.visible("pickBtn"));
  CHECK_EQ(p.fram()[layout::VIEWS], LINK_NAM_BLOCK);
  CHECK_EQ(p.fram()[layout::VIEWS + 1], 0); // the Drop, the first block
  p.touch(ASSIGN_MOM);
  CHECK_EQ(p.display.attr("mom.picc"), std::to_string(PIC_GEN_ASSIGN_SHEET_LIT));
  CHECK_EQ(p.fram()[layout::VIEWS], LINK_NAM_BLOCK | LINK_MOMENTARY);
  p.touch(ASSIGN_K_S8);
  CHECK(!p.display.visible("mom"));
  CHECK_EQ(p.fram()[layout::VIEWS], LINK_NAM_FUNCTION);
  CHECK_EQ(p.fram()[layout::VIEWS + 1], NAM_FUNCTION_PRESET_DOWN);
  // A link of a preset has none of them.
  p.touch(ASSIGN_BACK);
  p.open(PRESET_PAGE);
  p.touch(PRESET_LINK);
  CHECK(!p.display.visible("kS6"));
  CHECK(!p.display.visible("kS7"));
  CHECK(!p.display.visible("kS8"));
}
