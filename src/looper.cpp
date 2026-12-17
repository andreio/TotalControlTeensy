#include "looper.h"
#include "amplifire_params.h"
#include "flow.h"
#include "links.h"
#include "nam_actions.h"
#include "nam_link.h"
#include "nextion_fonts.h"
#include "nextion_main.h"
#include "pedal_state.h"
#include "tile_text.h"
#include "ui.h"
#include "view_page.h"
#include <stdio.h>
#include <string.h>

// The NAMplifire's looper from the footswitches (docs/AMPLIFIRE-LINK.md,
// "The looper"): the commands, the state from request LOOPER, and the
// Looper view's page.

// While the view shows, the state is asked for this often.
const uint32_t POLL_MS = 100;
// The page is drawn again at most this often.
const uint32_t DRAW_MS = 40;

// Request LOOPER's state word (amplifire-nam docs/protocol.md): 'L' in bits
// 24-31 while DSP 2 has the looper's engine, the whole word 0 when it has
// not; the state as DSP 1 has it in bits 0-2.
const uint8_t LOOPER_MARK = 0x4c;
enum LOOPER_STATE : uint8_t {
  STATE_EMPTY,
  STATE_REC,
  STATE_PLAY,
  STATE_DUB,
  STATE_STOP,
};
const uint32_t STATE_BITS = 0x07;
const uint32_t HOLD_BIT = 1ul << 3;    // a provisional press
const uint32_t OFFERED_BIT = 1ul << 4; // an undo offered
const uint32_t UNDONE_BIT = 1ul << 5;  // the last overdub undone
const uint32_t FULL_BIT = 1ul << 6;    // the recording reached the memory's end
const uint32_t BAD_BIT = 1ul << 7;     // DSP 2's SDRAM failed its check
const uint32_t WAIT_BIT = 1ul << 12;   // an overdub refused: no free generation
// The position word, in 10 ms: the loop's length (so far, while recording)
// in bits 0-15, the playback's place in it in bits 16-31.

// What a tag says after LOOPER_TAG: the request, and Restart+dub's step.
enum LOOPER_REQUEST : uint8_t {
  REQUEST_STATE,   // LOOPER
  REQUEST_COMMAND, // a SET of looper.cmd
  REQUEST_RESTART, // one of Restart+dub's three SETs
};

// Restart+dub's commands, step 1 to 3.
static const int16_t RESTART_COMMANDS[] = {
    afp::E_LOOPER_CMD_STOP, afp::E_LOOPER_CMD_PLAY, afp::E_LOOPER_CMD_REC_DUB};
const uint8_t RESTART_STEPS = 3;

// The Looper view's switches, as NAM functions; NO_FUNCTION: nothing.
const uint8_t NO_FUNCTION = 0xff;
static const uint8_t VIEW_FUNCTIONS[VIEW_SLOTS] = {
    NAM_FUNCTION_LOOP_CLEAR, NO_FUNCTION,
    NO_FUNCTION,             NO_FUNCTION,
    NAM_FUNCTION_LOOP,       NAM_FUNCTION_LOOP_STOP,
    NAM_FUNCTION_LOOP_RESTART_DUB, NAM_FUNCTION_LOOP_UNDO};

// The strip: stateT in the largest fitted font in which its text fits
// (146 x 38 less the border: 142 x 37); timeT in its own font (dinc31),
// where "9:59.9 / 9:59.9" is 131 px of its 132.
const uint16_t STATE_W = 142;
const uint16_t STATE_H = 37;
const size_t STATE_TEXT_SIZE = 17; // stateT and timeT hold 16 characters
// Text colours (RGB565): the theme's danger and warning, as the tiles.
const uint16_t RED_COLOR = 63943;
const uint16_t YELLOW_COLOR = 65030;

// ---- what is known of the looper -------------------------------------------

enum KNOWN : uint8_t {
  KNOWN_NOTHING,   // not asked yet, or the link changed since
  KNOWN_NO_LOOPER, // a state word of 0, or a firmware without the request
  KNOWN_STATE,
};
static uint8_t known = KNOWN_NOTHING;
static uint32_t stateWord = 0;
static uint32_t positionWord = 0;

// A LOOPER request on its way; when the last one went; the next goes at once
// (a command was taken).
static bool polling = false;
static uint32_t polledAt = 0;
static bool pollNow = false;
// The view shows, and the link is ready: the state is polled.
static bool live = false;
// Restart+dub: the step on its way (1 Stop, 2 Play, 3 Rec/Dub), 0 none; or
// it waits for the state, asked for first (it was pressed in another view).
static uint8_t restartStep = 0;
static bool restartAsked = false;
// The one-button control's Press went out: its Release follows.
static bool loopPressed = false;
// A Clear's switch is down.
static bool clearHeld = false;

static bool dirty = true;
static uint32_t drawnAt = 0;

static bool linkReady() {
  const NamLink *link = namLink();
  return link && link->ready();
}

static bool linkRequest(uint8_t op, const uint8_t *args, uint8_t length,
                        uint32_t tag) {
  const NamLink *link = namLink();
  return link && link->request(op, args, length, tag);
}

static uint32_t tagOf(uint8_t request, uint8_t step = 0) {
  return LOOPER_TAG | (uint32_t)request << 8 | (uint32_t)step << 16;
}

static uint32_t readLong(const uint8_t *data) {
  return (uint32_t)data[0] | (uint32_t)data[1] << 8 | (uint32_t)data[2] << 16 |
         (uint32_t)data[3] << 24;
}

static uint8_t looperState() { return stateWord & STATE_BITS; }

// The looper is there and can record.
static bool usable() {
  return linkReady() && known == KNOWN_STATE && !(stateWord & BAD_BIT);
}

// ---- the controls ------------------------------------------------------------

// A SET of looper.cmd (write-only: the NAMplifire acts at once and sets it
// back to None). False when it did not go.
static bool sendCommand(int16_t command, uint8_t request = REQUEST_COMMAND,
                        uint8_t step = 0) {
  const uint16_t index = afp::P_LOOPER_CMD;
  const uint8_t args[] = {(uint8_t)index, (uint8_t)(index >> 8),
                          (uint8_t)command, (uint8_t)((uint16_t)command >> 8)};
  return linkReady() &&
         linkRequest(afp::OP_SET, args, sizeof(args), tagOf(request, step));
}

void looperLoopDown() { loopPressed = sendCommand(afp::E_LOOPER_CMD_PRESS); }

void looperLoopUp() {
  if (loopPressed) {
    loopPressed = false;
    sendCommand(afp::E_LOOPER_CMD_RELEASE);
  }
}

void looperStop() { sendCommand(afp::E_LOOPER_CMD_STOP); }

void looperUndo() { sendCommand(afp::E_LOOPER_CMD_UNDO_REDO); }

void looperClear() { sendCommand(afp::E_LOOPER_CMD_CLEAR); }

void looperClearHeld(bool held) {
  if (clearHeld != held) {
    clearHeld = held;
    dirty = true;
  }
}

// A loop that plays, overdubs (or waits on a provisional press) or is
// stopped.
static bool canRestart() {
  if (known != KNOWN_STATE) {
    return false;
  }
  uint8_t state = looperState();
  return state == STATE_PLAY || state == STATE_DUB || state == STATE_STOP;
}

static void startRestart() {
  if (canRestart() &&
      sendCommand(RESTART_COMMANDS[0], REQUEST_RESTART, 1)) {
    restartStep = 1;
  }
}

// In the Looper view the state is the one polled last. Elsewhere it is not
// polled: it is asked for first, and the reply decides.
void looperRestartDub() {
  if (restartStep || restartAsked || !linkReady()) {
    return;
  }
  if (live) {
    startRestart();
    return;
  }
  restartAsked = true;
  if (!polling) {
    polling = linkRequest(afp::OP_LOOPER, nullptr, 0, tagOf(REQUEST_STATE));
    restartAsked = polling;
  }
}

// The step was acknowledged: the next one goes at once. One that failed ends
// it there.
static void onRestartStep(uint8_t step, uint8_t result) {
  if (step != restartStep) {
    return;
  }
  if (result == 0 && step < RESTART_STEPS &&
      sendCommand(RESTART_COMMANDS[step], REQUEST_RESTART, step + 1)) {
    restartStep = step + 1;
    return;
  }
  restartStep = 0;
  pollNow = true;
}

// ---- the link ------------------------------------------------------------------

static void onState(uint8_t result, const uint8_t *data, uint8_t length) {
  uint8_t knownBefore = known;
  uint32_t stateBefore = stateWord;
  uint32_t positionBefore = positionWord;
  if (result == 0 && length >= 8) {
    stateWord = readLong(data);
    positionWord = readLong(data + 4);
    known = stateWord >> 24 == LOOPER_MARK ? KNOWN_STATE : KNOWN_NO_LOOPER;
  } else if (result == afp::ST_BAD_OP) {
    // A firmware from before the looper.
    known = KNOWN_NO_LOOPER;
    stateWord = 0;
    positionWord = 0;
  } else {
    // Not answered (the link went away, or was busy): as it was.
    return;
  }
  if (known != knownBefore || stateWord != stateBefore ||
      positionWord != positionBefore) {
    dirty = true;
  }
}

void looperOnReply(uint32_t tag, uint8_t result, const uint8_t *data,
                   uint8_t length) {
  uint8_t request = (tag >> 8) & 0xff;
  uint8_t step = (tag >> 16) & 0xff;
  switch (request) {
  case REQUEST_STATE:
    polling = false;
    onState(result, data, length);
    if (restartAsked) {
      restartAsked = false;
      startRestart();
    }
    break;
  case REQUEST_COMMAND:
    // The state changed at once on the NAMplifire: the page follows.
    pollNow = true;
    break;
  case REQUEST_RESTART:
    onRestartStep(step, result);
    break;
  }
}

void looperOnLinkState() {
  known = KNOWN_NOTHING;
  stateWord = 0;
  positionWord = 0;
  polling = false;
  pollNow = false;
  restartStep = 0;
  restartAsked = false;
  loopPressed = false;
  // A link that is ready again while the view shows sets looper.on again.
  live = false;
  dirty = true;
}

// ---- the view --------------------------------------------------------------------

Link looperViewSlot(uint8_t slot) {
  if (isLooperSlot(slot)) {
    return viewSlot(LOOPER_VIEW, slot);
  }
  Link link;
  if (slot < VIEW_SLOTS && VIEW_FUNCTIONS[slot] != NO_FUNCTION) {
    link.type = LINK_NAM_FUNCTION;
    link.target = VIEW_FUNCTIONS[slot];
  }
  return link;
}

static bool viewShows() {
  return nextionPage == PERF_LOOPER_PAGE &&
         pedalState.footswitchMode == LOOPER_MODE;
}

// What was sent, so that only what changes is sent again. Not valid after the
// page has loaded.
struct DrawnTile {
  char text[NAME_TEXT_SIZE];
  uint8_t picture;
  uint16_t colour;
};
static DrawnTile drawnTiles[VIEW_SLOTS];
static char drawnState[STATE_TEXT_SIZE];
static uint16_t drawnStateColour = 0;
static char drawnTime[STATE_TEXT_SIZE];
static uint8_t drawnBar = 0;
static bool drawnEdit = false;
static bool drawnValid = false;

static void drawTile(uint8_t slot, const char *text, uint8_t picture,
                     uint16_t colour) {
  DrawnTile &drawn = drawnTiles[slot];
  char name[4] = "fs0";
  name[2] += slot;
  if (!drawnValid || strcmp(drawn.text, text)) {
    strlcpy(drawn.text, text, sizeof(drawn.text));
    sendTileText(name, slot, text, FIT_VIEW_TILE_W, FIT_VIEW_TILE_H,
                 FIT_VIEW_LINE_H);
  }
  if (!drawnValid || drawn.picture != picture) {
    drawn.picture = picture;
    NEXTION_PRINT("%s.picc=%d", name, picture);
  }
  if (!drawnValid || drawn.colour != colour) {
    drawn.colour = colour;
    NEXTION_PRINT("%s.pco=%d", name, colour);
  }
}

// LOOP as the NAMplifire's LOOP light: red recording, red and yellow
// overdubbing or a provisional press, yellow playing, a yellow frame stopped,
// dark empty.
static uint8_t loopPicture() {
  if (!usable()) {
    return PIC_GEN_PERF_LOOPER_SHEET_NORMAL;
  }
  if (stateWord & HOLD_BIT) {
    return PIC_LOOPER_DUB;
  }
  switch (looperState()) {
  case STATE_REC:
    return PIC_LOOPER_RED;
  case STATE_PLAY:
    return PIC_LOOPER_YELLOW;
  case STATE_DUB:
    return PIC_LOOPER_DUB;
  case STATE_STOP:
    return PIC_LOOPER_STOP;
  }
  return PIC_GEN_PERF_LOOPER_SHEET_NORMAL;
}

// Every tile is dim while the looper can't be used; STOP and RESTART+DUB
// also while they would do nothing. UNDO says REDO once undone, and is lit as
// the NAMplifire's UNDO light: yellow while an undo is offered, red undone.
static void drawTiles() {
  bool on = usable();
  uint8_t state = looperState();
  uint16_t text = on ? NEXTION_TEXT_COLOR : NEXTION_MUTED_COLOR;
  bool stops = on && state != STATE_EMPTY && state != STATE_STOP;
  drawTile(0, "CLEAR",
           clearHeld ? PIC_GEN_PERF_LOOPER_SHEET_LIT
                     : PIC_GEN_PERF_LOOPER_SHEET_NORMAL,
           text);
  // The slots as a user view's NAMplifire tiles: the block lit while it is
  // on, the preset while it is the pedal's; an empty one dark.
  for (uint8_t slot = 1; slot < 4; slot++) {
    Tile tile;
    linkTile(viewSlot(LOOPER_VIEW, slot), &tile);
    drawTile(slot, tile.text,
             tile.lit ? PIC_GEN_PERF_LOOPER_SHEET_LIT
                      : PIC_GEN_PERF_LOOPER_SHEET_NORMAL,
             NEXTION_TEXT_COLOR);
  }
  drawTile(4, "LOOP", loopPicture(), text);
  drawTile(5, "STOP", PIC_GEN_PERF_LOOPER_SHEET_NORMAL,
           stops ? NEXTION_TEXT_COLOR : NEXTION_MUTED_COLOR);
  drawTile(6, "RESTART\\r+DUB", PIC_GEN_PERF_LOOPER_SHEET_NORMAL,
           on && canRestart() ? NEXTION_TEXT_COLOR : NEXTION_MUTED_COLOR);
  bool undone = on && (stateWord & UNDONE_BIT);
  bool offered = on && (stateWord & OFFERED_BIT);
  drawTile(7, undone ? "REDO" : "UNDO",
           undone    ? PIC_LOOPER_RED
           : offered ? PIC_LOOPER_YELLOW
                     : PIC_GEN_PERF_LOOPER_SHEET_NORMAL,
           text);
}

// "1:23.4" from 10 ms units, 9:59.9 at most (a loop is 160 s at most).
static void formatTime(char *out, size_t size, uint16_t units) {
  uint16_t tenths = units / 10 < 5999 ? units / 10 : 5999;
  snprintf(out, size, "%u:%02u.%u", (unsigned)(tenths / 600),
           (unsigned)(tenths / 10 % 60), (unsigned)(tenths % 10));
}

// The state in a word (as the NAMplifire's overlay says it), its colour,
// and FULL or WAIT after it; or why there is none.
static uint16_t stateText(char *out) {
  if (!linkReady()) {
    strlcpy(out, "NO NAMPLIFIRE", STATE_TEXT_SIZE);
    return NEXTION_TEXT_COLOR;
  }
  if (known == KNOWN_NOTHING) {
    out[0] = '\0';
    return NEXTION_TEXT_COLOR;
  }
  if (known == KNOWN_NO_LOOPER) {
    strlcpy(out, "NO LOOPER", STATE_TEXT_SIZE);
    return NEXTION_TEXT_COLOR;
  }
  if (stateWord & BAD_BIT) {
    strlcpy(out, "SDRAM BAD", STATE_TEXT_SIZE);
    return RED_COLOR;
  }
  static const char *const WORDS[] = {"EMPTY", "REC", "PLAY", "DUB", "STOP"};
  static const uint16_t COLOURS[] = {NEXTION_MUTED_COLOR, RED_COLOR,
                                     YELLOW_COLOR, NEXTION_ACCENT_COLOR,
                                     NEXTION_TEXT_COLOR};
  uint8_t state = looperState();
  if (stateWord & HOLD_BIT) {
    state = STATE_DUB;
  }
  if (state > STATE_STOP) {
    out[0] = '\0';
    return NEXTION_TEXT_COLOR;
  }
  strlcpy(out, WORDS[state], STATE_TEXT_SIZE);
  if (stateWord & WAIT_BIT) {
    strlcat(out, " WAIT", STATE_TEXT_SIZE);
  } else if (stateWord & FULL_BIT) {
    strlcat(out, " FULL", STATE_TEXT_SIZE);
  }
  return COLOURS[state];
}

// While recording, the length so far; with a loop, where the playback is in
// it and its length; else nothing. The bar: the place in the loop.
static uint8_t timeText(char *out) {
  out[0] = '\0';
  if (!linkReady() || known != KNOWN_STATE || (stateWord & BAD_BIT)) {
    return 0;
  }
  uint16_t length = positionWord & 0xffff;
  uint16_t position = positionWord >> 16;
  uint8_t state = looperState();
  if (state == STATE_REC) {
    formatTime(out, STATE_TEXT_SIZE, length);
    return 0;
  }
  if (state == STATE_EMPTY || state > STATE_STOP || !length) {
    return 0;
  }
  if (position > length) {
    position = length;
  }
  char at[8], all[8], both[24];
  formatTime(at, sizeof(at), position);
  formatTime(all, sizeof(all), length);
  snprintf(both, sizeof(both), "%s / %s", at, all);
  strlcpy(out, both, STATE_TEXT_SIZE);
  return (uint8_t)((uint32_t)position * 100 / length);
}

static void drawStrip() {
  char text[STATE_TEXT_SIZE];
  uint16_t colour = stateText(text);
  // Its font with every text: the page may have loaded meanwhile, with its
  // design font.
  if (!drawnValid || strcmp(drawnState, text)) {
    strlcpy(drawnState, text, sizeof(drawnState));
    NEXTION_PRINT("stateT.font=%d", fitFont(text, STATE_W, STATE_H, 0));
    NEXTION_PRINT("stateT.txt=\"%s\"", text);
  }
  if (!drawnValid || colour != drawnStateColour) {
    drawnStateColour = colour;
    NEXTION_PRINT("stateT.pco=%d", colour);
  }
  uint8_t bar = timeText(text);
  if (!drawnValid || strcmp(drawnTime, text)) {
    strlcpy(drawnTime, text, sizeof(drawnTime));
    NEXTION_PRINT("timeT.txt=\"%s\"", text);
  }
  if (!drawnValid || bar != drawnBar) {
    drawnBar = bar;
    NEXTION_PRINT("posBar.val=%d", bar);
  }
}

// EDIT, lit while it is on (local: dark as the page loads).
static void drawEdit() {
  bool on = isViewEditing();
  if (!drawnValid || on != drawnEdit) {
    drawnEdit = on;
    NEXTION_PRINT("edit.picc=%d", on ? PIC_GEN_PERF_LOOPER_SHEET_LIT
                                     : PIC_GEN_PERF_LOOPER_SHEET_NORMAL);
  }
}

static void drawLooperPage() {
  drawTiles();
  drawStrip();
  drawEdit();
  drawnValid = true;
}

void looperSlotsChanged() { dirty = true; }

void showPerfLooperPage() {
  if (!viewShows()) {
    return;
  }
  drawnValid = false;
  dirty = false;
  drawnAt = millis();
  drawLooperPage();
}

void onPerfLooperTouch(uint8_t id, bool pressed) {
  if (pressed || pedalState.footswitchMode != LOOPER_MODE) {
    return;
  }
  if (id == PERF_LOOPER_STATE_T) {
    showNextView();
  } else if (id == PERF_LOOPER_EDIT) {
    flipViewEdit();
    drawEdit();
  } else if (id >= PERF_LOOPER_FS0 && id <= PERF_LOOPER_FS7) {
    uint8_t index = id - PERF_LOOPER_FS0;
    // With EDIT on a slot's tile opens the assign page; the fixed ones are
    // no slots, and do nothing meanwhile.
    if (isViewEditing()) {
      if (isLooperSlot(index)) {
        assignViewSlot(LOOPER_VIEW, index, PERF_LOOPER_PAGE);
      }
      return;
    }
    // A momentary block is toggled: a touch has no hold.
    Link slot = looperViewSlot(index);
    slot.momentary = 0;
    namLinkPressed(slot);
    namLinkReleased(slot);
  }
}

void looperTick(uint32_t now) {
  bool shows = viewShows();
  bool nowLive = shows && linkReady();
  if (nowLive && !live) {
    // As the NAMplifire's own Looper footswitch mode does.
    namSwitchOn(afp::P_LOOPER_ON);
    pollNow = true;
  }
  if (nowLive != live) {
    dirty = true;
  }
  live = nowLive;
  // Restart+dub's three go one after the other, nothing between them.
  if (live && !polling && !restartStep &&
      (pollNow || now - polledAt >= POLL_MS)) {
    polledAt = now;
    pollNow = false;
    polling = linkRequest(afp::OP_LOOPER, nullptr, 0, tagOf(REQUEST_STATE));
  }
  if (shows && dirty && now - drawnAt >= DRAW_MS) {
    dirty = false;
    drawnAt = now;
    drawLooperPage();
  }
}
