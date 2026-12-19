#pragma once

#include <Arduino.h>

// The names on the switch tiles of the four pages a player reads from above
// (main, perfLoops, perfRack, perfUser) are drawn in the largest font of the
// display's fitted family in which they fit (nextion_fonts.h).

// The tiles of the page that shows: the eight switch tiles, and one more
// (the bank name on main, S2 on perfLoops).
const uint8_t FITTED_TILES = 9;
const uint8_t FITTED_EXTRA = 8;

// The number of the largest font in which the text fits the box; the
// smallest when it fits none. The text is as it is sent, with its escapes;
// with a line break in it (\r) each line has `lineHeight`.
uint8_t fitFont(const char *text, uint16_t width, uint16_t height,
                uint16_t lineHeight);
// Sends NAME.txt, and before it NAME.font when the text needs another font
// than the tile has. Of two lines the shorter is put in the middle of the
// wider with spaces in front of it.
void sendTileText(const char *name, uint8_t tile, const char *text,
                  uint16_t width, uint16_t height, uint16_t lineHeight = 0);
// A page has loaded: its tiles have their design fonts again.
void forgetTileFonts();
// Of a text's two lines (\r) the shorter in the middle of the wider, with
// spaces in front of it, in font `fontId` of the fitted family, as
// sendTileText puts them (16 characters at most, the break two of them).
// The result is in `padded` (33 characters), or the text comes back as it
// is.
const char *centreLines(const char *text, uint8_t fontId, char *padded,
                        size_t size);
