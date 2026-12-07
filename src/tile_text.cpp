#include "tile_text.h"
#include "nextion_fonts.h"
#include "nextion_main.h"

const uint8_t NO_FONT = 0xff;
// A tile holds 16 characters (txt_maxl), and a line break is two of them.
const uint8_t TILE_TEXT_MAX = 16;
const uint8_t TILE_LINE_BREAK = 2;

// The font each tile of the page was sent last.
static uint8_t tileFonts[FITTED_TILES] = {NO_FONT, NO_FONT, NO_FONT,
                                          NO_FONT, NO_FONT, NO_FONT,
                                          NO_FONT, NO_FONT, NO_FONT};

static uint8_t charWidth(const NextionFitFont *font, char c) {
  if (c < 0x20 || c > 0x7e) {
    c = '?';
  }
  return font->widths[c - 0x20];
}

// The width of the widest line, and how many lines there are. `\"` and
// `\\` are one character, `\r` is a line break.
static uint16_t textWidth(const NextionFitFont *font, const char *text,
                          uint8_t *lines) {
  uint16_t widest = 0;
  uint16_t width = 0;
  *lines = 1;
  for (const char *c = text; *c; c++) {
    if (*c == '\\' && c[1] == 'r') {
      c++;
      (*lines)++;
      width = 0;
      continue;
    }
    if (*c == '\\' && c[1]) {
      c++;
    }
    width += charWidth(font, *c);
    if (width > widest) {
      widest = width;
    }
  }
  return widest;
}

uint8_t fitFont(const char *text, uint16_t width, uint16_t height,
                uint16_t lineHeight) {
  for (uint8_t i = FIT_FONT_COUNT; i-- > 1;) {
    const NextionFitFont *font = &FIT_FONTS[i];
    uint8_t lines;
    uint16_t needed = textWidth(font, text, &lines);
    if (needed <= width && font->height <= (lines > 1 ? lineHeight : height)) {
      return font->id;
    }
  }
  return FIT_FONTS[0].id;
}

// Where the text has its line break (\\r), or nullptr. A backslash that is
// a name's own is escaped, and is none.
static const char *lineBreak(const char *text) {
  for (const char *c = text; *c; c++) {
    if (*c == '\\' && c[1] == 'r') {
      return c;
    }
    if (*c == '\\' && c[1]) {
      c++;
    }
  }
  return nullptr;
}

// The display starts both lines of a text at the left edge of the wider one.
// The shorter line is put in the middle with spaces in front of it, as many
// as fit half the difference in the font the text gets. `padded` holds the
// result, or the text as it is: one line, lines of the same width, or a
// result longer than the tile holds (then the spaces go, not the text).
static const char *centreLines(const char *text, uint8_t fontId, char *padded,
                               size_t size) {
  const char *second = lineBreak(text);
  const NextionFitFont *font = &FIT_FONTS[0];
  for (uint8_t i = 0; i < FIT_FONT_COUNT; i++) {
    if (FIT_FONTS[i].id == fontId) {
      font = &FIT_FONTS[i];
    }
  }
  if (!second) {
    return text;
  }
  uint16_t widths[2] = {0, 0};
  uint8_t shown = TILE_LINE_BREAK;
  uint8_t line = 0;
  for (const char *c = text; *c; c++) {
    if (c == second) {
      c++;
      line = 1;
      continue;
    }
    if (*c == '\\' && c[1]) {
      c++;
    }
    widths[line] += charWidth(font, *c);
    shown++;
  }
  bool firstShorter = widths[0] < widths[1];
  uint16_t difference = firstShorter ? widths[1] - widths[0] : widths[0] - widths[1];
  uint8_t spaces = charWidth(font, ' ') ? difference / 2 / charWidth(font, ' ') : 0;
  size_t firstLength = second - text;
  if (!spaces || shown + spaces > TILE_TEXT_MAX ||
      strlen(text) + spaces >= size) {
    return text;
  }
  char *out = padded;
  if (firstShorter) {
    memset(out, ' ', spaces);
    out += spaces;
  }
  memcpy(out, text, firstLength + 2);
  out += firstLength + 2;
  if (!firstShorter) {
    memset(out, ' ', spaces);
    out += spaces;
  }
  strcpy(out, second + 2);
  return padded;
}

void sendTileText(const char *name, uint8_t tile, const char *text,
                  uint16_t width, uint16_t height, uint16_t lineHeight) {
  uint8_t font = fitFont(text, width, height, lineHeight);
  char padded[2 * TILE_TEXT_MAX + 1];
  text = centreLines(text, font, padded, sizeof(padded));
  if (tile < FITTED_TILES && tileFonts[tile] != font) {
    tileFonts[tile] = font;
    NEXTION_PRINT("%s.font=%d", name, font);
  }
  NEXTION_PRINT("%s.txt=\"%s\"", name, text);
}

void forgetTileFonts() {
  for (uint8_t i = 0; i < FITTED_TILES; i++) {
    tileFonts[i] = NO_FONT;
  }
}
