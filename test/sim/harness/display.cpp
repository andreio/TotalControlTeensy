#include "display.h"
#include "../hw/sim_hw.h"
#include <cctype>
#include <iterator>
#include <nextion_fonts.h>
#include <cstdlib>

namespace {

struct Component {
  uint8_t page;
  const char *name; // lower case, as nextion_ids.h has it without its "_"
  uint8_t id;
};
// Made from src/nextion_ids.h by run.sh.
const Component COMPONENTS[] = {
#include "ids_table.inc"
};

const uint8_t MAIN = 0;
const uint8_t PERF_LOOPS = 13;
const uint8_t PERF_RACK = 14;
const uint8_t PERF_USER = 18;
const uint8_t FLOW = 20;
const uint8_t PERF_LOOPER = 24;
// perfLooper's stateT, 146 x 38 less its border: the largest fitted font
// that fits (looper.cpp).
const uint16_t LOOPER_STATE_W = 142;
const uint16_t LOOPER_STATE_H = 37;

// The box of a tile whose text is fitted (nextion_fonts.h): its width, its
// height, and the height of each of two lines (0: one line only). Width 0:
// not a fitted tile.
struct Box {
  uint16_t width, height, lineHeight;
};
Box fittedBox(uint8_t page, const std::string &name) {
  bool tile = name.size() == 3 && name.compare(0, 2, "fs") == 0;
  if (page == 0 && name.size() == 5 && name.compare(0, 4, "loop") == 0) {
    return {FIT_MAIN_PRESET_W, FIT_MAIN_PRESET_H, 0};
  }
  if (page == 0 && name == "pinf1") {
    return {FIT_MAIN_BANK_W, FIT_MAIN_BANK_H, 0};
  }
  if (page == 13 && (name == "fs7" || name == "fs7s2")) {
    return {FIT_LOOPS_HALF_W, FIT_LOOPS_HALF_H, 0};
  }
  if (page == 13 && tile) {
    return {FIT_LOOPS_TILE_W, FIT_LOOPS_TILE_H, 0};
  }
  if (page == 14 && tile) {
    return {FIT_RACK_TILE_W, FIT_RACK_TILE_H, 0};
  }
  if ((page == 18 || page == PERF_LOOPER) && tile) {
    return {FIT_VIEW_TILE_W, FIT_VIEW_TILE_H, FIT_VIEW_LINE_H};
  }
  if (page == PERF_LOOPER && name == "statet") {
    return {LOOPER_STATE_W, LOOPER_STATE_H, 0};
  }
  return {0, 0, 0};
}

// Does the text (its lines parted by \n) fit the box in this font?
bool fits(const NextionFitFont &font, const std::string &text, const Box &box) {
  unsigned widest = 0, width = 0, lines = 1;
  for (char c : text) {
    if (c == '\n') {
      lines++;
      width = 0;
      continue;
    }
    width += font.widths[(unsigned char)c - 0x20];
    widest = width > widest ? width : widest;
  }
  return widest <= box.width && font.height <= (lines > 1 ? box.lineHeight : box.height);
}

// Timers and variables are not in nextion_ids.h.
bool isVariable(uint8_t page, const std::string &name) {
  return page == MAIN && (name == "blink" || name == "tap_timer");
}

// How many characters a text holds (txt_maxl), by page and name; a "#"
// stands for a number. From display/FIRMWARE-INTERFACE.md.
struct TextLimit {
  uint8_t page;
  const char *name;
  size_t max;
};
const TextLimit TEXT_LIMITS[] = {
    {0, "pinf#", 10},    {0, "r#", 8},        {0, "loop#", 8},
    {2, "bankt", 10},    {2, "bankname", 8},  {2, "pre#", 8},
    {3, "topf#", 10},    {3, "pname", 8},     {3, "tname", 8},
    {3, "msg#", 12},     {3, "link", 14},     {4, "topf#", 10},
    {4, "mtypex", 12},   {4, "numt", 10},     {4, "numl", 16},
    {4, "valt", 10},     {4, "vall", 16},     {4, "chanl", 10},
    {4, "loopst", 8},    {5, "ls#", 8},       {5, "hint", 32},
    {5, "topf#", 10},    {6, "rpname", 8},    {6, "rpbank", 8},
    {6, "rploops", 20},  {7, "ln#", 8},       {10, "dtapt", 10},
    {10, "about", 24},   {11, "askt", 40},    {11, "askd", 40},
    {13, "fs#", 8},      {13, "fs#s#", 8},    {13, "swapt", 12},
    {14, "fs#", 8},      {14, "paget", 8},    {14, "loopst", 20},
    {14, "swapt", 12},   {15, "topf#", 12},   {16, "topf#", 12},
    {16, "bankt", 8},    {16, "bankname", 8}, {16, "p#", 8},
    {17, "cht", 4},      {17, "f#t", 4},      {18, "fs#", 16},
    {18, "bankt", 12},   {18, "loopst", 20},  {18, "swapt", 12},
    {18, "viewt", 12},   {18, "learnt", 32},  {4, "namp", 24},
    {4, "nama", 24},     {4, "namb", 24},     {19, "topf#", 16},
    {19, "tgtt", 14},    {20, "b#", 8},       {20, "hint", 24},
    {24, "fs#", 16},     {24, "statet", 16},  {24, "timet", 16},
};

// Texts in a fitted font of their own that must fit their component's
// width, less its border: page, name, pixels, the font (its place in
// FIT_FONTS). viewT only while it has that font (the NAMplifire view).
struct TextWidth {
  uint8_t page;
  const char *name;
  unsigned width;
  uint8_t font;
};
const TextWidth SMALL_FONT_WIDTHS[] = {
    {PERF_USER, "learnt", 196, 0},
    {PERF_USER, "viewt", 96, 0},
    // perfLooper's timeT keeps its design font, dinc31.
    {PERF_LOOPER, "timet", 132, 1},
};

// What the load code of a page does with `simPartsStartHidden`: hides
// these parts, and sets these attributes ("" forgets what was sent).
const uint8_t MESSAGE = 4;
const uint8_t ASSIGN = 19;
struct LoadState {
  uint8_t page;
  const char *name;
  const char *value;
};
const LoadState HIDDEN_AT_LOAD[] = {
    {MESSAGE, "omni", ""},    {MESSAGE, "omniT", ""}, {MESSAGE, "loopsBtn", ""},
    {MESSAGE, "loopsT", ""},  {ASSIGN, "kS3", ""},    {ASSIGN, "kS4", ""},
    {ASSIGN, "kS5", ""},      {ASSIGN, "pickBtn", ""}, {ASSIGN, "mom", ""},
};
const LoadState SET_AT_LOAD[] = {
    {MESSAGE, "numT.txt", ""},   {MESSAGE, "valT.txt", ""},
    {MESSAGE, "chanT.txt", ""},  {MESSAGE, "numL.txt", ""},
    {MESSAGE, "valL.txt", ""},   {MESSAGE, "omniT.txt", ""},
    {MESSAGE, "omni.picc", ""},  {MESSAGE, "loopsT.txt", ""},
    {MESSAGE, "chanL.txt", "\"CHANNEL\""},
    {MESSAGE, "mtypeX.txt", "\"MORE\""},
    {ASSIGN, "tgtT.txt", ""},    {ASSIGN, "topF0.txt", ""},
    {ASSIGN, "kS0.picc", "42"},  {ASSIGN, "kS1.picc", "42"},
    {ASSIGN, "kS2.picc", "42"},  {ASSIGN, "kS3.picc", ""},
    {ASSIGN, "kS4.picc", ""},    {ASSIGN, "kS5.picc", ""},
    {ASSIGN, "mom.picc", ""},
};

// Parts that every display that has them hides as the page loads (the
// display of firmware 1.4): perfUser's LEARN and its line, the message
// page's NAM tiles, and (the display of the sliders) its two sliders.
struct HiddenPart {
  uint8_t page;
  const char *name;
};
const HiddenPart ALWAYS_HIDDEN_AT_LOAD[] = {
    {PERF_USER, "learnB"}, {PERF_USER, "learnT"}, {MESSAGE, "namP"},
    {MESSAGE, "namA"},     {MESSAGE, "namB"},     {MESSAGE, "numS"},
    {MESSAGE, "valS"},
};

std::string lower(const std::string &text) {
  std::string result = text;
  for (char &c : result) {
    c = (char)tolower((unsigned char)c);
  }
  return result;
}

// "loop3" -> "loop#"
std::string family(const std::string &name) {
  std::string result;
  for (char c : name) {
    if (isdigit((unsigned char)c)) {
      if (result.empty() || result.back() != '#') {
        result += '#';
      }
    } else {
      result += c;
    }
  }
  return result;
}

bool isNumber(const std::string &value) {
  if (value.empty()) {
    return false;
  }
  for (size_t i = value[0] == '-' ? 1 : 0; i < value.size(); i++) {
    if (!isdigit((unsigned char)value[i])) {
      return false;
    }
  }
  return true;
}

// A quoted text with its escapes taken out. Returns false when it is not
// one: no closing quote, a quote in the middle, a character the display's
// fonts don't have.
bool unquote(const std::string &value, std::string *text) {
  text->clear();
  if (value.size() < 2 || value.front() != '"' || value.back() != '"') {
    return false;
  }
  for (size_t i = 1; i + 1 < value.size(); i++) {
    unsigned char c = (unsigned char)value[i];
    if (c < 0x20 || c > 0x7e || c == '"') {
      return false;
    }
    if (c != '\\') {
      *text += (char)c;
      continue;
    }
    // \" and \\ are the character; \r is a line break.
    if (i + 2 >= value.size()) {
      return false;
    }
    char next = value[++i];
    if (next == 'r') {
      *text += '\n';
    } else if (next == '"' || next == '\\') {
      *text += next;
    } else {
      return false;
    }
  }
  return true;
}

} // namespace

bool simPartsStartHidden = false;

void Display::powerOn() {
  on = true;
  booting = true;
  readyAt = sim::now() + BOOT_MS * 1000ull;
  partial.clear();
  terminators = 0;
  replies.clear();
  attrs.clear();
  hidden.clear();
  sysValues[0] = 4;
  sysValues[1] = 0;
  sysValues[2] = 4;
  shown = MAIN;
  commands.clear();
  mark = 0;
}

void Display::reply(std::vector<uint8_t> bytes, uint32_t afterMs) {
  bytes.insert(bytes.end(), {0xff, 0xff, 0xff});
  replies.push_back({sim::now() + afterMs * 1000ull, std::move(bytes)});
}

// A page that loads shows everything it has, and its local components as
// designed.
void Display::load(uint8_t page) {
  shown = page;
  // The tiles have their design fonts again.
  for (auto attr = attrs[page].begin(); attr != attrs[page].end();) {
    bool font = attr->first.size() > 5 &&
                attr->first.compare(attr->first.size() - 5, 5, ".font") == 0;
    attr = font ? attrs[page].erase(attr) : std::next(attr);
  }
  hidden.clear();
  said.clear();
  for (const HiddenPart &part : ALWAYS_HIDDEN_AT_LOAD) {
    if (part.page == page) {
      hidden[part.name] = true;
    }
  }
  if (page == PERF_USER) {
    attrs[page].erase("learnT.txt");
  }
  // Page flow loads with its eight blocks hidden, and their texts and the
  // hint blank. undoT and doneT keep what they had.
  if (page == FLOW) {
    for (char block = '0'; block <= '7'; block++) {
      hidden[std::string("b") + block] = true;
      attrs[page].erase(std::string("b") + block + ".txt");
      attrs[page].erase(std::string("b") + block + ".picc");
    }
    attrs[page].erase("hint.txt");
  }
  if (simPartsStartHidden) {
    for (const LoadState &part : HIDDEN_AT_LOAD) {
      if (part.page == page) {
        hidden[part.name] = true;
      }
    }
    for (const LoadState &next : SET_AT_LOAD) {
      if (next.page != page) {
        continue;
      }
      if (next.value[0]) {
        attrs[page][next.name] = next.value;
      } else {
        attrs[page].erase(next.name);
      }
    }
  }
  if (page == MAIN || page == PERF_LOOPS || page == PERF_RACK ||
      page == PERF_USER || page == PERF_LOOPER) {
    sysValues[1] = page;
  }
  if (page == PERF_USER) {
    attrs[page].erase("edit.picc");
  }
  // One page after the other: a page asked for while another loads waits.
  uint64_t start = busyUntil > sim::now() ? busyUntil : sim::now();
  busyUntil = start + loadMs * 1000ull;
  if (!reportsPages) {
    return;
  }
  replies.push_back({busyUntil, {0x66, page, 0xff, 0xff, 0xff}});
}

void Display::poll() {
  if (!on) {
    return;
  }
  if (booting && sim::now() >= readyAt) {
    booting = false;
    reply({0x00, 0x00, 0x00}, 0);
    reply({0x88}, 0);
    load(MAIN);
  }
  size_t done = 0;
  for (const Reply &next : replies) {
    if (next.due > sim::now()) {
      break;
    }
    for (uint8_t value : next.bytes) {
      sim::display.rx.push_back(value);
    }
    done++;
  }
  replies.erase(replies.begin(), replies.begin() + done);
}

void Display::receive(uint8_t value) {
  if (!on || booting) {
    return;
  }
  partial += (char)value;
  terminators = value == 0xff ? terminators + 1 : 0;
  if (terminators < 3) {
    return;
  }
  std::string command = partial.substr(0, partial.size() - 3);
  partial.clear();
  terminators = 0;
  commands.push_back({sim::now(), shown, command});
  run(command);
}

void Display::error(const std::string &what, const std::string &command) {
  if (olderProject) {
    if (errorReturns) {
      reply({(uint8_t)(what == "no such page" ? 0x03 : 0x1a)}, 0);
    }
    return;
  }
  errors.push_back(what + ": `" + command + "` (page " + std::to_string(shown) +
                   ")");
}

bool Display::hasComponent(const std::string &name) const {
  std::string wanted = lower(name);
  if (isVariable(shown, wanted)) {
    return true;
  }
  for (const auto &gone : missing) {
    if (gone.first == shown && gone.second == wanted) {
      return false;
    }
  }
  for (const Component &component : COMPONENTS) {
    if (component.page == shown && wanted == component.name) {
      return true;
    }
  }
  return false;
}

void Display::checkText(const std::string &name, const std::string &value,
                        const std::string &command) {
  std::string text;
  if (!unquote(value, &text)) {
    error("a text the display can't read", command);
    return;
  }
  // A line break is two characters to the display.
  size_t length = text.size();
  for (char c : text) {
    if (c == '\n') {
      length++;
    }
  }
  std::string wanted = family(lower(name));
  for (const TextLimit &limit : TEXT_LIMITS) {
    if (limit.page == shown && wanted == limit.name && length > limit.max) {
      error("a text longer than its field (" + std::to_string(limit.max) + ")",
            command);
    }
  }
  for (const TextWidth &limit : SMALL_FONT_WIDTHS) {
    if (limit.page != shown || wanted != limit.name) {
      continue;
    }
    const NextionFitFont &small = FIT_FONTS[limit.font];
    if (wanted == "viewt" && attr(name + ".font") != std::to_string(small.id)) {
      continue;
    }
    unsigned width = 0;
    for (char c : text) {
      width += small.widths[(unsigned char)c - 0x20];
    }
    if (width > limit.width) {
      error("a text wider than its field (" + std::to_string(width) + " of " +
                std::to_string(limit.width) + " px)",
            command);
    }
  }
}

// A fitted tile's text must fit its box in the font the tile was sent, and
// that font must be the largest in which it does. A text that fits none has
// the smallest.
void Display::checkFit(const std::string &name, const std::string &value,
                       const std::string &command) {
  Box box = fittedBox(shown, lower(name));
  std::string text;
  if (!box.width || !unquote(value, &text)) {
    return;
  }
  std::string sent = attr(name + ".font");
  if (sent.empty()) {
    error("a tile text before the tile's font", command);
    return;
  }
  int best = 0;
  int used = -1;
  for (int i = 0; i < FIT_FONT_COUNT; i++) {
    if (std::to_string(FIT_FONTS[i].id) == sent) {
      used = i;
    }
    if (fits(FIT_FONTS[i], text, box)) {
      best = i;
    }
  }
  if (used < 0) {
    error("a font that is not one of the fitted fonts (" + sent + ")", command);
  } else if (used != best) {
    error("font " + sent + (used > best ? ": the text doesn't fit its tile"
                                        : ": a larger font fits"),
          command);
  }
}

void Display::run(const std::string &command) {
  if (command.compare(0, 5, "page ") == 0) {
    std::string page = command.substr(5);
    if (!isNumber(page) || atoi(page.c_str()) >= pageCount) {
      error("no such page", command);
      return;
    }
    load((uint8_t)atoi(page.c_str()));
    return;
  }
  if (command.compare(0, 4, "vis ") == 0) {
    size_t comma = command.find(',');
    std::string name = command.substr(4, comma - 4);
    std::string value = comma == std::string::npos ? "" : command.substr(comma + 1);
    if (!hasComponent(name)) {
      error("no such component on the page", command);
    } else if (value != "0" && value != "1") {
      error("a command the display can't read", command);
    } else {
      hidden[name] = value == "0";
      said[name] = true;
    }
    return;
  }
  // Paints over a place: the confirm page's Yes.
  if (command.compare(0, 5, "fill ") == 0) {
    return;
  }
  size_t equals = command.find('=');
  if (equals == std::string::npos) {
    error("a command the display can't read", command);
    return;
  }
  std::string target = command.substr(0, equals);
  std::string value = command.substr(equals + 1);
  if (target.size() == 4 && target.compare(0, 3, "sys") == 0 &&
      target[3] >= '0' && target[3] <= '2' && isNumber(value)) {
    sysValues[target[3] - '0'] = atoi(value.c_str());
    return;
  }
  size_t dot = target.find('.');
  if (dot == std::string::npos) {
    error("a command the display can't read", command);
    return;
  }
  std::string name = target.substr(0, dot);
  std::string attribute = target.substr(dot + 1);
  if (!hasComponent(name)) {
    error("no such component on the page", command);
    return;
  }
  if (attribute == "txt") {
    checkText(name, value, command);
    checkFit(name, value, command);
  } else if (!isNumber(value)) {
    error("a command the display can't read", command);
    return;
  }
  attrs[shown][target] = value;
}

void Display::open(uint8_t page) { load(page); }

void Display::touch(uint8_t id, bool pressed) {
  reply({0x65, shown, id, (uint8_t)(pressed ? 1 : 0)}, 0);
}

void Display::keyboard(uint8_t id, const std::string &text) {
  std::vector<uint8_t> bytes = {0x23, shown, id};
  bytes.insert(bytes.end(), text.begin(), text.end());
  reply(bytes, 0);
  load(shown);
}

void Display::send(const std::vector<uint8_t> &bytes) {
  replies.push_back({sim::now(), bytes});
}

std::string Display::attr(uint8_t page, const std::string &name) const {
  auto pageAttrs = attrs.find(page);
  if (pageAttrs == attrs.end()) {
    return "";
  }
  auto found = pageAttrs->second.find(name);
  return found == pageAttrs->second.end() ? "" : found->second;
}

std::string Display::attr(const std::string &name) const {
  return attr(shown, name);
}

std::string Display::text(const std::string &component) const {
  std::string text;
  unquote(attr(component + ".txt"), &text);
  return text;
}

bool Display::visible(const std::string &component) const {
  auto found = hidden.find(component);
  return found == hidden.end() || !found->second;
}

bool Display::visSaid(const std::string &component) const {
  return said.count(component) != 0;
}

std::string Display::log() const {
  std::string result;
  for (size_t i = mark; i < commands.size(); i++) {
    result += commands[i].text + "\n";
  }
  return result;
}

bool Display::sent(const std::string &command) const {
  for (size_t i = mark; i < commands.size(); i++) {
    if (commands[i].text == command) {
      return true;
    }
  }
  return false;
}

int Display::count(const std::string &prefix) const {
  int result = 0;
  for (size_t i = mark; i < commands.size(); i++) {
    if (commands[i].text.compare(0, prefix.size(), prefix) == 0) {
      result++;
    }
  }
  return result;
}
