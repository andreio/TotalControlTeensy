#pragma once

// What several scenarios start from.

#include "../harness/pedal.h"
#include <cstring>

// Bank 0 with eight scenes A-H: switch n sends CC 20+n value n on channel 1
// when pressed. None has a loop message.
inline void storeEightScenes(Pedal &p, uint8_t bank = 0) {
  static const char *const NAMES[] = {"A", "B", "C", "D", "E", "F", "G", "H"};
  for (uint8_t i = 0; i < 8; i++) {
    p.storePreset(bank * 8 + i,
                  makePreset(NAMES[i], {cc(PRESS, 1, 21 + i, i + 1)}));
  }
}

// "B0 15 01": what scene n (1-8) of storeEightScenes sends.
inline std::string sceneCc(int n) {
  return hex({0xb0, (uint8_t)(20 + n), (uint8_t)n});
}

// When the first DIN message since the mark went out, in ms after `since`;
// -1 when nothing was sent.
inline double firstDinAfter(const Pedal &p, double since) {
  std::vector<MidiOut> sent = p.dinMessages();
  return sent.empty() ? -1 : sent[0].ms - since;
}

// A view flow in the FRAM, before the pedal is switched on: these views,
// the first of them Presets.
inline void storeFlow(Pedal &p, std::initializer_list<uint8_t> views) {
  uint8_t *fram = p.fram();
  memcpy(fram + layout::FLOW_FORMAT, "TFL1", 4);
  fram[layout::FLOW] = (uint8_t)views.size();
  uint8_t i = 0;
  for (uint8_t view : views) {
    fram[layout::FLOW + 1 + i++] = view;
  }
}

// The pages the firmware has asked for since the mark: "13 0 ".
inline std::string pagesAsked(Pedal &p) {
  std::string pages;
  for (size_t i = p.display.mark; i < p.display.commands.size(); i++) {
    if (!p.display.commands[i].text.compare(0, 5, "page ")) {
      pages += p.display.commands[i].text.substr(5) + " ";
    }
  }
  return pages;
}

// Into a view as the display's own navigation brings it there (Back on the
// menu): the page shows, and the footswitches follow. A user view is the
// one the pedal is in, else the first of the flow, else View 1.
inline void enterLoopsMode(Pedal &p) { p.open(PERF_LOOPS_PAGE); }
inline void enterRackMode(Pedal &p) { p.open(PERF_RACK_PAGE); }
inline void enterViews(Pedal &p) { p.open(PERF_USER_PAGE); }
// Back to Presets by foot: 5+6 held for a second. (Pairs must be on.)
inline void toPresets(Pedal &p) {
  p.pressPair(5, 6, 1100);
  p.run(100);
}

// The largest fitted font in which every line (parted by \n) fits the box:
// its place in FIT_FONTS.
inline int fittedFont(const std::string &text, unsigned width, unsigned height) {
  for (int i = FIT_FONT_COUNT - 1; i > 0; i--) {
    unsigned widest = 0, line = 0;
    for (char c : text) {
      line = c == '\n' ? 0 : line + FIT_FONTS[i].widths[c - 0x20];
      widest = line > widest ? line : widest;
    }
    if (widest <= width && FIT_FONTS[i].height <= height) {
      return i;
    }
  }
  return 0;
}

// A tile of two lines on perfUser, as the display shows it: the shorter line
// moved to the middle of the wider one with spaces, as many as fit half the
// difference; none if the text would pass the tile's 16 characters.
inline std::string centredLines(const std::string &first, const std::string &second) {
  const NextionFitFont &font = FIT_FONTS[fittedFont(first + "\n" + second, FIT_VIEW_TILE_W, FIT_VIEW_LINE_H)];
  unsigned widths[2] = {0, 0};
  for (char c : first) {
    widths[0] += font.widths[c - 0x20];
  }
  for (char c : second) {
    widths[1] += font.widths[c - 0x20];
  }
  unsigned difference = widths[0] < widths[1] ? widths[1] - widths[0] : widths[0] - widths[1];
  unsigned spaces = difference / 2 / font.widths[0];
  if (first.size() + second.size() + 2 + spaces > 16) {
    spaces = 0;
  }
  std::string pad(spaces, ' ');
  return widths[0] < widths[1] ? pad + first + "\n" + second : first + "\n" + pad + second;
}
