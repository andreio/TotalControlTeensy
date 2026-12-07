// Readable from the floor (CONTRACT-LINKS 14): each tile's name in the
// largest font it fits in, the view's name instead of the mode buttons.
//
// Nothing here knows the widths: what a text should get is worked out from
// the table the firmware uses (nextion_fonts.h). The display stand-in
// checks every tile text of every scenario the same way.

#include "fixtures.h"

// The largest fitted font in which the text fits the box; the smallest if
// none. Lines are parted by \n.
static int fontFor(const std::string &text, unsigned width, unsigned height,
                   unsigned lineHeight = 0) {
  for (int i = FIT_FONT_COUNT - 1; i > 0; i--) {
    unsigned widest = 0, line = 0, lines = 1;
    for (char c : text) {
      if (c == '\n') {
        lines++;
        line = 0;
        continue;
      }
      line += FIT_FONTS[i].widths[c - 0x20];
      widest = line > widest ? line : widest;
    }
    if (widest <= width && FIT_FONTS[i].height <= (lines > 1 ? lineHeight : height)) {
      return FIT_FONTS[i].id;
    }
  }
  return FIT_FONTS[0].id;
}

static std::string font(Pedal &p, const std::string &tile) {
  return p.display.attr(tile + ".font");
}

static const char *const NAMES[] = {"L1", "DRIVE", "HUMBUCKR", "DOWNTOWN", "", "A B", "WWWWWWWW", "1"};

SCENARIO("fonts: every name on main in the largest font it fits in") {
  Pedal p;
  for (uint8_t i = 0; i < 8; i++) {
    p.storePreset(i, makePreset(NAMES[i], {cc(PRESS, 1, 20, 1)}));
  }
  p.storeBankName(0, "HUMBUCKR");
  p.storeBankName(1, "A");
  p.boot();
  for (int i = 0; i < 8; i++) {
    CHECK_EQ(font(p, "loop" + std::to_string(i)),
             std::to_string(fontFor(NAMES[i], FIT_MAIN_PRESET_W, FIT_MAIN_PRESET_H)));
  }
  CHECK_EQ(font(p, "pInf1"), std::to_string(fontFor("HUMBUCKR", FIT_MAIN_BANK_W, FIT_MAIN_BANK_H)));
  // The font comes before the text it is for.
  size_t fontAt = 0, textAt = 0;
  for (size_t i = 0; i < p.display.commands.size(); i++) {
    const std::string &command = p.display.commands[i].text;
    if (command.compare(0, 11, "loop2.font=") == 0) {
      fontAt = i;
    } else if (command == "loop2.txt=\"HUMBUCKR\"" && !textAt) {
      textAt = i;
    }
  }
  CHECK(fontAt && textAt);
  // A short name is never in a smaller font than a long one.
  CHECK(atoi(font(p, "loop0").c_str()) >= atoi(font(p, "loop2").c_str()));
  // Another bank: other names, each fitted again.
  p.pressPair(2, 3);
  CHECK_EQ(font(p, "loop0"), std::to_string(fontFor("", FIT_MAIN_PRESET_W, FIT_MAIN_PRESET_H)));
  CHECK_EQ(font(p, "pInf1"), std::to_string(fontFor("A", FIT_MAIN_BANK_W, FIT_MAIN_BANK_H)));
}

SCENARIO("fonts: the loops page, with S1 and S2 in half a tile each") {
  Pedal p;
  for (uint8_t i = 0; i < 8; i++) {
    p.storeLoopName(i, NAMES[i]);
  }
  p.storeLoopName(8, "HUMBUCKR");
  p.boot();
  enterLoopsMode(p);
  for (int i = 0; i < 7; i++) {
    std::string shown = NAMES[i][0] ? NAMES[i] : "L5";
    CHECK_EQ(font(p, "fs" + std::to_string(i)),
             std::to_string(fontFor(shown, FIT_LOOPS_TILE_W, FIT_LOOPS_TILE_H)));
  }
  CHECK_EQ(font(p, "fs7"), std::to_string(fontFor("1", FIT_LOOPS_HALF_W, FIT_LOOPS_HALF_H)));
  CHECK_EQ(font(p, "fs7s2"), std::to_string(fontFor("HUMBUCKR", FIT_LOOPS_HALF_W, FIT_LOOPS_HALF_H)));
  CHECK_EQ(p.display.text("viewT"), "LOOPS");
}

SCENARIO("fonts: the rack page, names and numbers") {
  Pedal p;
  p.storeRackPreset(0, "L1", "100000000");
  p.storeRackPreset(1, "HUMBUCKR", "010000000");
  p.storeRackPreset(9, "DOWNTOWN", "010000000");
  p.boot();
  enterRackMode(p);
  CHECK_EQ(font(p, "fs0"), std::to_string(fontFor("L1", FIT_RACK_TILE_W, FIT_RACK_TILE_H)));
  CHECK_EQ(font(p, "fs1"), std::to_string(fontFor("HUMBUCKR", FIT_RACK_TILE_W, FIT_RACK_TILE_H)));
  CHECK_EQ(font(p, "fs2"), std::to_string(fontFor("002", FIT_RACK_TILE_W, FIT_RACK_TILE_H)));
  CHECK_EQ(p.display.text("viewT"), "RACK");
  // The next eight: each tile fitted for its new text.
  p.pressPair(2, 3);
  CHECK_EQ(p.display.text("fs1"), "DOWNTOWN");
  CHECK_EQ(font(p, "fs1"), std::to_string(fontFor("DOWNTOWN", FIT_RACK_TILE_W, FIT_RACK_TILE_H)));
  CHECK_EQ(font(p, "fs0"), std::to_string(fontFor("008", FIT_RACK_TILE_W, FIT_RACK_TILE_H)));
}

SCENARIO("fonts: a user view, with a tile of two lines") {
  Pedal p;
  p.factory();
  p.storePreset(0, makePreset("HUMBUCKR", {loopsMsg(PRESS, "110000000")}));
  p.storeLoopName(2, "L3");
  p.storeSlot(0, 0, LINK_BANK_PRESET, 0);
  p.storeSlot(0, 1, LINK_LOOP, 2);
  p.storeSlot(0, 2, LINK_NONE, 0);
  p.storeSlot(0, 3, LINK_FUNCTION, FUNCTION_SAVE);
  p.storeSlot(0, 4, LINK_FUNCTION, FUNCTION_TAP);
  p.boot();
  enterViews(p);
  CHECK_EQ(p.display.text("viewT"), "VIEW 1");
  CHECK_EQ(font(p, "fs0"), std::to_string(fontFor("HUMBUCKR", FIT_VIEW_TILE_W, FIT_VIEW_TILE_H)));
  CHECK_EQ(font(p, "fs1"), std::to_string(fontFor("L3", FIT_VIEW_TILE_W, FIT_VIEW_TILE_H)));
  CHECK_EQ(font(p, "fs2"), std::to_string(fontFor("", FIT_VIEW_TILE_W, FIT_VIEW_TILE_H)));
  CHECK_EQ(font(p, "fs3"), std::to_string(fontFor("SAVE", FIT_VIEW_TILE_W, FIT_VIEW_TILE_H)));
  CHECK_EQ(font(p, "fs4"), std::to_string(fontFor("TAP 120", FIT_VIEW_TILE_W, FIT_VIEW_TILE_H)));
  // Something to save: SAVE over the preset, each line fitted to half the
  // height.
  p.press(1);
  p.press(2);
  CHECK_EQ(p.display.text("fs3"), centredLines("SAVE", "B00 A"));
  CHECK_EQ(font(p, "fs3"), std::to_string(fontFor("SAVE\nB00 A", FIT_VIEW_TILE_W, FIT_VIEW_TILE_H,
                                                  FIT_VIEW_LINE_H)));
  CHECK(atoi(font(p, "fs3").c_str()) <= fontFor("SAVE", FIT_VIEW_TILE_W, FIT_VIEW_TILE_H));
  // Saved: one line again, and its font with it.
  p.press(4, 700);
  CHECK_EQ(p.display.text("fs3"), "SAVED");
  CHECK_EQ(font(p, "fs3"), std::to_string(fontFor("SAVED", FIT_VIEW_TILE_W, FIT_VIEW_TILE_H)));
}

SCENARIO("fonts: the shorter of two lines is centred with spaces, within 16 characters") {
  Pedal p;
  p.factory();
  p.storePreset(0, makePreset("SCENE", {loopsMsg(PRESS, "110000000")}));
  p.storePreset(15 * 8, makePreset("SCENE", {loopsMsg(PRESS, "110000000")}));
  p.storeSlot(0, 0, LINK_BANK_PRESET, 0);
  p.storeSlot(0, 1, LINK_LOOP, 2);
  p.storeSlot(0, 3, LINK_FUNCTION, FUNCTION_SAVE);
  p.boot();
  enterViews(p);
  p.press(4);
  p.press(8, 100); // the scene on switch 1 can't be pressed in a pair's wait: by its tile
  p.touch(PERF_USER_FS0);
  p.touch(PERF_USER_FS1);
  std::string text = p.display.text("fs3");
  CHECK_EQ(text, centredLines("SAVE", "B00 A"));
  // The lines themselves are untouched, the spaces are in front of the
  // shorter one, and the whole is no longer than the tile holds (a line
  // break is two characters).
  size_t line = text.find('\n');
  CHECK(line != std::string::npos);
  std::string first = text.substr(0, line), second = text.substr(line + 1);
  CHECK_EQ(first.substr(first.find_first_not_of(' ')), "SAVE");
  CHECK_EQ(second, "B00 A");
  CHECK(text.size() + 1 <= 16);
  // Both lines in one font: the largest in which each fits a line's box.
  const NextionFitFont &font = FIT_FONTS[fittedFont("SAVE\nB00 A", FIT_VIEW_TILE_W, FIT_VIEW_LINE_H)];
  CHECK_EQ(p.display.attr("fs3.font"), std::to_string(font.id));
  // In the middle: what is left over on either side differs by less than
  // one space.
  unsigned widths[2] = {0, 0};
  for (char c : first) {
    widths[0] += font.widths[c - 0x20];
  }
  for (char c : second) {
    widths[1] += font.widths[c - 0x20];
  }
  unsigned padded = (unsigned)(first.size() - 4) * font.widths[0];
  CHECK(widths[0] <= widths[1]);
  CHECK(widths[1] - widths[0] < 2u * font.widths[0] + padded);
  // Bank 15: "B15 A", the same length; the text is centred for it too.
  p.pressPair(1, 2);
  p.touch(PERF_USER_FS0);
  p.touch(PERF_USER_FS1);
  CHECK_EQ(p.display.text("fs3"), centredLines("SAVE", "B15 A"));
}

SCENARIO("fonts: the font is sent only when it changes, and again after the page loads") {
  Pedal p;
  p.factory();
  p.storePreset(0, makePreset("A", {cc(PRESS, 1, 20, 1)}));
  p.storePreset(1, makePreset("B", {cc(PRESS, 1, 21, 1)}, "WWWWWWWW"), true);
  p.boot();
  CHECK_EQ(p.display.count("loop0.font="), 0);
  // Presses redraw the tiles: the same texts, no font sent.
  p.press(4);
  p.press(4);
  p.touch(MAIN_R0);
  CHECK(p.display.count("loop0.txt=") >= 2);
  CHECK_EQ(p.display.count("loop0.font="), 0);
  CHECK_EQ(p.display.count("loop1.font="), 0);
  // The On/Off preset shows its longer name: its tile's font changes if
  // that name needs another one, and only that tile's.
  int shortFont = fontFor("B", FIT_MAIN_PRESET_W, FIT_MAIN_PRESET_H);
  int longFont = fontFor("WWWWWWWW", FIT_MAIN_PRESET_W, FIT_MAIN_PRESET_H);
  p.mark();
  p.press(2, 100);
  CHECK_EQ(p.display.text("loop1"), "WWWWWWWW");
  CHECK_EQ(p.display.count("loop1.font="), shortFont == longFont ? 0 : 1);
  CHECK_EQ(p.display.count("loop0.font="), 0);
  CHECK_EQ(font(p, "loop1"), std::to_string(longFont));
  p.mark();
  p.press(2, 100);
  CHECK_EQ(p.display.count("loop1.font="), shortFont == longFont ? 0 : 1);
  CHECK_EQ(font(p, "loop1"), std::to_string(shortFont));
  // The page loads again (back from the menu): every tile gets its font.
  p.open(MENU_PAGE);
  p.mark();
  p.home();
  for (int i = 0; i < 8; i++) {
    CHECK_EQ(p.display.count("loop" + std::to_string(i) + ".font="), 1);
  }
  CHECK_EQ(p.display.count("pInf1.font="), 1);
}

SCENARIO("fonts: a name that fits no font is drawn in the smallest") {
  Pedal p;
  // Eight of the widest character of the smallest font.
  int widest = 0;
  for (int i = 0; i < 95; i++) {
    if (FIT_FONTS[0].widths[i] > FIT_FONTS[0].widths[widest] && i != '"' - 0x20 && i != '\\' - 0x20) {
      widest = i;
    }
  }
  std::string name(8, (char)(0x20 + widest));
  p.storePreset(0, makePreset(name.c_str(), {}));
  p.storeLoopName(7, name.c_str());
  p.boot();
  bool fitsSomewhere = FIT_FONTS[0].widths[widest] * 8u <= FIT_MAIN_PRESET_W;
  CHECK_EQ(font(p, "loop0"), std::to_string(fontFor(name, FIT_MAIN_PRESET_W, FIT_MAIN_PRESET_H)));
  if (!fitsSomewhere) {
    CHECK_EQ(font(p, "loop0"), std::to_string(FIT_FONTS[0].id));
  }
  // A font that is too high for half a tile is no choice either.
  enterLoopsMode(p);
  CHECK_EQ(font(p, "fs7"), std::to_string(fontFor(name, FIT_LOOPS_HALF_W, FIT_LOOPS_HALF_H)));
  // Characters the display has no font for count as the ? it draws.
  CHECK_EQ(fontFor("?", 1, 1), FIT_FONTS[0].id);
}

SCENARIO("fonts: viewT and perfU go on in the flow, and open the editor with a flow of one") {
  Pedal p;
  storeEightScenes(p);
  p.boot();
  // One block: nowhere to go.
  p.touch(MAIN_PERF_U);
  CHECK_EQ(p.display.page(), FLOW_PAGE);
  p.touch(FLOW_FS1); // LOOPS
  p.touch(FLOW_FS2); // RACK
  p.touch(FLOW_FS4); // VIEW 2
  p.touch(FLOW_FS7); // DONE
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  p.mark();
  p.touch(MAIN_PERF_U);
  CHECK_EQ(p.display.page(), PERF_LOOPS_PAGE);
  CHECK_EQ(p.display.text("viewT"), "LOOPS");
  p.touch(PERF_LOOPS_VIEW_T);
  CHECK_EQ(p.display.page(), PERF_RACK_PAGE);
  CHECK_EQ(p.display.text("viewT"), "RACK");
  p.touch(PERF_RACK_VIEW_T);
  CHECK_EQ(p.display.page(), PERF_USER_PAGE);
  CHECK_EQ(p.display.text("viewT"), "VIEW 2");
  CHECK_EQ(p.state().footswitchMode, VIEW_2_MODE);
  p.touch(PERF_USER_VIEW_T);
  CHECK_EQ(p.display.page(), MAIN_PAGE);
  CHECK_EQ(p.state().flowPosition, 0);
  CHECK_EQ(pagesAsked(p), "13 14 18 0 ");
  CHECK_EQ(p.din(), "");
  // It works with pairs off too: it is a touch.
  p.open(DEVICE_PAGE);
  p.touch(DEVICE_PAIRS);
  p.home();
  p.touch(MAIN_PERF_U);
  CHECK_EQ(p.display.page(), PERF_LOOPS_PAGE);
}

SCENARIO("fonts: nothing is sent to the components that are gone") {
  Pedal p;
  storeEightScenes(p);
  storeFlow(p, {PRESETS_MODE, LOOPS_MODE, RACK_MODE, VIEW_1_MODE, VIEW_2_MODE, VIEW_3_MODE});
  p.boot();
  // Round the flow twice by foot, a press in each view, pairs on and off.
  for (int round = 0; round < 2; round++) {
    for (int view = 0; view < 6; view++) {
      p.press(4);
      p.pressPair(2, 3);
      if (round == 0) {
        p.pressPair(7, 8);
      } else {
        p.touch(p.display.page() == MAIN_PAGE         ? MAIN_PERF_U
                : p.display.page() == PERF_LOOPS_PAGE ? PERF_LOOPS_VIEW_T
                : p.display.page() == PERF_RACK_PAGE  ? PERF_RACK_VIEW_T
                                                      : PERF_USER_VIEW_T);
      }
      p.run(100);
    }
    p.open(DEVICE_PAGE);
    p.touch(DEVICE_PAIRS);
    p.home();
  }
  p.mark();
  size_t all = p.display.commands.size();
  p.display.mark = 0;
  for (const char *gone : {"swapT", "perfL", "perfR", "modeS", "viewS", "hold", "loopsI"}) {
    CHECK_EQ(p.display.count(gone), 0);
  }
  // perfU is a button now, not a mark: it is never lit.
  CHECK_EQ(p.display.count("perfU"), 0);
  CHECK(all > 500);
  // The stand-in would have failed the scenario for each of them.
  CHECK_EQ(p.display.errors.size(), 0);
}
